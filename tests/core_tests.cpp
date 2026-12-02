// Standalone tests for the JUCE-free core. Build: see scripts/test_core.sh

#include "../Source/Core/SoloSheet.h"
#include "../Source/Core/SilenceGate.h"
#include "../Source/Core/WavRecorder.h"
#include "../Source/Core/SumToMaster.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

static int failures = 0;
static int checks = 0;

static void expect (bool condition, const std::string& what)
{
    ++checks;

    if (! condition)
    {
        ++failures;
        std::printf ("FAIL: %s\n", what.c_str());
    }
}

static void expectEqual (const std::string& actual, const std::string& expected, const std::string& what)
{
    expect (actual == expected, what + "  (got \"" + actual + "\", want \"" + expected + "\")");
}

using namespace solorender;

static void testParsing()
{
    const auto sheet = parseSheet ("active: A\n\nA: 1-10 !1 !4\nB: 2-3\n# comment\nC: all !2\n");

    expect (sheet.isValid(), "default-style sheet is valid");
    expect (sheet.passes.size() == 3, "three passes parsed");
    expectEqual (sheet.passes[0].name, "A", "first pass name");
    expect (sheet.activeIndex == 0, "active: A resolves to index 0");
    expectEqual (sheet.takeName, "A", "take name defaults to the active pass");

    const auto* a = sheet.activePass();
    expect (a != nullptr, "active pass exists");
    expect (a->contains (2) && a->contains (3), "pass A includes 2 and 3");
    expect (! a->contains (1), "pass A excludes 1");
    expect (! a->contains (4), "pass A excludes 4");
    expect (a->contains (10), "pass A includes 10");
    expect (! a->contains (11), "pass A stops at 10");

    // The exact scenario from the brief: not 1, not 4, everything up to 10.
    expectEqual (describeTracks (tracksOf (*a)), "2-3, 5-10", "pass A resolved tracks");
    expect (tracksOf (*a).size() == 8, "pass A has 8 tracks");

    expect (sheet.passes[2].contains (1) && ! sheet.passes[2].contains (2), "all !2 excludes 2");
}

static void testActiveAndTake()
{
    auto sheet = parseSheet ("A: 1-2\nB: 3-4\nactive: 2\n");
    expect (sheet.activeIndex == 1, "active accepts a 1-based number");
    expectEqual (sheet.takeName, "B", "take follows the active pass");

    sheet = parseSheet ("A: 1-2\nB: 3-4\nactive: B\n");
    expect (sheet.activeIndex == 1, "active accepts a name");

    sheet = parseSheet ("A: 1-2\nB: 3-4\nactive: Z\n");
    expect (! sheet.isValid(), "unknown active pass is an error");
    expect (sheet.error.find ("Z") != std::string::npos, "error mentions the unknown pass");

    sheet = parseSheet ("A: 1-2\ntake: drums / pass 3\n");
    expectEqual (sheet.takeName, "drums - pass 3", "take name is sanitised");

    sheet = parseSheet ("take: x\nA: 1-2\n");
    expectEqual (sheet.takeName, "x", "explicit take name wins");
}

static void testErrors()
{
    auto sheet = parseSheet ("A: 5-x\n");
    expect (! sheet.isValid(), "garbage range is an error");
    expect (sheet.error.find ("regel 1") != std::string::npos, "error reports the line number");

    sheet = parseSheet ("A: 0-3\n");
    expect (! sheet.isValid(), "track 0 is out of range");

    sheet = parseSheet ("A: 1-10\nB: 3-4000\n");
    expect (! sheet.isValid(), "track beyond the maximum is out of range");

    sheet = parseSheet ("\n\n# only comments\n");
    expect (! sheet.isValid(), "empty sheet is invalid");

    sheet = parseSheet ("1-4 !2\n");
    expect (sheet.isValid(), "line without a pass name is accepted");
    expectEqual (sheet.passes[0].name, "Pass 1", "auto pass name");
    expect (! sheet.passes[0].contains (2), "auto pass keeps the exclusion");
}

