#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace solorender
{
/**
    Records the audio that passes through it into a 24-bit PCM WAV file.

    The audio thread only writes floats into a pre-allocated ring buffer; a background
    thread owns all file I/O. The take/file split keeps the first milliseconds even
    though the file is created slightly later than the take starts.

    Typical use:
        recorder.prepare (2, sampleRate);
        recorder.beginTake();        // audio thread, transport start
        recorder.push (...);         // audio thread, every block
        recorder.endTake();          // audio thread, transport stop
        recorder.openTakeFile (...); // message thread, shortly after beginTake
        recorder.closeTakeFile();    // message thread, after endTake
*/
class WavRecorder
{
public:
    WavRecorder() = default;
    ~WavRecorder();

    bool prepare (int numChannels, double sampleRate);
    void shutdown();

    void beginTake() noexcept;
    void endTake() noexcept;
    void push (const float* const* channels, int numChannels, int numSamples) noexcept;

    /** Voor een offline render (FL's export, sneller dan realtime): wacht op ruimte in de
        buffer in plaats van audio weg te gooien. Alleen aanroepen als de host niet-realtime
        rendert — dan mag de audio-thread even wachten. Zonder open bestand (of na
        maxWaitMs zonder voortgang) valt hij terug op gewoon push(). */
    void pushBlocking (const float* const* channels, int numChannels, int numSamples,
                       int maxWaitMs = 2000) noexcept;

    bool openTakeFile (const std::string& path, std::string& error);
    void closeTakeFile();

    bool isCapturing() const noexcept { return capturing.load (std::memory_order_relaxed); }
    bool hasFile() const noexcept { return fileOpen.load (std::memory_order_relaxed); }
    std::uint64_t framesWritten() const noexcept { return written.load (std::memory_order_relaxed); }
    std::uint64_t framesDropped() const noexcept { return dropped.load (std::memory_order_relaxed); }
    /** Hoogste absolute samplewaarde sinds beginTake() (0 = volledig stil). */
    float takePeak() const noexcept { return peak.load (std::memory_order_relaxed); }
    double secondsRecorded() const noexcept
    {
        return sampleRate > 0.0 ? (double) framesWritten() / sampleRate : 0.0;
    }

    std::string lastError() const;
    std::string currentFilePath() const;

    static constexpr unsigned int ringFrames = 1u << 16;

private:
    void writerLoop();
    int pushSome (const float* const* channels, int chans, int offset, int count) noexcept;
    void openFileNow (const std::string& path);
    void drain (bool untilEmpty);
    void finaliseFile();
    void writeHeader (std::uint64_t frames);

    int numChannels = 2;
    double sampleRate = 48000.0;

    std::vector<float> ring;
    std::atomic<std::uint64_t> writePos { 0 };
    std::atomic<std::uint64_t> readPos { 0 };
    std::atomic<bool> capturing { false };
    std::atomic<bool> fileOpen { false };
    std::atomic<bool> quit { false };
    std::atomic<bool> closeRequested { false };
    std::atomic<std::uint64_t> written { 0 };
    std::atomic<std::uint64_t> dropped { 0 };
    std::atomic<float> peak { 0.0f };

    std::thread writer;

    mutable std::mutex stateMutex;
    std::string pendingOpenPath;
    std::string currentPath;
    std::string errorText;

    std::FILE* file = nullptr;
    std::vector<float> scratch;
};
} // namespace solorender
