#include "SoloSheet.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace solorender
{
namespace
{
std::string trim (const std::string& s)
{
    size_t a = 0, b = s.size();

    while (a < b && std::isspace ((unsigned char) s[a]) != 0)
        ++a;

    while (b > a && std::isspace ((unsigned char) s[b - 1]) != 0)
        --b;

    return s.substr (a, b - a);
}

std::string lower (std::string s)
{
    for (auto& c : s)
        c = (char) std::tolower ((unsigned char) c);

    return s;
}

bool parseNumber (const std::string& text, long& value, std::string& rest)
{
    const char* start = text.c_str();
    char* end = nullptr;
    value = std::strtol (start, &end, 10);

    if (end == start)
        return false;

    rest = trim (std::string (end));
    return true;
}

bool parseToken (const std::string& raw, int maxTrack, PassEntry& out, std::string& err)
{
    std::string t = trim (raw);
    out = {};

    if (t.empty())
        return true;

    if (t[0] == '!')
    {
        out.exclude = true;
        t = trim (t.substr (1));
    }

    if (t.empty())
    {
        err = "leeg na '!'";
        return false;
    }

    const auto low = lower (t);

    if (low == "all" || low == "*" || low == "alle")
    {
        out.all = true;
        out.lo = 1;
        out.hi = maxTrack;
        return true;
    }

    if (low == "none" || low == "geen")
    {
        out.lo = 1;
        out.hi = 0;   // matches nothing
        return true;
    }

    long a = 0, b = 0;
    std::string rest;

    if (! parseNumber (t, a, rest))
    {
        err = "onbekend token '" + t + "'";
        return false;
    }

    b = a;

    if (! rest.empty())
    {
        if (rest[0] != '-')
        {
            err = "onverwacht teken in '" + t + "'";
            return false;
        }

        std::string rhs = trim (rest.substr (1));
        std::string rest2;

        if (rhs.empty() || ! parseNumber (rhs, b, rest2) || ! rest2.empty())
        {
            err = "ongeldig bereik '" + t + "'";
            return false;
        }
    }

    if (a < 1 || b < 1 || a > maxTrack || b > maxTrack)
    {
        err = "spoor buiten bereik 1-" + std::to_string (maxTrack) + " ('" + t + "')";
        return false;
    }

    if (a > b)
        std::swap (a, b);

    out.lo = (int) a;
    out.hi = (int) b;
    return true;
}
} // namespace

std::string sanitiseTakeName (const std::string& name)
{
    std::string out;

    for (char c : name)
    {
        const bool ok = std::isalnum ((unsigned char) c) != 0 || c == '-' || c == '_' || c == ' ';
        out += ok ? c : '-';
    }

    out = trim (out);

    while (! out.empty() && (out.back() == '.' || out.back() == '-'))
        out.pop_back();

    while (! out.empty() && (out.front() == '.' || out.front() == '-'))
        out.erase (out.begin());

    if (out.size() > 40)
        out = trim (out.substr (0, 40));

    return out.empty() ? std::string ("take") : out;
}

Sheet parseSheet (const std::string& text, int maxTrack)
{
    Sheet sheet;
    std::string activeRef;
    Pass drySelection;   // "dry:" — inserts die zonder hun eigen effecten renderen
    std::vector<TrackGroup> groups;   // "group:" — inserts die samen één stem worden

    std::istringstream in (text);
    std::string raw;
    int lineNo = 0;

    while (std::getline (in, raw))
    {
        ++lineNo;

        auto line = raw;
        const auto hash = line.find ('#');

        if (hash != std::string::npos)
            line = line.substr (0, hash);

        line = trim (line);

        if (line.empty())
            continue;

        std::string key, value;
        const auto colon = line.find (':');

        if (colon != std::string::npos)
        {
            key = trim (line.substr (0, colon));
            value = trim (line.substr (colon + 1));
        }
        else
        {
            value = line;
        }

        const auto keyLow = lower (key);

        if (keyLow == "active" || keyLow == "actief")
        {
            activeRef = value;
            continue;
        }

        if (keyLow == "take")
        {
            sheet.takeName = value;
            continue;
        }

        if (keyLow == "auto")
        {
            const auto v = lower (value);
            sheet.autoAdvance = (v == "next" || v == "on" || v == "aan" || v == "volgende" || v == "ja" || v == "yes");

            if (! sheet.autoAdvance && v != "off" && v != "uit" && v != "nee" && v != "no" && sheet.error.empty())
                sheet.error = "regel " + std::to_string (lineNo) + ": auto: gebruik 'next' of 'off'";

            continue;
        }

        if (keyLow == "dry" || keyLow == "fxoff" || keyLow == "droog")
        {
            std::string v = value;
            std::replace (v.begin(), v.end(), ',', ' ');
            std::replace (v.begin(), v.end(), ';', ' ');
            std::istringstream tokens (v);
            std::string token;

            while (tokens >> token)
            {
                PassEntry entry;
                std::string err;

                if (! parseToken (token, maxTrack, entry, err))
                {
                    if (sheet.error.empty())
                        sheet.error = "regel " + std::to_string (lineNo) + ": " + err;

                    continue;
                }

                drySelection.entries.push_back (entry);
            }

            continue;
        }

        if (keyLow == "group" || keyLow == "groep")
        {
            // "group: Lead = 4,7" — deze inserts samen als één stem.
            const auto eq = value.rfind ('=');
            TrackGroup g;
            g.name = eq == std::string::npos ? std::string() : trim (value.substr (0, eq));
            std::string v = eq == std::string::npos ? value : value.substr (eq + 1);
            std::replace (v.begin(), v.end(), ',', ' ');
            std::replace (v.begin(), v.end(), ';', ' ');
            std::istringstream tokens (v);
            std::string token;
            Pass selection;

            while (tokens >> token)
            {
                PassEntry entry;
                std::string err;

                if (! parseToken (token, maxTrack, entry, err))
                {
                    if (sheet.error.empty())
                        sheet.error = "regel " + std::to_string (lineNo) + ": " + err;
                    continue;
                }

                selection.entries.push_back (entry);
            }

            g.tracks = tracksOf (selection, maxTrack);

            if (g.name.empty() && ! g.tracks.empty())
                g.name = "Groep " + std::to_string (g.tracks.front());

            if (g.tracks.size() >= 2)
                groups.push_back (std::move (g));
            else if (sheet.error.empty())
                sheet.error = "regel " + std::to_string (lineNo) + ": group: minstens 2 inserts nodig";

            continue;
        }

        if (keyLow == "each" || keyLow == "elk" || keyLow == "ieder")
        {
            // "each: 2-12 !5 +mix" maakt één pass per spoor, plus eventueel de hele mix.
            Pass selection;
            bool addMix = false;

            std::string v = value;
            std::replace (v.begin(), v.end(), ',', ' ');
            std::replace (v.begin(), v.end(), ';', ' ');

            std::istringstream tokens (v);
            std::string token;

            while (tokens >> token)
            {
                const auto low = lower (token);

                if (low == "+mix" || low == "mix")
                {
                    addMix = true;
                    continue;
                }

                PassEntry entry;
                std::string err;

                if (! parseToken (token, maxTrack, entry, err))
                {
                    if (sheet.error.empty())
                        sheet.error = "regel " + std::to_string (lineNo) + ": " + err;

                    continue;
                }

                selection.entries.push_back (entry);
            }

            const auto tracks = tracksOf (selection, maxTrack);

            if (tracks.empty() && sheet.error.empty())
                sheet.error = "regel " + std::to_string (lineNo) + ": each: geen sporen geselecteerd";

            for (int t : tracks)
            {
                Pass p;
                p.name = "Track " + std::to_string (t);
                PassEntry e;
                e.lo = e.hi = t;
                p.entries.push_back (e);
                p.soloTrack = t;
                sheet.passes.push_back (std::move (p));
            }

            if (addMix)
            {
                Pass m;
                m.name = "Mix";
                PassEntry e;
                e.all = true;
                e.lo = 1;
                e.hi = maxTrack;
                m.entries.push_back (e);
                m.isMix = true;
                sheet.passes.push_back (std::move (m));
            }

            continue;
        }

        Pass pass;
        pass.name = key.empty() ? ("Pass " + std::to_string (sheet.passes.size() + 1)) : key;

        std::replace (value.begin(), value.end(), ',', ' ');
        std::replace (value.begin(), value.end(), ';', ' ');

        std::istringstream tokens (value);
        std::string token;

        while (tokens >> token)
        {
            PassEntry entry;
            std::string err;

            if (! parseToken (token, maxTrack, entry, err))
            {
                if (sheet.error.empty())
                    sheet.error = "regel " + std::to_string (lineNo) + ": " + err;

                continue;
            }

            pass.entries.push_back (entry);
        }

        sheet.passes.push_back (std::move (pass));
    }

    if (sheet.passes.empty() && sheet.error.empty())
        sheet.error = "geen passes gevonden in de sheet";

    if (! drySelection.isEmpty())
        for (auto& p : sheet.passes)
            if (p.soloTrack > 0 && drySelection.contains (p.soloTrack))
                p.fxOff = true;

    // Groepen: de losse passes van de leden vervangen door één pass, op de plek van het eerste lid.
    // Een dry lid blijft los (dry werkt per insert).
    for (const auto& g : groups)
    {
        std::vector<int> members;
        size_t firstAt = sheet.passes.size();

        for (size_t i = 0; i < sheet.passes.size(); ++i)
        {
            const auto& p = sheet.passes[i];

            if (p.soloTrack > 0 && ! p.fxOff && std::find (g.tracks.begin(), g.tracks.end(), p.soloTrack) != g.tracks.end())
            {
                members.push_back (p.soloTrack);
                firstAt = std::min (firstAt, i);
            }
        }

        if (members.size() < 2)
            continue;   // niets te groeperen (bijv. niet gekozen of dry)

        Pass gp;
        gp.name = g.name;
        gp.groupTracks = members;

        for (int t : members)
        {
            PassEntry e;
            e.lo = e.hi = t;
            gp.entries.push_back (e);
        }

        std::vector<Pass> rebuilt;

        for (size_t i = 0; i < sheet.passes.size(); ++i)
        {
            if (i == firstAt)
                rebuilt.push_back (gp);

            const auto& p = sheet.passes[i];

            if (! (p.soloTrack > 0 && std::find (members.begin(), members.end(), p.soloTrack) != members.end()))
                rebuilt.push_back (p);
        }

        sheet.passes = std::move (rebuilt);
    }

    if (! activeRef.empty())
    {
        long numeric = 0;
        std::string rest;
        int index = -1;

        if (parseNumber (activeRef, numeric, rest) && rest.empty())
        {
            index = (int) numeric - 1;
        }
        else
        {
            const auto wanted = lower (activeRef);

            for (size_t i = 0; i < sheet.passes.size(); ++i)
                if (lower (sheet.passes[i].name) == wanted)
                {
                    index = (int) i;
                    break;
                }
        }

        if (index < 0 || index >= (int) sheet.passes.size())
        {
            if (sheet.error.empty())
                sheet.error = "active: onbekende pass '" + activeRef + "'";
        }
        else
        {
            sheet.activeIndex = index;
        }
    }

    const bool generated = std::any_of (sheet.passes.begin(), sheet.passes.end(),
                                        [] (const Pass& p) { return p.soloTrack > 0 || p.isMix || ! p.groupTracks.empty(); });

    // Bij "each:" horen alle stems in één map, niet één map per pass.
    if (sheet.takeName.empty() && generated)
        sheet.takeName = "Mix stems";

    if (sheet.takeName.empty() && ! sheet.passes.empty())
        sheet.takeName = sheet.passes[(size_t) std::max (0, std::min (sheet.activeIndex,
                                                                     (int) sheet.passes.size() - 1))].name;

    sheet.takeName = sanitiseTakeName (sheet.takeName);
    return sheet;
}

std::vector<int> tracksOf (const Pass& pass, int maxTrack)
{
    std::vector<int> tracks;

    for (int t = 1; t <= maxTrack; ++t)
        if (pass.contains (t))
            tracks.push_back (t);

    return tracks;
}

std::string describeTracks (const std::vector<int>& tracks)
{
    std::string out;

    for (size_t i = 0; i < tracks.size();)
    {
        size_t j = i;

        while (j + 1 < tracks.size() && tracks[j + 1] == tracks[j] + 1)
            ++j;

        std::string part;

        if (j - i >= 1)
        {
            part = std::to_string (tracks[i]) + "-" + std::to_string (tracks[j]);
        }
        else
        {
            for (size_t k = i; k <= j; ++k)
            {
                if (! part.empty())
                    part += ", ";

                part += std::to_string (tracks[k]);
            }
        }

        if (! out.empty())
            out += ", ";

        out += part;
        i = j + 1;
    }

    return out;
}

std::string defaultSheetText()
{
    return
        "# SoloRender sheet\n"
        "#\n"
        "# Elke regel is een render-pass:   <naam>: <sporen>\n"
        "#   5-10     sporen 5 t/m 10\n"
        "#   !4       spoor 4 uitsluiten\n"
        "#   all      alle sporen\n"
        "#   (scheiding met komma's of spaties, '#' = commentaar)\n"
        "#\n"
        "# active:  welke pass nu geldt (naam of nummer)\n"
        "# take:    naam van de map met de gerenderde stems (standaard = pass-naam)\n"
        "\n"
        "active: A\n"
        "\n"
        "A: 1-10 !1 !4\n"
        "B: 2-3\n"
        "C: 5-10\n";
}

//==============================================================================
int nextPassIndex (const Sheet& sheet) noexcept
{
    const int next = sheet.activeIndex + 1;
    return next >= 0 && next < (int) sheet.passes.size() ? next : -1;
}

std::string withActivePass (const std::string& sheetText, int passNumber)
{
    const std::string newValue = std::to_string (passNumber);
    std::istringstream in (sheetText);
    std::string raw, out;
    bool replaced = false;
    bool first = true;

    while (std::getline (in, raw))
    {
        std::string line = raw;

        if (! line.empty() && line.back() == '\r')
            line.pop_back();

        if (! replaced)
        {
            const auto hash = line.find ('#');
            const std::string code = hash == std::string::npos ? line : line.substr (0, hash);
            const auto colon = code.find (':');

            if (colon != std::string::npos)
            {
                const auto key = lower (trim (code.substr (0, colon)));

                if (key == "active" || key == "actief")
                {
                    std::string rebuilt = code.substr (0, colon + 1) + " " + newValue;

                    if (hash != std::string::npos)
                        rebuilt += "   " + line.substr (hash);

                    line = rebuilt;
                    replaced = true;
                }
            }
        }

        if (! first)
            out += "\n";

        out += line;
        first = false;
    }

    if (! sheetText.empty() && sheetText.back() == '\n')
        out += "\n";

    if (! replaced)
        out = "active: " + newValue + "\n" + out;

    return out;
}

std::string masterStemFileName (const Pass& pass, int passNumber, const std::string& trackName)
{
    std::string label;

    if (pass.isMix)
        label = "Mix - referentie";
    else if (pass.soloTrack > 0 && ! trim (trackName).empty())
        label = trim (trackName);
    else
        label = pass.name;

    std::string safe = sanitiseTakeName (label);

    if (pass.fxOff && ! pass.isMix)
        safe += " (dry)";
    char prefix[16];
    std::snprintf (prefix, sizeof (prefix), "%02d ", std::max (0, passNumber));
    return std::string (prefix) + safe + ".wav";
}

std::map<int, std::string> parseTrackNames (const std::string& text)
{
    std::map<int, std::string> names;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');

        if (eq == std::string::npos)
            continue;

        long track = 0;
        std::string rest;

        if (! parseNumber (trim (line.substr (0, eq)), track, rest) || ! rest.empty() || track < 1)
            continue;

        const auto name = trim (line.substr (eq + 1));

        if (! name.empty())
            names[(int) track] = name;
    }

    return names;
}