static void testGating()
{
    SilenceGate gate;
    gate.prepare (48000.0);
    gate.snapTo (true);

    std::vector<float> left (512, 1.0f), right (512, 1.0f);
    float* chans[2] = { left.data(), right.data() };

    gate.setAudible (true);
    gate.processBlock (chans, 2, 512);
    expect (left[0] == 1.0f && right[511] == 1.0f, "open gate passes audio at unity");

    gate.setAudible (false);
    gate.processBlock (chans, 2, 512);
    expect (left[511] == 0.0f, "gate closes to true silence");
    expect (left[0] > 0.0f, "gate ramps instead of jumping");

    std::fill (left.begin(), left.end(), 1.0f);
    std::fill (right.begin(), right.end(), 1.0f);
    gate.processBlock (chans, 2, 512);
    expect (left[0] == 0.0f && left[511] == 0.0f, "closed gate zeroes the block");

    std::fill (left.begin(), left.end(), 1.0f);
    std::fill (right.begin(), right.end(), 1.0f);
    gate.setAudible (true);
    gate.processBlock (chans, 2, 512);
    expect (gate.getGain() == 1.0f && std::fabs (left[511] - 1.0f) < 1.0e-6f,
            "gate reopens within the ramp");
}

static std::uint32_t read32 (const unsigned char* p)
{
    return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16)
           | ((std::uint32_t) p[3] << 24);
}

static void testRecorder()
{
    const auto dir = std::filesystem::temp_directory_path() / "solorender-tests";
    std::filesystem::remove_all (dir);

    const auto path = (dir / "nested" / "track-05.wav").string();
    constexpr int frames = 4800;
    constexpr double rate = 48000.0;

    WavRecorder recorder;
    expect (recorder.prepare (2, rate), "recorder prepares");

    recorder.beginTake();

    std::vector<float> left (frames), right (frames);

    for (int i = 0; i < frames; ++i)
    {
        left[(size_t) i] = std::sin ((float) i * 0.01f) * 0.5f;
        right[(size_t) i] = -0.25f;
    }

    float* chans[2] = { left.data(), right.data() };
    recorder.push (chans, 2, frames);

    std::string error;

    // The file is opened after the audio was already pushed on purpose: the ring buffer
    // must hand out those frames.
    expect (recorder.openTakeFile (path, error), "take file opens: " + error);
    expect (std::filesystem::exists (path), "wav file exists on disk");

    recorder.endTake();
    recorder.closeTakeFile();

    for (int i = 0; i < 200 && (recorder.hasFile()); ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (5));

    expect (! recorder.hasFile(), "recorder finalises the file");
    expect (recorder.framesDropped() == 0, "no frames were dropped");
    expect (recorder.framesWritten() == frames, "all frames were written");
    expect (std::fabs (recorder.secondsRecorded() - 0.1) < 1.0e-9, "duration matches");

    std::FILE* f = std::fopen (path.c_str(), "rb");
    expect (f != nullptr, "wav can be reopened");

    if (f != nullptr)
    {
        unsigned char header[44] = {};
        const auto got = std::fread (header, 1, 44, f);
        expect (got == 44, "header is complete");
        expect (std::string ((const char*) header, 4) == "RIFF", "RIFF magic");
        expect (std::string ((const char*) header + 8, 4) == "WAVE", "WAVE magic");
        expect (std::string ((const char*) header + 36, 4) == "data", "data chunk");
        expect ((int) (header[22] | (header[23] << 8)) == 2, "2 channels");
        expect (read32 (header + 24) == 48000, "sample rate");
        expect ((header[34] | (header[35] << 8)) == 24, "24 bit");
        expect (read32 (header + 40) == (std::uint32_t) (frames * 2 * 3), "data size");
        expect (read32 (header + 4) == (std::uint32_t) (frames * 2 * 3 + 36), "riff size");

        std::vector<unsigned char> data ((size_t) frames * 2 * 3);
        expect (std::fread (data.data(), 1, data.size(), f) == data.size(), "sample data is complete");

        auto sampleAt = [&] (int frame, int channel) -> float
        {
            const auto* p = data.data() + ((size_t) frame * 2 + (size_t) channel) * 3;
            std::int32_t v = (std::int32_t) ((std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8)
                                             | ((std::uint32_t) p[2] << 16));

            if (v & 0x800000)
                v |= ~0xFFFFFF;   // sign extend

            return (float) v / 8388607.0f;
        };

        expect (std::fabs (sampleAt (0, 0) - left[0]) < 1.0e-6f, "first sample matches");
        expect (std::fabs (sampleAt (1234, 0) - left[1234]) < 1.0e-6f, "mid sample matches");
        expect (std::fabs (sampleAt (4799, 0) - left[4799]) < 1.0e-6f, "last sample matches");
        expect (std::fabs (sampleAt (480, 1) - (-0.25f)) < 1.0e-6f, "right channel matches");

        std::fclose (f);
    }

    // Mono safety: a second take into the same recorder must reset cleanly.
    recorder.beginTake();
    std::vector<float> mono (100, 0.75f);
    float* monoChans[1] = { mono.data() };
    recorder.push (monoChans, 1, 100);
    expect (recorder.openTakeFile ((dir / "mono.wav").string(), error), "second take opens");
    recorder.endTake();
    recorder.closeTakeFile();

    for (int i = 0; i < 200 && recorder.hasFile(); ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (5));

    expect (! recorder.hasFile(), "second take finalised");
    expect (recorder.framesWritten() == 100, "second take starts from zero");

    std::filesystem::remove_all (dir);
}


