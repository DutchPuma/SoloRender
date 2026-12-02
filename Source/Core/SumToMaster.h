#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace solorender
{
/**
    "Optellen tot mix": maak stems die samen precies de referentie-mix vormen.

    Elke stem is apart door de bussen en master-effecten gegaan. Een compressor of
    limiter op de master reageert op één stem anders dan op de hele mix, dus de som
    van de stems wijkt af van de mix. Dat verschil (rest = mix - som) verdelen we over
    de stems naar hun energie op dat moment: een luide stem krijgt meer van de rest
    dan een stille. Per sample tellen de gewichten op tot 1, dus de som van de nieuwe
    stems is exact de mix.

    Audio als [kanaal][sample]. Alle stems en de mix hebben hetzelfde aantal kanalen
    en dezelfde lengte (uitlijnen en opvullen gebeurt vóór deze stap, zie alignTo).
*/
using Channels = std::vector<std::vector<float>>;

struct SumReport
{
    double mixPeak = 0.0;        ///< piek van de mix (lineair)
    double residualRms = 0.0;    ///< RMS van de rest vóór verdelen (lineair)
    double mixRms = 0.0;         ///< RMS van de mix (lineair)
    double maxSumError = 0.0;    ///< grootste afwijking |som(nieuw) - mix| na verdelen

    /** Rest t.o.v. de mix in dB (bijv. -24). -200 bij een stille mix. */
    double residualDb() const;
};

/** Verdeel de rest over de stems (in place). blockSize = lengte van een energieblok. */
SumReport distributeResidual (const Channels& mix, std::vector<Channels>& stems, int blockSize = 1024);

/**
    Zet audio die op song-sample `startSample` begon op positie 0, met lengte `length`:
    voor een late start komen er nullen vooraan, voor een vroege start wordt het begin
    weggeknipt. Te kort: aanvullen met nullen. Te lang: afknippen.
*/
Channels alignTo (const Channels& audio, int64_t startSample, int64_t length, int numChannels);

//==============================================================================
// Bestanden: de stems lezen (16/24/32-bit PCM of 32-bit float WAV), uitlijnen, de rest
// verdelen en als 32-bit float WAV wegschrijven. In stukken, zodat een lang nummer met
// veel stems niet in één keer in het geheugen hoeft. Het resultaat is precies gelijk aan
// distributeResidual op de hele bestanden in één keer.

struct SumJob
{
    std::string mixPath;
    int64_t mixStart = 0;                  ///< song-sample waarop de mix-opname begon
    std::vector<std::string> stemIn;       ///< originele stems
    std::vector<int64_t> stemStart;        ///< song-sample per stem
    std::vector<std::string> stemOut;      ///< nieuwe stems (32-bit float)
};

/** progress (0..1) mag nullptr zijn. False + error bij een fout (dan zijn de outputs onvolledig). */
bool sumStemsToMix (const SumJob& job, SumReport& report, std::string& error,
                    std::atomic<float>* progress = nullptr, int blockSize = 1024, int segmentBlocks = 512);

/** Minimale WAV-lezer (voor de nabewerking en de tests). */
class WavFileReader
{
public:
    ~WavFileReader();
    bool open (const std::string& path, std::string& error);
    int channels() const noexcept { return numChannels; }
    double rate() const noexcept { return sampleRate; }
    int64_t length() const noexcept { return numFrames; }
    int bitsPerSample() const noexcept { return bits; }
    bool isFloatData() const noexcept { return isFloat; }
    /** Leest frames [start, start+count) naar out[kanaal]; buiten het bestand: nullen. */
    bool read (int64_t start, int count, Channels& out);

private:
    std::FILE* file = nullptr;
    int numChannels = 0, bits = 0, bytesPerFrame = 0;
    bool isFloat = false;
    double sampleRate = 0.0;
    int64_t dataOffset = 0, numFrames = 0;
    std::vector<unsigned char> raw;
};

/** Minimale 32-bit float WAV-schrijver. */
class FloatWavWriter
{
public:
    ~FloatWavWriter();
    bool open (const std::string& path, int numChannels, double sampleRate, std::string& error);
    bool write (const Channels& in, size_t from, size_t count);
    bool close();

private:
    std::FILE* file = nullptr;
    int numChannels = 0;
    double sampleRate = 0.0;
    uint64_t frames = 0;
    std::vector<float> interleaved;
    void writeHeader();
};

/** Doelformaat voor convertWav. sampleRate 0 = houden; bits 16, 24 of 32 (32 = float). */
struct WavFormat
{
    double sampleRate = 0.0;
    int bits = 24;
};

/**
    Zet een WAV om naar een andere samplerate en/of bitdiepte en schrijft hem naar `outPath`
    (mag niet gelijk zijn aan inPath). Samplerate-omzetting met een windowed-sinc filter
    (Kaiser, 48 nuldoorgangen per kant, anti-aliasing bij omlaag). 16-bit krijgt TPDF-dither.
    Werkt in stukken, dus ook lange bestanden passen in het geheugen.
*/
bool convertWav (const std::string& inPath, const std::string& outPath, const WavFormat& format,
                 std::string& error, std::atomic<float>* progress = nullptr);

/** Posities per bestand ("03 Kick.wav=1024" per regel) voor in de take-map. */
std::string formatStartPositions (const std::vector<std::pair<std::string, int64_t>>& positions);
std::vector<std::pair<std::string, int64_t>> parseStartPositions (const std::string& text);
} // namespace solorender