std::string formatTrackNames (const std::map<int, std::string>& names)
{
    std::string out;

    for (const auto& [track, name] : names)
    {
        std::string clean;

        for (char c : name)
            clean += (c == '\n' || c == '\r') ? ' ' : c;

        out += std::to_string (track) + "=" + trim (clean) + "\n";
    }

    return out;
}

std::string mixStemsSheetText (const std::string& tracks, bool withMix, const std::string& take,
                               const std::string& dryTracks, const std::vector<TrackGroup>& groups)
{
    std::string text =
        "# Mix-stems: elk spoor apart, mét bussen, sends en master-effecten.\n"
        "#\n"
        "# SoloRender staat op de Master (Capture). Het FL-script zet per pass de\n"
        "# goede insert op solo (en bij dry: zijn effecten uit). Na elke opname\n"
        "# springt de sheet naar de volgende insert, tot de status Klaar zegt.\n"
        "\n"
        "active: 1\n"
        "auto: next\n"
        "take: " + take + "\n"
        "each: " + tracks + (withMix ? " +mix" : "") + "\n";

    if (! trim (dryTracks).empty())
        text += "dry: " + trim (dryTracks) + "\n";

    for (const auto& g : groups)
    {
        // Naam zonder tekens die de sheet zou misverstaan (# = commentaar, = en : = scheiding).
        std::string name;

        for (char c : g.name)
            if (c != '#' && c != '=' && c != ':' && c != '\n' && c != '\r')
                name += c;

        text += "group: " + trim (name) + " = " + compactTrackList (g.tracks) + "\n";
    }

    return text;
}