// FL's export rendert sneller dan realtime. Dan moet de recorder wachten in plaats van
// audio weg te gooien: hier bieden we in één klap 5x de buffergrootte aan.
static void testOfflineRecorder()
{
    const auto dir = std::filesystem::temp_directory_path() / "solorender-offline";
    std::filesystem::remove_all (dir);
    const auto path = (dir / "track-007.wav").string();

    WavRecorder recorder;
    recorder.prepare (2, 44100.0);
    recorder.beginTake();

    std::string error;
    expect (recorder.openTakeFile (path, error), "offline: file opens before audio: " + error);

    const int block = 512;
    const int total = (int) WavRecorder::ringFrames * 5;
    std::vector<float> left ((size_t) block), right ((size_t) block);
    float* chans[2] = { left.data(), right.data() };

    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            left[(size_t) i] = (float) ((pos + i) % 1000) / 1000.0f;
            right[(size_t) i] = 0.1f;
        }

        recorder.pushBlocking (chans, 2, block);
    }

    // Hetzelfde pad nog eens aanvragen (timer + audio-thread) mag het bestand niet legen.
    expect (recorder.openTakeFile (path, error), "offline: same path again is harmless");

    recorder.endTake();
    recorder.closeTakeFile();

    for (int i = 0; i < 400 && recorder.hasFile(); ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (5));

    expect (! recorder.hasFile(), "offline: file finalised");
    expect (recorder.framesDropped() == 0, "offline: geen frames gemist bij 5x de buffer");
    expect (recorder.framesWritten() == (std::uint64_t) total, "offline: alle frames geschreven");
    expect (std::filesystem::file_size (path) == (std::uintmax_t) (44 + (std::uint64_t) total * 2 * 3),
            "offline: bestandsgrootte klopt");

    // Ter vergelijking: gewone push() zonder wachten verliest hier wél frames.
    WavRecorder realtime;
    realtime.prepare (2, 44100.0);
    realtime.beginTake();
    for (int pos = 0; pos < total; pos += block)
        realtime.push (chans, 2, block);
    expect (realtime.framesDropped() > 0, "realtime push zonder bestand verliest frames (verwacht)");
    realtime.endTake();

    std::filesystem::remove_all (dir);
}

static void testMixStems()
{
    // each: één pass per spoor, plus de mix als referentie
    const auto sheet = parseSheet ("active: 1\nauto: next\neach: 2-5 !4 +mix\n");
    expect (sheet.isValid(), "each-sheet is valid: " + sheet.error);
    expect (sheet.autoAdvance, "auto: next zet autoAdvance aan");
    expect (sheet.passes.size() == 4, "each 2-5 !4 +mix = 3 sporen + mix");
    expectEqual (sheet.passes[0].name, "Track 2", "eerste pass heet Track 2");
    expect (sheet.passes[0].soloTrack == 2, "soloTrack van pass 1 is 2");
    expect (sheet.passes[0].contains (2) && ! sheet.passes[0].contains (3), "pass Track 2 bevat alleen spoor 2");
    expect (sheet.passes[2].soloTrack == 5, "spoor 4 overgeslagen, derde pass is spoor 5");
    expect (sheet.passes[3].isMix && sheet.passes[3].contains (1) && sheet.passes[3].contains (99), "mix-pass bevat alles");
    expectEqual (sheet.takeName, "Mix stems", "each: standaard take is 'Mix stems', niet de pass-naam");

    const auto byName = parseSheet ("active: Track 3\neach: 2-4\n");
    expect (byName.activeIndex == 1, "active op naam 'Track 3' werkt");

    expect (! parseSheet ("each: none\n").isValid(), "each zonder sporen is een fout");
    expect (! parseSheet ("auto: misschien\nA: 1\n").isValid(), "onbekende auto-waarde is een fout");
    expect (! parseSheet ("auto: off\nA: 1\n").autoAdvance, "auto: off");

    // doorschuiven
    Sheet s = sheet;
    expect (nextPassIndex (s) == 1, "na pass 1 komt pass 2");
    s.activeIndex = 3;
    expect (nextPassIndex (s) == -1, "na de laatste pass is er niets meer");

    // active-regel herschrijven, de rest ongemoeid
    const std::string text = "# kop\nactive: 1   # begin hier\nauto: next\neach: 2-5 +mix\n";
    const auto moved = withActivePass (text, 3);
    expectEqual (moved, "# kop\nactive: 3   # begin hier\nauto: next\neach: 2-5 +mix\n", "active vervangen, commentaar blijft");
    expect (parseSheet (moved).activeIndex == 2, "herschreven sheet staat op pass 3");
    expectEqual (withActivePass ("A: 1\n", 1), "active: 1\nA: 1\n", "zonder active-regel komt die bovenaan");
    expectEqual (withActivePass ("Actief: B\r\nA: 1\r\nB: 2", 1), "Actief: 1\nA: 1\nB: 2", "Nederlandse sleutel en CRLF");

    // bestandsnamen
    expectEqual (masterStemFileName (sheet.passes[0], 1, "Kick"), "01 Kick.wav", "stem krijgt spoornaam");
    expectEqual (masterStemFileName (sheet.passes[1], 2, ""), "02 Track 3.wav", "zonder naam de pass-naam");
    expectEqual (masterStemFileName (sheet.passes[3], 4, "Kick"), "04 Mix - referentie.wav", "mix-pass");
    expectEqual (masterStemFileName (sheet.passes[0], 1, "808 / Bass"), "01 808 - Bass.wav", "onveilige tekens weg");

    // spoornamen heen en terug
    const auto names = parseTrackNames ("2=Kick\n5 = Lead vocal \nkapot\n0=nul\n");
    expect (names.size() == 2, "twee geldige namen");
    expectEqual (names.at (5), "Lead vocal", "naam getrimd");
    expectEqual (formatTrackNames (names), "2=Kick\n5=Lead vocal\n", "namen terugschrijven");

    expect (parseSheet (mixStemsSheetText ("1-8")).isValid(), "voorbeeld-sheet voor mix-stems is geldig");
}

