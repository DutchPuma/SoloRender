#include "SumToMaster.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <sstream>

namespace solorender
{
double SumReport::residualDb() const
{
    if (mixRms <= 1.0e-12)
        return -200.0;

    if (residualRms <= 1.0e-12)
        return -200.0;

    return 20.0 * std::log10 (residualRms / mixRms);
}

SumReport distributeResidual (const Channels& mix, std::vector<Channels>& stems, int blockSize)
{
    SumReport report;

    const size_t numStems = stems.size();
    const size_t numChannels = mix.size();

    if (numStems == 0 || numChannels == 0)
        return report;

    const size_t length = mix[0].size();
    blockSize = std::max (16, blockSize);
    const size_t numBlocks = (length + (size_t) blockSize - 1) / (size_t) blockSize;

    double mixSq = 0.0, resSq = 0.0;

    for (size_t ch = 0; ch < numChannels; ++ch)
    {
        // Rest = mix - som van de stems.
        std::vector<float> residual (mix[ch]);

        for (const auto& stem : stems)
            for (size_t i = 0; i < length; ++i)
                residual[i] -= stem[ch][i];

        for (size_t i = 0; i < length; ++i)
        {
            mixSq += (double) mix[ch][i] * mix[ch][i];
            resSq += (double) residual[i] * residual[i];
            report.mixPeak = std::max (report.mixPeak, (double) std::fabs (mix[ch][i]));
        }

        // Gewichten per blok: energie van de stem / totale energie.
        // weights[b * numStems + s]
        std::vector<double> weights (numBlocks * numStems, 1.0 / (double) numStems);

        for (size_t b = 0; b < numBlocks; ++b)
        {
            const size_t from = b * (size_t) blockSize;
            const size_t to = std::min (length, from + (size_t) blockSize);
            double total = 0.0;
            std::vector<double> energy (numStems, 0.0);

            for (size_t s = 0; s < numStems; ++s)
            {
                double e = 0.0;

                for (size_t i = from; i < to; ++i)
                    e += (double) stems[s][ch][i] * stems[s][ch][i];

                energy[s] = e;
                total += e;
            }

            if (total > 1.0e-12)
                for (size_t s = 0; s < numStems; ++s)
                    weights[b * numStems + s] = energy[s] / total;
        }

        // Lineair interpoleren tussen blokmiddens, zodat de gewichten geen sprongen maken.
        // Interpolatie van vectoren die elk tot 1 optellen telt ook weer tot 1 op.
        const double half = blockSize * 0.5;

        for (size_t i = 0; i < length; ++i)
        {
            const double pos = ((double) i - half) / (double) blockSize;
            size_t b0 = 0, b1 = 0;
            double t = 0.0;

            if (pos <= 0.0)
            {
                b0 = b1 = 0;
            }
            else
            {
                b0 = std::min ((size_t) pos, numBlocks - 1);
                b1 = std::min (b0 + 1, numBlocks - 1);
                t = pos - (double) b0;
            }

            // De laatste stem krijgt wat er overblijft, zo is de som exact.
            double given = 0.0;

            for (size_t s = 0; s + 1 < numStems; ++s)
            {
                const double w = weights[b0 * numStems + s] * (1.0 - t) + weights[b1 * numStems + s] * t;
                const float add = (float) (w * residual[i]);
                stems[s][ch][i] += add;
                given += add;
            }

            stems[numStems - 1][ch][i] += (float) (residual[i] - given);
        }

        // Controle: tel de nieuwe stems op en vergelijk met de mix.
        for (size_t i = 0; i < length; ++i)
        {
            double sum = 0.0;

            for (const auto& stem : stems)
                sum += stem[ch][i];

            report.maxSumError = std::max (report.maxSumError, std::fabs (sum - (double) mix[ch][i]));
        }
    }

    const double n = (double) (length * numChannels);

    if (n > 0)
    {
        report.mixRms = std::sqrt (mixSq / n);
        report.residualRms = std::sqrt (resSq / n);
    }

    return report;
}

Channels alignTo (const Channels& audio, int64_t startSample, int64_t length, int numChannels)
{
    Channels out ((size_t) std::max (0, numChannels), std::vector<float> ((size_t) std::max<int64_t> (0, length), 0.0f));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        // Mono-bron naar stereo: herhaal het laatste beschikbare kanaal.
        if (audio.empty())
            break;

        const auto& src = audio[(size_t) std::min (ch, (int) audio.size() - 1)];

        for (int64_t i = 0; i < length; ++i)
        {
            const int64_t from = i - startSample;   // song-sample i staat in de bron op i - start

            if (from >= 0 && from < (int64_t) src.size())
                out[(size_t) ch][(size_t) i] = src[(size_t) from];
        }
    }