std::string groupDisplayName (const std::string& name)
{
    auto s = trim (name);

    // nummer (en haakjes/streepjes ervoor) aan het eind eraf: "Lead 2", "Lead-02", "Pad (3)", "ADL1"
    auto isTail = [] (char c) { return std::isdigit ((unsigned char) c) || c == ' ' || c == '-' || c == '_'
                                       || c == '.' || c == '#' || c == '(' || c == ')' || c == '[' || c == ']'; };

    size_t end = s.size();

    while (end > 0 && isTail (s[end - 1]))
        --end;

    // alleen afknippen als er echt een cijfer in de staart zat
    const bool hadDigit = std::any_of (s.begin() + (long) end, s.end(), [] (char c) { return std::isdigit ((unsigned char) c) != 0; });
    return hadDigit ? trim (s.substr (0, end)) : s;
}

std::string groupKey (const std::string& name)
{
    const auto key = lower (groupDisplayName (name));

    if (key.empty())
        return {};

    // Standaardnamen van FL groeperen we nooit ("Insert 3", "Track 5").
    static const char* defaults[] = { "insert", "track", "audio", "channel", "kanaal", "master", "current" };

    for (const auto* d : defaults)
        if (key == d)
            return {};

    return key;
}

bool isDefaultTrackName (const std::string& name)
{
    const auto t = trim (name);

    if (t.empty() || std::all_of (t.begin(), t.end(), [] (char c) { return std::isdigit ((unsigned char) c) != 0 || c == ' '; }))
        return true;

    return groupKey (t).empty();
}