static void testDryBatchesBridge()
{
    // dry: deze inserts zonder hun eigen effecten
    const auto sheet = parseSheet (mixStemsSheetText ("2-5", true, "Mix stems", "3,5"));
    expect (sheet.isValid(), "sheet met dry is geldig: " + sheet.error);
    expect (sheet.passes.size() == 5, "4 stems + mix");
    expect (! sheet.passes[0].fxOff && sheet.passes[1].fxOff && ! sheet.passes[2].fxOff && sheet.passes[3].fxOff,
            "dry: 3,5 zet alleen 3 en 5 op fxOff");
    expect (! sheet.passes[4].fxOff, "mix nooit dry");
    expectEqual (masterStemFileName (sheet.passes[1], 2, "Lead 1"), "02 Lead 1 (dry).wav", "dry in de bestandsnaam");
    expectEqual (masterStemFileName (sheet.passes[0], 1, "Lead 1"), "01 Lead 1.wav", "met fx geen achtervoegsel");
    expect (parseSheet ("each: 2-4\ndry: x").error.size() > 0, "kapotte dry-regel geeft een fout");

    expectEqual (compactTrackList ({ 7, 2, 3, 4, 11, 3 }), "2-4,7,11", "compacte lijst");
    expectEqual (compactTrackList ({}), "", "lege lijst");

    // batches heen en terug
    std::vector<Batch> batches { { "Vocals", { 2, 3, 4, 5 }, { 3 }, {} }, { "Lead | dub", { 11 }, {}, {} } };
    const auto text = formatBatches (batches);
    const auto back = parseBatches (text);
    expect (back.size() == 2, "twee batches terug");
    expectEqual (back[0].name, "Vocals", "batchnaam");
    expect (back[0].tracks == std::vector<int> ({ 2, 3, 4, 5 }) && back[0].dry == std::vector<int> ({ 3 }), "batch inhoud");
    expectEqual (back[1].name, "Lead   dub", "pijp in naam wordt spatie");
    expect (back[1].dry.empty(), "lege dry-lijst");
    expect (parseBatches ("# alleen commentaar\nkapot\n|2|\n").empty(), "ongeldige regels genegeerd");

    // bridge: heen en terug, ook met rare tekens
    const std::vector<std::string> fields { "T", "12", "Lead | 1~é", "" };
    const auto bytes = bridge::encode (bridge::toPlugin, fields);
    bool all7bit = true;

    for (size_t i = 1; i + 1 < bytes.size(); ++i)
        all7bit = all7bit && bytes[i] < 0x80;

    expect (bytes.front() == 0xF0 && bytes.back() == 0xF7 && all7bit, "sysex: F0..F7, alles 7-bit");

    unsigned char dir = 0;
    std::vector<std::string> got;
    expect (bridge::decode (bytes.data(), bytes.size(), dir, got), "decode lukt");
    expect (dir == bridge::toPlugin, "richting klopt");
    expect (got == fields, "velden komen ongeschonden terug");
    expect (bridge::decode (bytes.data() + 1, bytes.size() - 1, dir, got), "ook zonder F0 (zoals FL het geeft)");
    const unsigned char other[] = { 0xF0, 0x7E, 0x00, 0x06, 0x01, 0xF7 };
    expect (! bridge::decode (other, sizeof (other), dir, got), "vreemde sysex genegeerd");
}

