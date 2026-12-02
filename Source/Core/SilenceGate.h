#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace solorender
{
/**
    Applies a 1.0 / 0.0 gain with a short linear ramp so gating never clicks.

    setAudible() is safe to call from the message thread; processBlock() runs on the
    audio thread and only reads an atomic.
*/
class SilenceGate
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        rampSamples = std::max (1, (int) std::lround (sampleRate * 0.008));
    }

    void setAudible (bool shouldBeAudible) noexcept
    {
        target.store (shouldBeAudible ? 1.0f : 0.0f, std::memory_order_relaxed);
    }

    void snapTo (bool audible) noexcept
    {
        const auto v = audible ? 1.0f : 0.0f;
        current = v;
        target.store (v, std::memory_order_relaxed);
    }

    float getGain() const noexcept { return current; }

    /** In-place gain. Returns the gain at the end of the block. */
    float processBlock (float* const* channels, int numChannels, int numSamples) noexcept
    {
        const float goal = target.load (std::memory_order_relaxed);

        if (current == goal)
        {
            if (current == 0.0f)
                for (int ch = 0; ch < numChannels; ++ch)
                    if (channels[ch] != nullptr)
                        std::fill (channels[ch], channels[ch] + numSamples, 0.0f);

            return current;
        }

        const float stepSize = 1.0f / (float) rampSamples;

        for (int i = 0; i < numSamples; ++i)
        {
            if (current < goal)
                current = std::min (goal, current + stepSize);
            else if (current > goal)
                current = std::max (goal, current - stepSize);

            for (int ch = 0; ch < numChannels; ++ch)
                if (channels[ch] != nullptr)
                    channels[ch][i] *= current;
        }

        return current;
    }

    void resetToSilence() noexcept { snapTo (false); }

private:
    double sampleRate = 48000.0;
    int rampSamples = 384;
    float current = 0.0f;
    std::atomic<float> target { 0.0f };
};
} // namespace solorender