std::vector<TrackGroup> findTrackGroups (const std::vector<std::pair<int, std::string>>& tracks)
{
    std::vector<TrackGroup> groups;
    std::vector<std::string> keys;

    for (const auto& [track, name] : tracks)
    {
        const auto key = groupKey (name);

        if (key.empty())
            continue;

        const auto it = std::find (keys.begin(), keys.end(), key);

        if (it == keys.end())
        {
            keys.push_back (key);
            groups.push_back ({ groupDisplayName (name), { track } });
        }
        else
        {
            groups[(size_t) (it - keys.begin())].tracks.push_back (track);
        }
    }

    groups.erase (std::remove_if (groups.begin(), groups.end(), [] (const TrackGroup& g) { return g.tracks.size() < 2; }),
                  groups.end());
    return groups;
}

std::string compactTrackList (const std::vector<int>& input)
{
    auto tracks = input;
    std::sort (tracks.begin(), tracks.end());
    tracks.erase (std::unique (tracks.begin(), tracks.end()), tracks.end());

    std::string out;

    for (size_t i = 0; i < tracks.size();)
    {
        size_t j = i;

        while (j + 1 < tracks.size() && tracks[j + 1] == tracks[j] + 1)
            ++j;

        if (! out.empty())
            out += ",";

        out += std::to_string (tracks[i]);

        if (j > i)
            out += "-" + std::to_string (tracks[j]);

        i = j + 1;
    }

    return out;
}