static void testSumToMaster()
{
    // Drie stems door een "master" met een harde limiter: de som klopt dan niet.
    const int n = 48000;
    Channels a (2, std::vector<float> (n)), b (2, std::vector<float> (n)), c (2, std::vector<float> (n));

    for (int i = 0; i < n; ++i)
    {
        const float t = (float) i / 48000.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            a[ch][i] = 0.6f * std::sin (2.0f * 3.14159f * 110.0f * t);
            b[ch][i] = (i > n / 2) ? 0.5f * std::sin (2.0f * 3.14159f * 440.0f * t) : 0.0f;   // stil in de eerste helft
            c[ch][i] = 0.0f;                                                                    // helemaal stil
        }
    }

    auto limit = [] (float x) { return std::max (-0.7f, std::min (0.7f, x)); };

    Channels mix (2, std::vector<float> (n));
    std::vector<Channels> stems;

    for (const auto* s : { &a, &b, &c })
    {
        Channels limited (2, std::vector<float> (n));
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                limited[ch][i] = limit ((*s)[ch][i]);
        stems.push_back (limited);
    }

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
            mix[ch][i] = limit (a[ch][i] + b[ch][i] + c[ch][i]);

    const auto report = distributeResidual (mix, stems);

    expect (report.residualDb() > -60.0, "sum: er was een echte rest om te verdelen");
    expect (report.maxSumError < 1.0e-5, "sum: nieuwe stems tellen exact op tot de mix");

    double silentMax = 0.0, firstHalfB = 0.0;
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int i = 0; i < n; ++i)
            silentMax = std::max (silentMax, (double) std::fabs (stems[2][ch][i]));
        for (int i = 0; i < n / 2 - 2048; ++i)
            firstHalfB = std::max (firstHalfB, (double) std::fabs (stems[1][ch][i]));
    }

    expect (silentMax < 1.0e-6, "sum: een stille stem krijgt niets van de rest");
    expect (firstHalfB < 1.0e-6, "sum: een stem krijgt niets waar hij stil is");

    // Stille mix en stille stems: niets kapot.
    Channels quiet (2, std::vector<float> (1000, 0.0f));
    std::vector<Channels> quietStems { quiet, quiet };
    const auto r2 = distributeResidual (quiet, quietStems);
    expect (r2.maxSumError == 0.0 && r2.residualDb() == -200.0, "sum: stille mix blijft stil");

    // Uitlijnen.
    Channels src (1, std::vector<float> { 1, 2, 3, 4 });
    auto late = alignTo (src, 2, 6, 2);
    expect (late.size() == 2 && late[1][2] == 1.0f && late[0][0] == 0.0f && late[0][5] == 4.0f, "align: late start krijgt nullen vooraan, mono naar stereo");
    auto early = alignTo (src, -1, 3, 1);
    expect (early[0][0] == 2.0f && early[0][2] == 4.0f, "align: vroege start knipt het begin weg");

    // Posities.
    const auto pos = parseStartPositions ("01 Kick.wav=0\n02 Bas=1.wav=512\r\nkapot\n01 Kick.wav=-3\n");
    expect (pos.size() == 2 && pos[0].second == -3 && pos[1].first == "02 Bas=1.wav" && pos[1].second == 512, "posities: parse, laatste wint, '=' in naam");
    expect (parseStartPositions (formatStartPositions (pos)) == pos, "posities: heen en terug");
}

