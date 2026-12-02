#include "WavRecorder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace solorender
{
namespace
{
void put16 (unsigned char* p, std::uint16_t v)
{
    p[0] = (unsigned char) (v & 0xff);
    p[1] = (unsigned char) ((v >> 8) & 0xff);
}

void put32 (unsigned char* p, std::uint32_t v)
{
    p[0] = (unsigned char) (v & 0xff);
    p[1] = (unsigned char) ((v >> 8) & 0xff);
    p[2] = (unsigned char) ((v >> 16) & 0xff);
    p[3] = (unsigned char) ((v >> 24) & 0xff);
}

constexpr int bytesPerSample = 3;
constexpr int headerBytes = 44;
} // namespace

WavRecorder::~WavRecorder()
{
    shutdown();
}

bool WavRecorder::prepare (int newNumChannels, double newSampleRate)
{
    shutdown();

    numChannels = std::max (1, std::min (newNumChannels, 16));
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    ring.assign ((size_t) ringFrames * (size_t) numChannels, 0.0f);
    scratch.assign ((size_t) numChannels * 4096, 0.0f);

    writePos.store (0);
    readPos.store (0);
    written.store (0);
    dropped.store (0);
    capturing.store (false);
    fileOpen.store (false);
    closeRequested.store (false);
    quit.store (false);

    {
        std::lock_guard<std::mutex> lock (stateMutex);
        pendingOpenPath.clear();
        currentPath.clear();
        errorText.clear();
    }

    file = nullptr;
    writer = std::thread ([this] { writerLoop(); });
    return true;
}

void WavRecorder::shutdown()
{
    quit.store (true, std::memory_order_release);

    if (writer.joinable())
        writer.join();

    if (file != nullptr)
        finaliseFile();

    capturing.store (false);
    fileOpen.store (false);
    quit.store (false);
}

void WavRecorder::beginTake() noexcept
{
    if (ring.empty())
        return;

    // Discard whatever the previous take left behind. 'written' is reset when the new file
    // opens, so a still-open previous file keeps a correct header; the writer finalises
    // that file as soon as the new path is queued.
    const auto wp = writePos.load (std::memory_order_relaxed);
    readPos.store (wp, std::memory_order_release);
    dropped.store (0, std::memory_order_relaxed);
    peak.store (0.0f, std::memory_order_relaxed);
    capturing.store (true, std::memory_order_release);
}

void WavRecorder::endTake() noexcept
{
    capturing.store (false, std::memory_order_release);
}

int WavRecorder::pushSome (const float* const* channels, int chans, int offset, int count) noexcept
{
    const auto wp = writePos.load (std::memory_order_relaxed);
    const auto rp = readPos.load (std::memory_order_acquire);
    const auto used = wp - rp;
    const auto space = used >= (std::uint64_t) ringFrames ? 0u : (std::uint64_t) ringFrames - used;
    const int frames = (int) std::min<std::uint64_t> ((std::uint64_t) count, space);

    float blockPeak = 0.0f;

    for (int i = 0; i < frames; ++i)
    {
        const auto index = (wp + (std::uint64_t) i) % (std::uint64_t) ringFrames;
        auto* dest = ring.data() + index * (std::uint64_t) numChannels;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float v = (ch < chans && channels[ch] != nullptr) ? channels[ch][offset + i] : 0.0f;
            dest[ch] = v;
            blockPeak = std::max (blockPeak, std::abs (v));
        }
    }

    if (frames > 0)
    {
        writePos.store (wp + (std::uint64_t) frames, std::memory_order_release);

        // Alleen deze (audio-)thread schrijft 'peak' tijdens een take.
        if (blockPeak > peak.load (std::memory_order_relaxed))
            peak.store (blockPeak, std::memory_order_relaxed);
    }

    return frames;
}

void WavRecorder::push (const float* const* channels, int numChannelsIn, int numSamples) noexcept
{
    if (! capturing.load (std::memory_order_relaxed) || numSamples <= 0 || ring.empty())
        return;

    const int chans = std::min (numChannelsIn, numChannels);

    if (chans <= 0)
        return;

    const int frames = pushSome (channels, chans, 0, numSamples);

    if (frames < numSamples)
        dropped.fetch_add ((std::uint64_t) (numSamples - frames), std::memory_order_relaxed);
}

