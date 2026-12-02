#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

#include <deque>
#include <functional>
#include <string>
#include <vector>

/**
    Verbinding met het FL-script (device_SoloRender.py) via SysEx over een MIDI-bus.

    De plugin opent zelf dezelfde virtuele MIDI-poort (bijv. "IAC Driver Bus 1") waaraan
    het script in FL hangt: wat de plugin verstuurt komt bij het script binnen (OnSysEx),
    en wat het script met device.midiOutSysex verstuurt komt hier binnen. Berichten komen
    op de message thread binnen via onMessage.
*/
class FlBridge : private juce::MidiInputCallback,
                 private juce::AsyncUpdater
{
public:
    FlBridge();
    ~FlBridge() override;

    /** Opent de poort als die er is. Veilig om vaak aan te roepen (doet niets als al open). */
    void open();
    void close();
    bool isOpen() const noexcept { return output != nullptr && input != nullptr; }
    juce::String getPortName() const { return portName; }

    void send (const std::vector<std::string>& fields);

    /** Laatste bericht van het script, in ms (Time::getMillisecondCounter). 0 = nooit. */
    juce::uint32 lastHeardMs() const noexcept { return lastHeard; }
    bool scriptAlive (juce::uint32 withinMs = 4000) const noexcept;

    std::function<void (const std::vector<std::string>&)> onMessage;

    /** Diagnose: alle binnenkomende MIDI, alle SysEx, en SoloRender-berichten van het script. */
    juce::String getDiagnostics() const;

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleAsyncUpdate() override;

    std::unique_ptr<juce::MidiInput> input;
    std::unique_ptr<juce::MidiOutput> output;
    juce::String portName;
    juce::uint32 lastOpenAttempt = 0;
    bool virtualFailed = false;

    juce::CriticalSection queueLock;
    std::deque<std::vector<std::string>> queue;
    std::atomic<juce::uint32> lastHeard { 0 };
    std::atomic<int> rawIn { 0 }, sysexIn { 0 }, fromScript { 0 }, sent { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlBridge)
};