static void writePcm24 (const std::string& path, const Channels& audio, int rate)
{
    const int ch = (int) audio.size();
    const uint32_t frames = (uint32_t) audio[0].size();
    const uint32_t data = frames * (uint32_t) ch * 3;
    std::FILE* f = std::fopen (path.c_str(), "wb");
    auto w32 = [&] (uint32_t v) { unsigned char b[4] = { (unsigned char) v, (unsigned char) (v >> 8), (unsigned char) (v >> 16), (unsigned char) (v >> 24) }; std::fwrite (b, 1, 4, f); };
    auto w16 = [&] (uint16_t v) { unsigned char b[2] = { (unsigned char) v, (unsigned char) (v >> 8) }; std::fwrite (b, 1, 2, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + data); std::fwrite ("WAVEfmt ", 1, 8, f);
    w32 (16); w16 (1); w16 ((uint16_t) ch); w32 ((uint32_t) rate); w32 ((uint32_t) rate * ch * 3); w16 ((uint16_t) (ch * 3)); w16 (24);
    std::fwrite ("data", 1, 4, f); w32 (data);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < ch; ++c)
        {
            const float x = std::max (-1.0f, std::min (1.0f, audio[(size_t) c][i]));
            const int32_t s = (int32_t) std::lrint (x * 8388607.0f);
            unsigned char b[3] = { (unsigned char) s, (unsigned char) (s >> 8), (unsigned char) (s >> 16) };
            std::fwrite (b, 1, 3, f);
        }
    std::fclose (f);
}

static void testSumFiles()
{
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "solorender_sum_test";
    fs::remove_all (dir);
    fs::create_directories (dir);

    const int rate = 48000, n = 20000, offset = 300;
    Channels a (2, std::vector<float> (n)), b (2, std::vector<float> (n)), mixSrc (2, std::vector<float> (n));
    auto limit = [] (float x) { return std::max (-0.5f, std::min (0.5f, x)); };

    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c)
        {
            const float t = (float) i / rate;
            const float x = 0.45f * std::sin (6.2831853f * 220.0f * t + c);
            const float y = (i > 7000) ? 0.4f * std::sin (6.2831853f * 330.0f * t) : 0.0f;
            a[c][i] = limit (x);
            b[c][i] = limit (y);
            mixSrc[c][i] = limit (x + y);
        }

    // Stem b is iets later begonnen: in het bestand ontbreken de eerste 'offset' samples.
    Channels bLate (2);
    for (int c = 0; c < 2; ++c)
        bLate[c].assign (b[c].begin() + offset, b[c].end());

    writePcm24 ((dir / "mix.wav").string(), mixSrc, rate);
    writePcm24 ((dir / "a.wav").string(), a, rate);
    writePcm24 ((dir / "b.wav").string(), bLate, rate);

    SumJob job;
    job.mixPath = (dir / "mix.wav").string();
    job.stemIn = { (dir / "a.wav").string(), (dir / "b.wav").string() };
    job.stemStart = { 0, offset };
    job.stemOut = { (dir / "a out.wav").string(), (dir / "b out.wav").string() };

    SumReport report;
    std::string error;
    std::atomic<float> progress { 0.0f };
    const bool ok = sumStemsToMix (job, report, error, &progress, 256, 4);   // kleine stukken: test de naden
    expect (ok, "sumfiles: gelukt (" + error + ")");
    expect (progress.load() > 0.999f, "sumfiles: voortgang tot 1");

    WavFileReader ra, rb, rm;
    std::string e2;
    expect (ra.open (job.stemOut[0], e2) && rb.open (job.stemOut[1], e2) && rm.open (job.mixPath, e2), "sumfiles: uitvoer leesbaar");
    expect (ra.length() == n && rb.length() == n, "sumfiles: lengte gelijk aan mix");

    Channels oa, ob, om;
    ra.read (0, n, oa); rb.read (0, n, ob); rm.read (0, n, om);
    double maxErr = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            maxErr = std::max (maxErr, (double) std::fabs (oa[c][i] + ob[c][i] - om[c][i]));
    expect (maxErr < 1.0e-5, "sumfiles: stems uit bestand tellen op tot de mix");

    // Gelijk aan alles in één keer (dus geen naden tussen de stukken).
    Channels ma, mb;
    WavFileReader ia, ib;
    ia.open (job.stemIn[0], e2); ib.open (job.stemIn[1], e2);
    ia.read (0, n, ma); ib.read (-offset, n, mb);
    std::vector<Channels> whole { ma, mb };
    distributeResidual (om, whole, 256);
    double seam = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            seam = std::max (seam, (double) std::fabs (whole[0][c][i] - oa[c][i]));
    expect (seam < 1.0e-6, "sumfiles: in stukken = in één keer");

    double early = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 6000; ++i)
            early = std::max (early, (double) std::fabs (ob[c][i]));
    expect (early < 1.0e-6, "sumfiles: late stem blijft stil waar hij stil was");

    fs::remove_all (dir);
}