void WavRecorder::pushBlocking (const float* const* channels, int numChannelsIn, int numSamples,
                                int maxWaitMs) noexcept
{
    // Zonder open bestand loopt de buffer nooit leeg: wachten heeft dan geen zin.
    if (! fileOpen.load (std::memory_order_acquire))
    {
        push (channels, numChannelsIn, numSamples);
        return;
    }

    if (! capturing.load (std::memory_order_relaxed) || numSamples <= 0 || ring.empty())
        return;

    const int chans = std::min (numChannelsIn, numChannels);

    if (chans <= 0)
        return;

    int done = 0;
    auto lastProgress = std::chrono::steady_clock::now();

    while (done < numSamples)
    {
        const int frames = pushSome (channels, chans, done, numSamples - done);
        done += frames;

        if (done >= numSamples)
            return;

        const auto now = std::chrono::steady_clock::now();

        if (frames > 0)
            lastProgress = now;

        const bool stuck = now - lastProgress > std::chrono::milliseconds (maxWaitMs);

        if (stuck || quit.load (std::memory_order_acquire) || ! capturing.load (std::memory_order_relaxed))
        {
            dropped.fetch_add ((std::uint64_t) (numSamples - done), std::memory_order_relaxed);
            return;
        }

        std::this_thread::sleep_for (std::chrono::microseconds (500));
    }
}

bool WavRecorder::openTakeFile (const std::string& path, std::string& error)
{
    {
        std::lock_guard<std::mutex> lock (stateMutex);
        pendingOpenPath = path;
        errorText.clear();
    }

    // The writer thread opens the file within a couple of milliseconds; wait briefly so
    // the caller can report a real error (bad folder, no permission, ...).
    for (int i = 0; i < 100; ++i)
    {
        if (fileOpen.load (std::memory_order_acquire))
            return true;

        {
            std::lock_guard<std::mutex> lock (stateMutex);

            if (! errorText.empty())
            {
                error = errorText;
                pendingOpenPath.clear();
                return false;
            }
        }

        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }

    error = "kon het bestand niet openen: " + path;
    return false;
}

void WavRecorder::closeTakeFile()
{
    if (fileOpen.load (std::memory_order_acquire))
        closeRequested.store (true, std::memory_order_release);
}

std::string WavRecorder::lastError() const
{
    std::lock_guard<std::mutex> lock (stateMutex);
    return errorText;
}

std::string WavRecorder::currentFilePath() const
{
    std::lock_guard<std::mutex> lock (stateMutex);
    return fileOpen.load (std::memory_order_acquire) ? currentPath : std::string();
}

void WavRecorder::openFileNow (const std::string& path)
{
    std::error_code ec;
    const auto parent = std::filesystem::path (path).parent_path();

    if (! parent.empty())
        std::filesystem::create_directories (parent, ec);

    file = std::fopen (path.c_str(), "wb");

    if (file == nullptr)
    {
        std::lock_guard<std::mutex> lock (stateMutex);
        errorText = "kon bestand niet aanmaken: " + path;
        return;
    }

    writeHeader (0);
    written.store (0, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock (stateMutex);
        currentPath = path;
        errorText.clear();
    }

    fileOpen.store (true, std::memory_order_release);
}

void WavRecorder::writeHeader (std::uint64_t frames)
{
    const auto channels = (std::uint16_t) numChannels;
    const auto rate = (std::uint32_t) std::lround (sampleRate);
    const auto dataBytes = (std::uint32_t) (frames * (std::uint64_t) channels * (std::uint64_t) bytesPerSample);

    unsigned char header[headerBytes] = {};

    std::memcpy (header + 0, "RIFF", 4);
    put32 (header + 4, dataBytes + 36);
    std::memcpy (header + 8, "WAVE", 4);
    std::memcpy (header + 12, "fmt ", 4);
    put32 (header + 16, 16);
    put16 (header + 20, 1);   // PCM
    put16 (header + 22, channels);
    put32 (header + 24, rate);
    put32 (header + 28, rate * (std::uint32_t) channels * (std::uint32_t) bytesPerSample);
    put16 (header + 32, (std::uint16_t) (channels * bytesPerSample));
    put16 (header + 34, 24);
    std::memcpy (header + 36, "data", 4);
    put32 (header + 40, dataBytes);

    std::fseek (file, 0, SEEK_SET);
    std::fwrite (header, 1, (size_t) headerBytes, file);
    std::fseek (file, 0, SEEK_END);
}