    return out;
}

std::string formatStartPositions (const std::vector<std::pair<std::string, int64_t>>& positions)
{
    std::string text;

    for (const auto& p : positions)
        text += p.first + "=" + std::to_string (p.second) + "\n";

    return text;
}

std::vector<std::pair<std::string, int64_t>> parseStartPositions (const std::string& text)
{
    std::vector<std::pair<std::string, int64_t>> result;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();

        const auto eq = line.rfind ('=');

        if (eq == std::string::npos || eq == 0)
            continue;

        try
        {
            const auto value = std::stoll (line.substr (eq + 1));
            const auto name = line.substr (0, eq);

            // Laatste waarde per naam wint (een opnieuw gerenderde pass vervangt de oude).
            auto it = std::find_if (result.begin(), result.end(), [&] (const auto& p) { return p.first == name; });

            if (it != result.end())
                it->second = value;
            else
                result.emplace_back (name, value);
        }
        catch (...) {}
    }

    return result;
}
} // namespace solorender

//==============================================================================
namespace solorender
{
namespace
{
uint32_t le32 (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
uint16_t le16 (const unsigned char* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

bool seekTo (std::FILE* f, int64_t pos)
{
#if defined(_WIN32)
    return _fseeki64 (f, pos, SEEK_SET) == 0;
#else
    return fseeko (f, (off_t) pos, SEEK_SET) == 0;
#endif
}

std::FILE* openFile (const std::string& path, const char* mode)
{
#if defined(_WIN32)
    // UTF-8 pad (ook met accenten) naar een Windows-pad
    const auto p = std::filesystem::u8path (path);
    std::wstring m (mode, mode + std::char_traits<char>::length (mode));
    return _wfopen (p.c_str(), m.c_str());
#else
    return std::fopen (path.c_str(), mode);
#endif
}

void put32 (unsigned char* p, uint32_t v) { p[0] = (unsigned char) v; p[1] = (unsigned char) (v >> 8); p[2] = (unsigned char) (v >> 16); p[3] = (unsigned char) (v >> 24); }
void put16 (unsigned char* p, uint16_t v) { p[0] = (unsigned char) v; p[1] = (unsigned char) (v >> 8); }
} // namespace

WavFileReader::~WavFileReader()
{
    if (file != nullptr)
        std::fclose (file);
}

bool WavFileReader::open (const std::string& path, std::string& error)
{
    file = openFile (path, "rb");

    if (file == nullptr)
    {
        error = "kan niet openen: " + path;
        return false;
    }

    unsigned char head[12];

    if (std::fread (head, 1, 12, file) != 12 || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "WAVE", 4) != 0)
    {
        error = "geen WAV: " + path;
        return false;
    }

    int64_t pos = 12;
    bool haveFmt = false;

    for (;;)
    {
        unsigned char ch[8];

        if (! seekTo (file, pos) || std::fread (ch, 1, 8, file) != 8)
            break;

        const uint32_t size = le32 (ch + 4);

        if (std::memcmp (ch, "fmt ", 4) == 0)
        {
            std::vector<unsigned char> fmt (std::max<uint32_t> (size, 16));

            if (std::fread (fmt.data(), 1, size, file) != size)
                break;

            uint16_t tag = le16 (fmt.data());
            numChannels = le16 (fmt.data() + 2);
            sampleRate = (double) le32 (fmt.data() + 4);
            bits = le16 (fmt.data() + 14);

            if (tag == 0xFFFE && size >= 26)
                tag = le16 (fmt.data() + 24);   // subformat GUID begint met de echte tag

            isFloat = (tag == 3);
            haveFmt = (tag == 1 || tag == 3);
        }
        else if (std::memcmp (ch, "data", 4) == 0)
        {
            dataOffset = pos + 8;

            if (haveFmt && numChannels > 0 && bits > 0)
            {
                bytesPerFrame = numChannels * (bits / 8);
                int64_t dataSize = size;

                // Een opname die niet netjes is afgesloten kan size 0 of te groot hebben.
                seekTo (file, 0);
                std::fseek (file, 0, SEEK_END);
#if defined(_WIN32)
                const int64_t fileSize = _ftelli64 (file);
#else
                const int64_t fileSize = (int64_t) ftello (file);
#endif
                if (dataSize == 0 || dataOffset + dataSize > fileSize)
                    dataSize = fileSize - dataOffset;

                numFrames = bytesPerFrame > 0 ? dataSize / bytesPerFrame : 0;
            }

            break;
        }

        pos += 8 + size + (size & 1);
    }

    if (! haveFmt || dataOffset == 0 || bytesPerFrame <= 0)
    {
        error = "onbekend WAV-formaat: " + path;
        return false;
    }

    if (! (bits == 16 || bits == 24 || bits == 32) || (isFloat && bits != 32))
    {
        error = "WAV met " + std::to_string (bits) + " bits wordt niet ondersteund: " + path;
        return false;
    }

    return true;
}

bool WavFileReader::read (int64_t start, int count, Channels& out)
{
    out.assign ((size_t) numChannels, std::vector<float> ((size_t) std::max (0, count), 0.0f));

    const int64_t from = std::max<int64_t> (0, start);
    const int64_t to = std::min<int64_t> (numFrames, start + count);

    if (to <= from)
        return true;

    const int64_t frames = to - from;
    raw.resize ((size_t) (frames * bytesPerFrame));

    if (! seekTo (file, dataOffset + from * bytesPerFrame)
        || std::fread (raw.data(), 1, raw.size(), file) != raw.size())
        return false;

    const int bytes = bits / 8;

    for (int64_t f = 0; f < frames; ++f)
    {
        const unsigned char* p = raw.data() + f * bytesPerFrame;
        const size_t dst = (size_t) (from - start + f);

        for (int c = 0; c < numChannels; ++c, p += bytes)
        {
            float v = 0.0f;

            if (isFloat)
            {
                const uint32_t u = le32 (p);
                std::memcpy (&v, &u, 4);
            }
            else if (bits == 16)
                v = (float) (int16_t) le16 (p) / 32768.0f;
            else if (bits == 24)
            {
                int32_t s = (int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8;
                v = (float) s / 8388608.0f;
            }
            else
                v = (float) ((double) (int32_t) le32 (p) / 2147483648.0);

            out[(size_t) c][dst] = v;
        }
    }

    return true;
}

FloatWavWriter::~FloatWavWriter()
{
    close();
}

bool FloatWavWriter::open (const std::string& path, int channels, double rate, std::string& error)
{
    file = openFile (path, "wb");

    if (file == nullptr)
    {
        error = "kan niet schrijven: " + path;
        return false;
    }

    numChannels = channels;
    sampleRate = rate;
    frames = 0;
    writeHeader();
    return true;
}

void FloatWavWriter::writeHeader()
{
    // RIFF + fmt (18) + fact + data = 58 bytes header
    unsigned char h[58] = {};
    const uint64_t dataBytes = frames * (uint64_t) numChannels * 4;
    const uint32_t data32 = (uint32_t) std::min<uint64_t> (dataBytes, 0xFFFFFFFFull - 58);

    std::memcpy (h, "RIFF", 4);
    put32 (h + 4, 50 + data32);
    std::memcpy (h + 8, "WAVE", 4);
    std::memcpy (h + 12, "fmt ", 4);
    put32 (h + 16, 18);
    put16 (h + 20, 3);   // IEEE float
    put16 (h + 22, (uint16_t) numChannels);
    put32 (h + 24, (uint32_t) sampleRate);
    put32 (h + 28, (uint32_t) (sampleRate * numChannels * 4));
    put16 (h + 32, (uint16_t) (numChannels * 4));
    put16 (h + 34, 32);
    put16 (h + 36, 0);
    std::memcpy (h + 38, "fact", 4);
    put32 (h + 42, 4);
    put32 (h + 46, (uint32_t) std::min<uint64_t> (frames, 0xFFFFFFFFull));
    std::memcpy (h + 50, "data", 4);
    put32 (h + 54, data32);

    seekTo (file, 0);
    std::fwrite (h, 1, sizeof (h), file);
}

bool FloatWavWriter::write (const Channels& in, size_t from, size_t count)
{
    if (file == nullptr)
        return false;

    interleaved.resize (count * (size_t) numChannels);

    for (size_t i = 0; i < count; ++i)
        for (int c = 0; c < numChannels; ++c)
            interleaved[i * (size_t) numChannels + (size_t) c] = in[(size_t) std::min (c, (int) in.size() - 1)][from + i];

    // Little-endian float (Mac/Windows zijn beide little-endian).
    if (std::fwrite (interleaved.data(), sizeof (float), interleaved.size(), file) != interleaved.size())
        return false;

    frames += count;
    return true;
}

bool FloatWavWriter::close()
{
    if (file == nullptr)
        return true;

    writeHeader();
    const bool ok = std::fclose (file) == 0;
    file = nullptr;
    return ok;
}

bool sumStemsToMix (const SumJob& job, SumReport& report, std::string& error,
                    std::atomic<float>* progress, int blockSize, int segmentBlocks)
{
    report = {};
    const size_t n = job.stemIn.size();

    if (n == 0 || job.stemOut.size() != n)
    {
        error = "geen stems";
        return false;
    }

    WavFileReader mix;

    if (! mix.open (job.mixPath, error))
        return false;

    std::vector<std::unique_ptr<WavFileReader>> in;

    for (const auto& path : job.stemIn)
    {
        in.push_back (std::make_unique<WavFileReader>());

        if (! in.back()->open (path, error))
            return false;

        if (std::abs (in.back()->rate() - mix.rate()) > 0.5)
        {
            error = "andere samplerate dan de mix: " + path;
            return false;
        }
    }

    const int chans = mix.channels();
    const int64_t total = std::max<int64_t> (0, job.mixStart) + mix.length();   // song-lengte vanaf 0

    std::vector<std::unique_ptr<FloatWavWriter>> out;

    for (const auto& path : job.stemOut)
    {
        out.push_back (std::make_unique<FloatWavWriter>());

        if (! out.back()->open (path, chans, mix.rate(), error))
            return false;
    }

    blockSize = std::max (16, blockSize);
    const int64_t B = blockSize;
    const int64_t S = (int64_t) std::max (1, segmentBlocks) * B;
    double mixSq = 0.0, resSq = 0.0, count = 0.0;

    for (int64_t segStart = 0; segStart < total; segStart += S)
    {
        const int64_t segEnd = std::min (total, segStart + S);
        const int64_t base = std::max<int64_t> (0, segStart - B);   // één blok context ervoor
        const int64_t top = std::min (total, segEnd + B);           // en erna
        const int len = (int) (top - base);

        Channels mixBuf;
        if (! mix.read (base - job.mixStart, len, mixBuf))
        {
            error = "lezen mislukt: " + job.mixPath;
            return false;
        }

        std::vector<Channels> stems (n);

        for (size_t s = 0; s < n; ++s)
        {
            Channels raw;
            const int64_t start = s < job.stemStart.size() ? job.stemStart[s] : 0;

            if (! in[s]->read (base - start, len, raw))
            {
                error = "lezen mislukt: " + job.stemIn[s];
                return false;
            }

            // zelfde aantal kanalen als de mix (mono -> herhaal)
            stems[s].assign ((size_t) chans, {});
            for (int c = 0; c < chans; ++c)
                stems[s][(size_t) c] = raw[(size_t) std::min (c, (int) raw.size() - 1)];
        }

        const auto seg = distributeResidual (mixBuf, stems, blockSize);
        report.maxSumError = std::max (report.maxSumError, seg.maxSumError);
        report.mixPeak = std::max (report.mixPeak, seg.mixPeak);
        const double segN = (double) len * chans;
        mixSq += seg.mixRms * seg.mixRms * segN;
        resSq += seg.residualRms * seg.residualRms * segN;
        count += segN;

        for (size_t s = 0; s < n; ++s)
            if (! out[s]->write (stems[s], (size_t) (segStart - base), (size_t) (segEnd - segStart)))
            {
                error = "schrijven mislukt (schijf vol?): " + job.stemOut[s];
                return false;
            }

        if (progress != nullptr)
            progress->store ((float) segEnd / (float) std::max<int64_t> (1, total));
    }

    for (size_t s = 0; s < n; ++s)
        if (! out[s]->close())
        {
            error = "afsluiten mislukt: " + job.stemOut[s];
            return false;
        }

    if (count > 0)
    {
        report.mixRms = std::sqrt (mixSq / count);
        report.residualRms = std::sqrt (resSq / count);
    }

    return true;
}


//==============================================================================
// Formaat omzetten: samplerate (windowed sinc) en bitdiepte (16/24 PCM, 32 float).
namespace
{
constexpr double kPi = 3.14159265358979323846;

double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    const double y = x * x / 4.0;

    for (int k = 1; k < 64; ++k)
    {
        term *= y / ((double) k * (double) k);
        sum += term;

        if (term < sum * 1e-17)
            break;
    }

    return sum;
}

/** Tabel van de filterkern h(x), x in nuldoorgangen van de afsnijfrequentie, 0..zeros. */
class SincKernel
{
public:
    SincKernel (int zeroCrossings, double beta) : zeros (zeroCrossings)
    {
        table.resize ((size_t) (zeros * perZero + 2));
        const double i0b = besselI0 (beta);

        for (size_t i = 0; i < table.size(); ++i)
        {
            const double x = (double) i / perZero;            // in nuldoorgangen
            const double r = x / (double) zeros;

            if (r >= 1.0) { table[i] = 0.0; continue; }

            const double sinc = x == 0.0 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double w = besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b;
            table[i] = sinc * w;
        }
    }

    double operator() (double x) const noexcept        // x in nuldoorgangen, mag negatief
    {
        x = std::abs (x) * perZero;
        const auto i = (size_t) x;

        if (i + 1 >= table.size())
            return 0.0;

        const double f = x - (double) i;
        return table[i] + (table[i + 1] - table[i]) * f;
    }

    int zeros;

private:
    static constexpr int perZero = 2048;
    std::vector<double> table;
};

class PcmWavWriter
{
public:
    ~PcmWavWriter() { if (file != nullptr) std::fclose (file); }

    bool open (const std::string& path, int chans, double rate, int bitsIn, std::string& error)
    {
        numChannels = chans; sampleRate = rate; bits = bitsIn;
        file = openFile (path, "wb");

        if (file == nullptr)
        {
            error = "Kan " + path + " niet schrijven.";
            return false;
        }

        writeHeader();
        return true;
    }

    /** in = [kanaal][frame], waarden -1..1 */
    bool write (const Channels& in, size_t count)
    {
        const int bytes = bits / 8;
        buffer.resize (count * (size_t) numChannels * (size_t) bytes);
        auto* p = buffer.data();

        for (size_t i = 0; i < count; ++i)
            for (int ch = 0; ch < numChannels; ++ch)
            {
                double v = in[(size_t) ch][i];

                if (bits == 32)
                {
                    const float f = (float) v;
                    std::memcpy (p, &f, 4);
                    p += 4;
                    continue;
                }

                const double scale = bits == 16 ? 32767.0 : 8388607.0;
                v *= scale;

                if (bits == 16)
                    v += uniform() - uniform();   // TPDF-dither, 1 LSB

                const double lim = scale;
                const auto s = (int32_t) std::lround (std::clamp (v, -lim - 1.0, lim));

                p[0] = (unsigned char) (s & 0xff);
                p[1] = (unsigned char) ((s >> 8) & 0xff);

                if (bits == 24)
                    p[2] = (unsigned char) ((s >> 16) & 0xff);

                p += bytes;
            }

        frames += count;
        return std::fwrite (buffer.data(), 1, buffer.size(), file) == buffer.size();
    }

    bool close()
    {
        if (file == nullptr)
            return false;

        writeHeader();
        const bool ok = std::fclose (file) == 0;
        file = nullptr;
        return ok;
    }

private:
    std::FILE* file = nullptr;
    int numChannels = 2, bits = 24;
    double sampleRate = 48000.0;
    uint64_t frames = 0;
    std::vector<unsigned char> buffer;
    uint32_t seed = 0x12345678u;

    double uniform() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return (double) (seed >> 8) / 16777216.0;   // 0..1
    }

    void writeHeader()
    {
        const bool isFloat = bits == 32;
        const uint32_t blockAlign = (uint32_t) numChannels * (uint32_t) (bits / 8);
        const uint64_t dataBytes = frames * blockAlign;
        const uint32_t data32 = (uint32_t) std::min<uint64_t> (dataBytes, 0xFFFFFFFFull - 64);
        unsigned char h[58] = {};
        const int fmtSize = isFloat ? 18 : 16;
        const int headerSize = isFloat ? 58 : 44;

        std::memcpy (h, "RIFF", 4);
        put32 (h + 4, (uint32_t) (headerSize - 8) + data32);
        std::memcpy (h + 8, "WAVE", 4);
        std::memcpy (h + 12, "fmt ", 4);
        put32 (h + 16, (uint32_t) fmtSize);
        put16 (h + 20, isFloat ? 3 : 1);
        put16 (h + 22, (uint16_t) numChannels);
        put32 (h + 24, (uint32_t) sampleRate);
        put32 (h + 28, (uint32_t) sampleRate * blockAlign);
        put16 (h + 32, (uint16_t) blockAlign);
        put16 (h + 34, (uint16_t) bits);

        if (isFloat)
        {
            put16 (h + 36, 0);
            std::memcpy (h + 38, "fact", 4);
            put32 (h + 42, 4);
            put32 (h + 46, (uint32_t) std::min<uint64_t> (frames, 0xFFFFFFFFull));
            std::memcpy (h + 50, "data", 4);
            put32 (h + 54, data32);
        }
        else
        {
            std::memcpy (h + 36, "data", 4);
            put32 (h + 40, data32);
        }

        seekTo (file, 0);
        std::fwrite (h, 1, (size_t) headerSize, file);
        std::fseek (file, 0, SEEK_END);
    }
};
} // namespace

bool convertWav (const std::string& inPath, const std::string& outPath, const WavFormat& format,
                 std::string& error, std::atomic<float>* progress)
{
    if (inPath == outPath)
    {
        error = "In- en uitvoerbestand zijn gelijk.";
        return false;
    }

    if (format.bits != 16 && format.bits != 24 && format.bits != 32)
    {
        error = "Onbekende bitdiepte.";
        return false;
    }

    WavFileReader reader;

    if (! reader.open (inPath, error))
        return false;

    const int chans = reader.channels();
    const double inRate = reader.rate();
    const double outRate = format.sampleRate > 0.0 ? format.sampleRate : inRate;
    const int64_t inLength = reader.length();
    const auto outLength = (int64_t) std::llround ((double) inLength * outRate / inRate);

    PcmWavWriter writer;

    if (! writer.open (outPath, chans, outRate, format.bits, error))
        return false;

    const bool resample = std::abs (outRate - inRate) > 0.5;
    const double step = inRate / outRate;                      // invoersamples per uitvoersample
    const double cutoff = std::min (1.0, outRate / inRate) * 0.95;   // t.o.v. invoer-Nyquist
    SincKernel kernel (48, 10.0);
    const double halfWidth = (double) kernel.zeros / cutoff;    // in invoersamples

    const int chunk = 16384;
    Channels in, out (chans, std::vector<float> ((size_t) chunk));

    for (int64_t o = 0; o < outLength; o += chunk)
    {
        const int n = (int) std::min<int64_t> (chunk, outLength - o);

        if (! resample)
        {
            if (! reader.read (o, n, in))
            {
                error = "Lezen mislukt: " + inPath;
                return false;
            }

            for (int ch = 0; ch < chans; ++ch)
                std::copy (in[(size_t) ch].begin(), in[(size_t) ch].begin() + n, out[(size_t) ch].begin());
        }
        else
        {
            const double t0 = (double) o * step;
            const auto first = (int64_t) std::floor (t0 - halfWidth) - 1;
            const auto last = (int64_t) std::ceil ((double) (o + n - 1) * step + halfWidth) + 1;
            const int span = (int) (last - first + 1);

            if (! reader.read (first, span, in))
            {
                error = "Lezen mislukt: " + inPath;
                return false;
            }

            std::vector<double> weights;

            for (int i = 0; i < n; ++i)
            {
                const double t = (double) (o + i) * step;
                const auto kLo = (int64_t) std::ceil (t - halfWidth);
                const auto kHi = (int64_t) std::floor (t + halfWidth);
                const auto taps = (size_t) (kHi - kLo + 1);

                // Gewichten één keer per uitvoersample, voor alle kanalen
                weights.resize (taps);
                for (size_t j = 0; j < taps; ++j)
                    weights[j] = kernel ((t - (double) (kLo + (int64_t) j)) * cutoff) * cutoff;

                for (int ch = 0; ch < chans; ++ch)
                {
                    const float* x = in[(size_t) ch].data() + (kLo - first);
                    double acc = 0.0;

                    for (size_t j = 0; j < taps; ++j)
                        acc += (double) x[j] * weights[j];

                    out[(size_t) ch][(size_t) i] = (float) acc;
                }
            }
        }

        if (! writer.write (out, (size_t) n))
        {
            error = "Schrijven mislukt: " + outPath;
            return false;
        }

        if (progress != nullptr)
            progress->store ((float) (o + n) / (float) std::max<int64_t> (1, outLength));
    }

    if (! writer.close())
    {
        error = "Afronden mislukt: " + outPath;
        return false;
    }

    return true;
}

} // namespace solorender