static void testGroups()
{
    expect (groupKey ("Lead 1") == "lead" && groupKey ("lead2") == "lead" && groupKey ("Lead-03") == "lead", "group: Lead-varianten");
    expect (groupKey ("ADL1") == "adl" && groupKey ("adl 2") == "adl", "group: adl");
    expect (groupKey ("Pad (3)") == "pad", "group: haakjes");
    expect (groupKey ("Insert 4").empty() && groupKey ("Track 2").empty() && groupKey ("808").empty() && groupKey ("").empty(),
            "group: standaardnamen en alleen-cijfers nooit");
    expect (groupDisplayName ("Lead 2") == "Lead" && groupDisplayName ("Kick") == "Kick", "group: weergavenaam");

    const auto groups = findTrackGroups ({ { 2, "Lead 1" }, { 3, "Kick" }, { 4, "Lead 2" }, { 5, "Insert 5" },
                                           { 6, "Insert 6" }, { 7, "ADL1" }, { 8, "adl 2" }, { 9, "lead 3" } });
    expect (groups.size() == 2, "group: twee groepen (lead, adl), standaard-inserts niet");
    expect (groups.size() == 2 && groups[0].name == "Lead" && groups[0].tracks == std::vector<int> { 2, 4, 9 }, "group: lead = 2,4,9");
    expect (groups.size() == 2 && groups[1].name == "ADL" && groups[1].tracks == std::vector<int> { 7, 8 }, "group: adl = 7,8");

    // Sheet: groep vervangt de losse passes, op de plek van het eerste lid; dry lid blijft los.
    const auto text = mixStemsSheetText ("2-9", true, "Mix stems", "8", groups);
    expect (text.find ("group: Lead = 2,4,9") != std::string::npos, "group: sheet-regel");
    const auto sheet = parseSheet (text, 16);
    expect (sheet.error.empty(), "group: sheet zonder fout (" + sheet.error + ")");

    std::vector<std::string> names;
    for (const auto& p : sheet.passes)
        names.push_back (p.name);

    // 2..9: Lead(2,4,9) op plek van 2, dan 3,5,6,7, 8 (dry, los), Mix. ADL heeft maar 1 niet-dry lid -> geen groep.
    const std::vector<std::string> want { "Lead", "Track 3", "Track 5", "Track 6", "Track 7", "Track 8", "Mix" };
    expect (names == want, "group: volgorde van de passes");
    expect (sheet.passes[0].groupTracks == std::vector<int> { 2, 4, 9 } && sheet.passes[0].soloTrack == 0, "group: pass met leden");
    expect (sheet.passes[0].contains (4) && ! sheet.passes[0].contains (3), "group: contains");
    expect (masterStemFileName (sheet.passes[0], 1, "") == "01 Lead.wav", "group: bestandsnaam");
    expect (sheet.passes[5].fxOff, "group: dry lid blijft los en dry");
}

static void testBatchNames()
{
    Batch b;
    b.name = "Puma vocals";
    b.tracks = { 2, 3, 9 };
    b.dry = { 3 };
    b.names = { { 2, "Lead" }, { 3, "Adlibs; dub=1" }, { 9, "Vocals | bus" } };

    const auto text = formatBatches ({ b });
    const auto back = parseBatches (text);
    expect (back.size() == 1, "batchnamen: 1 batch terug");
    if (back.size() == 1)
    {
        expect (back[0].tracks == std::vector<int> ({ 2, 3, 9 }) && back[0].dry == std::vector<int> ({ 3 }), "batchnamen: stems en dry blijven");
        expect (back[0].names.size() == 3, "batchnamen: 3 namen");
        expect (back[0].names.at (2) == "Lead", "batchnamen: naam 2");
        expect (back[0].names.at (3) == "Adlibs  dub 1", "batchnamen: ; en = worden spatie");
        expect (back[0].names.at (9) == "Vocals   bus", "batchnamen: | wordt spatie");
    }

    // Oude regels zonder 4e kolom blijven werken
    const auto old = parseBatches ("Oud | 1-3 | 2\n");
    expect (old.size() == 1 && old[0].names.empty() && old[0].dry == std::vector<int> ({ 2 }), "batchnamen: oud formaat");

    expect (isDefaultTrackName ("Insert 3") && isDefaultTrackName ("Track 12") && isDefaultTrackName ("") && isDefaultTrackName ("  7 "),
            "standaardnaam: Insert/Track/leeg/cijfer");
    expect (! isDefaultTrackName ("Lead") && ! isDefaultTrackName ("Lead 2") && ! isDefaultTrackName ("FX"), "standaardnaam: echte namen niet");
}

static double toneLevel (const std::vector<float>& x, double freq, double rate, size_t from, size_t to)
{
    // Amplitude van een sinus op 'freq' (projectie op sin/cos), alleen in [from, to)
    double sr = 0.0, si = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        const double ph = 6.283185307179586 * freq * (double) i / rate;
        sr += x[i] * std::cos (ph);
        si += x[i] * std::sin (ph);
    }
    return 2.0 * std::sqrt (sr * sr + si * si) / (double) (to - from);
}