void WavRecorder::drain (bool untilEmpty)
{
    unsigned char bytes[4096 * 3 * 16];

    for (;;)
    {
        const auto wp = writePos.load (std::memory_order_acquire);
        const auto rp = readPos.load (std::memory_order_relaxed);
        const auto available = wp - rp;

        if (available == 0)
            return;

        auto frames = (int) std::min<std::uint64_t> (available, 4096);

        if (! untilEmpty && frames <= 0)
            return;

        if (scratch.size() < (size_t) frames * (size_t) numChannels)
            scratch.resize ((size_t) frames * (size_t) numChannels);

        for (int i = 0; i < frames; ++i)
        {
            const auto index = (rp + (std::uint64_t) i) % (std::uint64_t) ringFrames;
            const auto* src = ring.data() + index * (std::uint64_t) numChannels;
            std::memcpy (scratch.data() + (size_t) i * (size_t) numChannels,
                         src,
                         sizeof (float) * (size_t) numChannels);
        }

        const int totalSamples = frames * numChannels;

        if (totalSamples * bytesPerSample > (int) sizeof (bytes))
            return;   // impossible with the clamp above, keeps the buffer math safe

        for (int i = 0; i < totalSamples; ++i)
        {
            const float clamped = std::max (-1.0f, std::min (1.0f, scratch[(size_t) i]));
            const auto value = (std::int32_t) std::lround ((double) clamped * 8388607.0);
            auto* out = bytes + (size_t) i * 3;
            out[0] = (unsigned char) (value & 0xff);
            out[1] = (unsigned char) ((value >> 8) & 0xff);
            out[2] = (unsigned char) ((value >> 16) & 0xff);
        }

        std::fwrite (bytes, (size_t) bytesPerSample, (size_t) totalSamples, file);
        readPos.store (rp + (std::uint64_t) frames, std::memory_order_release);
        written.fetch_add ((std::uint64_t) frames, std::memory_order_relaxed);

        if (! untilEmpty && available <= (std::uint64_t) frames)
            return;
    }
}

void WavRecorder::finaliseFile()
{
    if (file == nullptr)
        return;

    const auto frames = written.load (std::memory_order_relaxed);
    writeHeader (frames);
    std::fflush (file);
    std::fclose (file);
    file = nullptr;
    fileOpen.store (false, std::memory_order_release);
}

void WavRecorder::writerLoop()
{
    while (! quit.load (std::memory_order_acquire))
    {
        bool hasPending = false;

        {
            std::lock_guard<std::mutex> lock (stateMutex);
            hasPending = ! pendingOpenPath.empty();
        }

        // Hetzelfde pad twee keer aangevraagd (bv. timer én audio-thread bij een export):
        // het bestand staat al open, dus niet opnieuw openen — dat zou het leegmaken.
        if (hasPending && file != nullptr)
        {
            std::lock_guard<std::mutex> lock (stateMutex);

            if (pendingOpenPath == currentPath)
            {
                pendingOpenPath.clear();
                hasPending = false;
            }
        }

        // A new take can start before the previous file was closed. Finish the old take
        // here so the queued path is never dropped (and never lands in the old file).
        if (hasPending && file != nullptr)
        {
            finaliseFile();
            closeRequested.store (false, std::memory_order_release);
        }

        std::string toOpen;

        {
            std::lock_guard<std::mutex> lock (stateMutex);

            if (file == nullptr && ! pendingOpenPath.empty())
                toOpen.swap (pendingOpenPath);
        }

        if (! toOpen.empty())
            openFileNow (toOpen);

        if (file != nullptr)
        {
            const bool closing = closeRequested.load (std::memory_order_acquire);
            drain (closing);

            if (closing && writePos.load (std::memory_order_acquire) == readPos.load (std::memory_order_relaxed))
            {
                finaliseFile();
                closeRequested.store (false, std::memory_order_release);
            }
        }

        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }

    if (file != nullptr)
    {
        drain (true);
        finaliseFile();
    }
}
} // namespace solorender