std::vector<Batch> parseBatches (const std::string& text, int maxTrack)
{
    std::vector<Batch> out;
    std::istringstream in (text);
    std::string line;

    auto listOf = [maxTrack] (const std::string& expr)
    {
        Pass p;
        std::string v = expr;
        std::replace (v.begin(), v.end(), ',', ' ');
        std::istringstream tokens (v);
        std::string token;

        while (tokens >> token)
        {
            PassEntry e;
            std::string err;

            if (parseToken (token, maxTrack, e, err))
                p.entries.push_back (e);
        }

        return p.entries.empty() ? std::vector<int>() : tracksOf (p, maxTrack);
    };

    while (std::getline (in, line))
    {
        line = trim (line);

        if (line.empty() || line[0] == '#')
            continue;

        const auto a = line.find ('|');

        if (a == std::string::npos)
            continue;

        const auto b = line.find ('|', a + 1);
        const auto c = b == std::string::npos ? std::string::npos : line.find ('|', b + 1);
        Batch batch;
        batch.name = trim (line.substr (0, a));
        batch.tracks = listOf (line.substr (a + 1, b == std::string::npos ? std::string::npos : b - a - 1));

        if (b != std::string::npos)
            batch.dry = listOf (line.substr (b + 1, c == std::string::npos ? std::string::npos : c - b - 1));

        // 4e kolom: "3=Lead; 5=Kick"
        if (c != std::string::npos)
        {
            std::istringstream items (line.substr (c + 1));
            std::string item;

            while (std::getline (items, item, ';'))
            {
                const auto eq = item.find ('=');

                if (eq == std::string::npos)
                    continue;

                const auto num = trim (item.substr (0, eq));
                const auto nm = trim (item.substr (eq + 1));

                if (num.empty() || nm.empty() || ! std::all_of (num.begin(), num.end(), [] (char ch) { return std::isdigit ((unsigned char) ch) != 0; }))
                    continue;

                const int t = std::atoi (num.c_str());

                if (t >= 1 && t <= maxTrack)
                    batch.names[t] = nm;
            }
        }

        if (! batch.name.empty() && ! batch.tracks.empty())
            out.push_back (std::move (batch));
    }

    return out;
}

