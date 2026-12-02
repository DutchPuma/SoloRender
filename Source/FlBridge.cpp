#include "FlBridge.h"

#include "Core/SoloSheet.h"

namespace
{
/** Kies de virtuele poort waar het FL-script aan hangt: liefst "IAC ... Bus 1",
    anders de eerste IAC-poort, en op Windows een loopMIDI-poort. */
template <typename DeviceList>
int pickPort (const DeviceList& devices)
{
    for (int i = 0; i < devices.size(); ++i)
        if (devices[i].name.containsIgnoreCase ("IAC") && devices[i].name.containsIgnoreCase ("Bus 1"))
            return i;

    for (int i = 0; i < devices.size(); ++i)
        if (devices[i].name.containsIgnoreCase ("IAC") || devices[i].name.containsIgnoreCase ("loopMIDI")
            || devices[i].name.containsIgnoreCase ("SoloRender"))
            return i;

    return -1;
}
} // namespace

FlBridge::FlBridge() = default;

FlBridge::~FlBridge()
{
    cancelPendingUpdate();
    close();
}

void FlBridge::open()
{
    if (isOpen())
        return;

    // Niet elke tik de hele MIDI-lijst opvragen.
    const auto now = juce::Time::getMillisecondCounter();

    if (lastOpenAttempt != 0 && now - lastOpenAttempt < 3000)
        return;

    lastOpenAttempt = now;

   #if JUCE_MAC || JUCE_LINUX
    // Liefst een eigen virtuele poort "SoloRender": geen IAC-bus nodig, en het FL-script
    // (supportedDevices=SoloRender) koppelt zich daar automatisch aan.
    if (! virtualFailed)
    {
        auto newOut = juce::MidiOutput::createNewDevice ("SoloRender");
        auto newIn = juce::MidiInput::createNewDevice ("SoloRender", this);

        if (newOut != nullptr && newIn != nullptr)
        {
            newIn->start();
            output = std::move (newOut);
            input = std::move (newIn);
            portName = "SoloRender (eigen poort)";
            return;
        }

        virtualFailed = true;
    }
   #endif

    const auto ins = juce::MidiInput::getAvailableDevices();
    const auto outs = juce::MidiOutput::getAvailableDevices();
    const int inIndex = pickPort (ins);
    const int outIndex = pickPort (outs);

    if (inIndex < 0 || outIndex < 0)
        return;

    auto newOut = juce::MidiOutput::openDevice (outs[outIndex].identifier);
    auto newIn = juce::MidiInput::openDevice (ins[inIndex].identifier, this);

    if (newOut == nullptr || newIn == nullptr)
        return;

    newIn->start();
    output = std::move (newOut);
    input = std::move (newIn);
    portName = outs[outIndex].name;
}

void FlBridge::close()
{
    if (input != nullptr)
        input->stop();

    input.reset();
    output.reset();
}

void FlBridge::send (const std::vector<std::string>& fields)
{
    if (output == nullptr)
        return;

    const auto bytes = solorender::bridge::encode (solorender::bridge::toScript, fields);

    // createSysExMessage wil de data zonder F0/F7.
    ++sent;

    if (bytes.size() >= 2)
        output->sendMessageNow (juce::MidiMessage::createSysExMessage (bytes.data() + 1, (int) bytes.size() - 2));
}

bool FlBridge::scriptAlive (juce::uint32 withinMs) const noexcept
{
    const auto heard = lastHeard.load();
    return heard != 0 && juce::Time::getMillisecondCounter() - heard < withinMs;
}

juce::String FlBridge::getDiagnostics() const
{
    return "midi in " + juce::String (rawIn.load()) + " / sysex " + juce::String (sysexIn.load())
           + " / van script " + juce::String (fromScript.load()) + " / verstuurd " + juce::String (sent.load());
}

void FlBridge::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    ++rawIn;

    if (! message.isSysEx())
        return;

    ++sysexIn;

    unsigned char direction = 0;
    std::vector<std::string> fields;

    if (! solorender::bridge::decode (message.getSysExData(), (size_t) message.getSysExDataSize(), direction, fields))
        return;

    // Onze eigen berichten komen via de bus ook weer binnen: alleen die van het script.
    if (direction != solorender::bridge::toPlugin)
        return;

    ++fromScript;
    lastHeard.store (juce::Time::getMillisecondCounter());

    {
        const juce::ScopedLock lock (queueLock);
        queue.push_back (std::move (fields));

        if (queue.size() > 4000)
            queue.pop_front();
    }

    triggerAsyncUpdate();
}

void FlBridge::handleAsyncUpdate()
{
    std::deque<std::vector<std::string>> pending;

    {
        const juce::ScopedLock lock (queueLock);
        pending.swap (queue);
    }

    if (onMessage == nullptr)
        return;

    for (const auto& fields : pending)
        onMessage (fields);
}
