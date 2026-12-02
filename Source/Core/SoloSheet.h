#pragma once

#include <map>
#include <string>
#include <vector>

namespace solorender
{
/**
    One token of a pass expression, e.g. "5", "5-10", "!4" or "all".

    lo/hi are inclusive 1-based mixer track numbers. lo > hi means "matches nothing".
*/
struct PassEntry
{
    bool exclude = false;
    int lo = 1;
    int hi = 1;
    bool all = false;

    bool matches (int track) const noexcept
    {
        return lo <= hi && track >= lo && track <= hi;
    }
};

/** A named selection of mixer tracks (one "render pass"). */
struct Pass
{
    std::string name;
    std::vector<PassEntry> entries;
    int soloTrack = 0;     ///< > 0: deze pass is door "each:" gemaakt en laat alleen dit spoor horen
    bool isMix = false;    ///< door "each: ... +mix" gemaakt: de hele mix als referentie
    bool fxOff = false;    ///< "dry:" — deze insert zonder zijn eigen effecten renderen
    std::vector<int> groupTracks;   ///< "group:" — deze inserts samen als één stem (bijv. Lead 1 + Lead 2)

    /** Last matching entry wins, so "1-10 !1 !4" is "1..10 except 1 and 4". */
    bool contains (int track) const noexcept
    {
        bool selected = false;

        for (const auto& e : entries)
            if (e.matches (track))
                selected = ! e.exclude;

        return selected;
    }

    bool isEmpty() const noexcept { return entries.empty(); }
};

/** The whole instruction sheet: a set of passes plus which one is active. */
struct Sheet
{
    std::vector<Pass> passes;
    int activeIndex = 0;
    std::string takeName;   ///< folder name for the rendered stems
    std::string error;      ///< non-empty => sheet is invalid, plugin stays passthrough
    bool autoAdvance = false; ///< "auto: next" — na elke opname op de master door naar de volgende pass

    bool isValid() const noexcept { return error.empty() && ! passes.empty(); }

    const Pass* activePass() const noexcept
    {
        if (activeIndex < 0 || activeIndex >= (int) passes.size())
            return nullptr;

        return &passes[(size_t) activeIndex];
    }
};

Sheet parseSheet (const std::string& text, int maxTrack = 500);

/** All tracks of a pass, ascending. */
std::vector<int> tracksOf (const Pass& pass, int maxTrack = 500);

/** Compresses a track list for display: {2,3,5,6,7,8,9,10} -> "2-3, 5-10". */
std::string describeTracks (const std::vector<int>& tracks);

/** Turns any string into a safe file/folder name. */
std::string sanitiseTakeName (const std::string& name);

/** Template written to disk on first run. */
std::string defaultSheetText();

//==============================================================================
// Mix-stems: één spoor per export, opgenomen op de master (met bus-, send- en
// master-effecten), en daarna automatisch door naar het volgende spoor.

/** Index van de pass na de actieve, of -1 als de actieve de laatste is. */
int nextPassIndex (const Sheet& sheet) noexcept;

/** Geeft de sheet-tekst terug met "active:" op pass nummer passNumber (1-based).
    Een bestaande active-regel wordt vervangen (commentaar erachter blijft staan);
    zonder active-regel komt er één bovenaan. Alle andere regels blijven gelijk. */
std::string withActivePass (const std::string& sheetText, int passNumber);

/** Bestandsnaam voor de stem van een pass op de master, bijv. "03 Kick.wav".
    passNumber is 1-based; trackName mag leeg zijn (dan de pass-naam). */
std::string masterStemFileName (const Pass& pass, int passNumber, const std::string& trackName);

/** Spoornamen die de instances op de inserts doorgeven ("5=Kick" per regel). */
std::map<int, std::string> parseTrackNames (const std::string& text);
std::string formatTrackNames (const std::map<int, std::string>& names);

/** Voorbeeld-sheet voor mix-stems. */
struct TrackGroup
{
    std::string name;          ///< bijv. "Lead"
    std::vector<int> tracks;   ///< bijv. {4, 7}
};

std::string mixStemsSheetText (const std::string& tracks, bool withMix = true, const std::string& take = "Mix stems",
                               const std::string& dryTracks = {}, const std::vector<TrackGroup>& groups = {});

/** Sleutel om gelijke namen te herkennen: "Lead 2" -> "lead", "ADL1" -> "adl", "Pad (3)" -> "pad".
    Standaardnamen ("Insert 5", "Track 3") en lege namen geven "" (nooit groeperen). */
std::string groupKey (const std::string& name);

/** Weergavenaam van de groep: het nummer eraf ("Lead 2" -> "Lead"). */
std::string groupDisplayName (const std::string& name);

/** Zoek groepen van 2 of meer inserts met dezelfde groupKey, in volgorde van het eerste lid. */
std::vector<TrackGroup> findTrackGroups (const std::vector<std::pair<int, std::string>>& tracks);

/** Compacte lijst: {2,3,4,7} -> "2-4,7" (voor in de sheet). */
std::string compactTrackList (const std::vector<int>& tracks);

//==============================================================================
// Batches: opgeslagen selecties ("naam|2-5,11|3" = naam | stems | zonder fx).

struct Batch
{
    std::string name;
    std::vector<int> tracks;
    std::vector<int> dry;
    std::map<int, std::string> names;   ///< stemnamen per insert (bijv. vaste namen per artiest)
};

/** True voor een naam die FL zelf gaf of geen echte naam is ("Insert 3", "Track 5", "", "12"). */
bool isDefaultTrackName (const std::string& name);

std::vector<Batch> parseBatches (const std::string& text, int maxTrack = 500);
std::string formatBatches (const std::vector<Batch>& batches);

//==============================================================================
// Berichten tussen de plugin en het FL-script, als SysEx over een MIDI-bus.
// F0 7D 53 52 <richting> <tekst> F7. Tekst = velden met '|' ertussen; alles buiten
// printbaar ASCII (en '|' en '~') wordt ~XX (hex), zodat elk byte < 0x80 blijft.

namespace bridge
{
constexpr unsigned char toScript = 1;
constexpr unsigned char toPlugin = 2;

std::vector<unsigned char> encode (unsigned char direction, const std::vector<std::string>& fields);

/** false als het geen SoloRender-bericht is. Accepteert met of zonder F0/F7. */
bool decode (const unsigned char* data, size_t size, unsigned char& direction, std::vector<std::string>& fields);
} // namespace bridge

} // namespace solorender