std::string formatBatches (const std::vector<Batch>& batches)
{
    std::string out = "# SoloRender batches: naam | stems | zonder fx (dry) | namen (3=Lead; 5=Kick)\n";

    auto clean = [] (const std::string& s, bool forName)
    {
        std::string r;

        for (char c : s)
            r += (c == '|' || c == '\n' || c == '\r' || (forName && (c == ';' || c == '='))) ? ' ' : c;

        return trim (r);
    };

    for (const auto& b : batches)
    {
        out += clean (b.name, false) + " | " + compactTrackList (b.tracks) + " | " + compactTrackList (b.dry);

        if (! b.names.empty())
        {
            out += " | ";
            bool first = true;

            for (const auto& [t, nm] : b.names)
            {
                const auto n = clean (nm, true);

                if (n.empty())
                    continue;

                out += (first ? "" : "; ") + std::to_string (t) + "=" + n;
                first = false;
            }
        }

        out += "\n";
    }

    return out;
}

namespace bridge
{
std::vector<unsigned char> encode (unsigned char direction, const std::vector<std::string>& fields)
{
    static const char* hex = "0123456789ABCDEF";
    std::vector<unsigned char> out { 0xF0, 0x7D, 0x53, 0x52, direction };

    for (size_t f = 0; f < fields.size(); ++f)
    {
        if (f > 0)
            out.push_back ((unsigned char) '|');

        for (unsigned char c : fields[f])
        {
            if (c >= 0x20 && c < 0x7F && c != '|' && c != '~')
            {
                out.push_back (c);
            }
            else
            {
                out.push_back ((unsigned char) '~');
                out.push_back ((unsigned char) hex[c >> 4]);
                out.push_back ((unsigned char) hex[c & 15]);
            }
        }
    }

    out.push_back (0xF7);
    return out;
}

bool decode (const unsigned char* data, size_t size, unsigned char& direction, std::vector<std::string>& fields)
{
    fields.clear();

    if (data == nullptr)
        return false;

    size_t i = 0;

    if (size > 0 && data[0] == 0xF0)
        i = 1;

    if (size < i + 4 || data[i] != 0x7D || data[i + 1] != 0x53 || data[i + 2] != 0x52)
        return false;

    direction = data[i + 3];
    i += 4;

    auto hexVal = [] (unsigned char c) -> int
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };

    std::string current;
    bool any = false;

    for (; i < size; ++i)
    {
        const unsigned char c = data[i];

        if (c == 0xF7)
            break;

        any = true;

        if (c == '|')
        {
            fields.push_back (current);
            current.clear();
        }
        else if (c == '~' && i + 2 < size && hexVal (data[i + 1]) >= 0 && hexVal (data[i + 2]) >= 0)
        {
            current += (char) (hexVal (data[i + 1]) * 16 + hexVal (data[i + 2]));
            i += 2;
        }
        else
        {
            current += (char) c;
        }
    }

    if (any || ! current.empty())
        fields.push_back (current);

    return ! fields.empty();
}
} // namespace bridge
} // namespace solorender