static void testConvert()
{
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "solorender_convert_test";
    fs::remove_all (dir);
    fs::create_directories (dir);

    // 1 kHz + 21 kHz (die laatste moet bij 48k -> 44,1k niet als alias terugkomen) op 48 kHz
    const int rate = 48000, n = 48000;
    Channels src (2, std::vector<float> (n));
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c)
            src[c][i] = 0.5f * (float) std::sin (6.283185307179586 * 1000.0 * i / rate)
                      + (c == 0 ? 0.25f * (float) std::sin (6.283185307179586 * 23000.0 * i / rate) : 0.0f);

    const auto in = (dir / "in.wav").string();
    writePcm24 (in, src, rate);

    // 48k -> 44,1k, 24-bit
    {
        const auto out = (dir / "441.wav").string();
        std::string err;
        std::atomic<float> prog { 0.0f };
        expect (convertWav (in, out, WavFormat { 44100.0, 24 }, err, &prog), "convert: 48k->44,1k lukt (" + err + ")");
        expect (prog.load() > 0.99f, "convert: voortgang tot 100%");

        WavFileReader r;
        expect (r.open (out, err), "convert: uitvoer leesbaar");
        expect (std::abs (r.rate() - 44100.0) < 0.5, "convert: nieuwe samplerate in header");
        expect (std::abs (r.length() - 44100) <= 1, "convert: lengte klopt (1 s)");

        Channels y;
        r.read (0, (int) r.length(), y);
        const double a1k = toneLevel (y[1], 1000.0, 44100.0, 2000, 42000);
        expect (std::abs (a1k - 0.5) < 0.005, "convert: 1 kHz blijft 0,5 (" + std::to_string (a1k) + ")");

        // 23 kHz zou als 44,1 - 23 = 21,1 kHz terugvouwen: moet weg zijn (< -60 dB t.o.v. 0,25)
        const double alias = toneLevel (y[0], 21100.0, 44100.0, 2000, 42000);
        expect (alias < 0.25 * 0.001, "convert: geen aliasing (" + std::to_string (alias) + ")");

        // Precies gelijk lopen (geen vertraging): fase van 1 kHz vergelijken met de ideale sinus
        double maxErr = 0.0;
        for (int i = 2000; i < 42000; ++i)
            maxErr = std::max (maxErr, std::abs ((double) y[1][i] - 0.5 * std::sin (6.283185307179586 * 1000.0 * i / 44100.0)));
        expect (maxErr < 0.003, "convert: in fase, geen vertraging (" + std::to_string (maxErr) + ")");
    }

    // Alleen bitdiepte: 16-bit, zelfde samplerate
    {
        const auto out = (dir / "16.wav").string();
        std::string err;
        expect (convertWav (in, out, WavFormat { 0.0, 16 }, err), "convert: 16-bit lukt");
        WavFileReader r;
        expect (r.open (out, err) && r.length() == n && std::abs (r.rate() - rate) < 0.5, "convert: 16-bit lengte/rate gelijk");
        Channels y;
        r.read (0, n, y);
        double maxErr = 0.0;
        for (int i = 0; i < n; ++i)
            maxErr = std::max (maxErr, std::abs ((double) y[1][i] - (double) src[1][i]));
        expect (maxErr < 3.0 / 32768.0, "convert: 16-bit fout binnen dither (" + std::to_string (maxErr * 32768.0) + " LSB)");
    }

    // 32-bit float + omhoog naar 96k
    {
        const auto out = (dir / "96.wav").string();
        std::string err;
        expect (convertWav (in, out, WavFormat { 96000.0, 32 }, err), "convert: 96k float lukt");
        WavFileReader r;
        expect (r.open (out, err) && std::abs (r.length() - 96000) <= 1, "convert: 96k lengte");
        Channels y;
        r.read (0, (int) r.length(), y);
        const double a1k = toneLevel (y[1], 1000.0, 96000.0, 4000, 92000);
        expect (std::abs (a1k - 0.5) < 0.005, "convert: 96k 1 kHz blijft 0,5");
    }

    std::string err;
    expect (! convertWav (in, in, WavFormat {}, err), "convert: weigert in == uit");
    fs::remove_all (dir);
}

int main()
{
    testParsing();
    testActiveAndTake();
    testErrors();
    testGating();
    testRecorder();
    testOfflineRecorder();
    testMixStems();
    testDryBatchesBridge();
    testSumToMaster();
    testSumFiles();
    testGroups();
    testConvert();
    testBatchNames();

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
