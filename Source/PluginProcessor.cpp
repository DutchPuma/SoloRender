#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <BinaryData.h>

#include "FlAutomation.h"

#include <optional>

namespace
{
constexpr const char* trackId = "track";
constexpr const char* modeId = "mode";
constexpr const char* recordId = "record";
constexpr const char* soloInsertId = "soloinsert";
constexpr int maxTrack = 500;

// JUCE 7 geeft de spoornaam als juce::String, JUCE 8 als std::optional<juce::String>.
[[maybe_unused]] juce::String nameFrom (const juce::String& s) { return s; }
[[maybe_unused]] juce::String nameFrom (const std::optional<juce::String>& s) { return s.has_value() ? *s : juce::String(); }

// Meerdere instances in hetzelfde proces schrijven samen het namenbestand.
juce::CriticalSection& namesFileLock()
{
    static juce::CriticalSection lock;
    return lock;
}
} // namespace

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SoloRenderAudioProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterInt> (trackId, "Track", 0, maxTrack, 1));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        modeId, "Mode",
        juce::StringArray { "Solo gate", "Mute gate", "Off", "Capture (master)" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (recordId, "Record", false));
    // Gelezen door het FL-script: welke insert nu solo moet (0 = niets, de hele mix).
    layout.add (std::make_unique<juce::AudioParameterInt> (soloInsertId, "Solo insert", 0, maxTrack, 0));

    return layout;
}

SoloRenderAudioProcessor::SoloRenderAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SOLORENDER", createLayout())
{
    trackParam = apvts.getRawParameterValue (trackId);
    modeParam = apvts.getRawParameterValue (modeId);
    recordParam = apvts.getRawParameterValue (recordId);
    soloInsertParam = apvts.getRawParameterValue (soloInsertId);

    sheetFile = getSheetFile();

    {
        const auto stored = readSetting ("stemsFolder");

        if (stored.isNotEmpty() && juce::File::isAbsolutePath (stored))
            customStemsFolder = juce::File (stored);

        wavFormatChoice = juce::jlimit (0, wavFormatNames().size() - 1, readSetting ("wavFormat").getIntValue());
        const auto tail = readSetting ("tail");
        tailSecondsSetting = tail.isEmpty() ? 2 : juce::jlimit (0, 30, tail.getIntValue());
    }
    bridge.onMessage = [this] (const std::vector<std::string>& fields) { handleBridgeMessage (fields); };
    ensureDefaultSheet();
    reloadSheet (true);
    refreshGating();
    publishStatus();
    autoUpdateFlScript();

    startTimerHz (20);
}

SoloRenderAudioProcessor::~SoloRenderAudioProcessor()
{
    stopTimer();

    if (renderRunning || listenTrack > 0)
        bridge.send ({ "SET", "0", "0", "3", "0", "BYE" });

    bridge.close();
    recorder.shutdown();
    turboRestoreBackups();

    if (zipThread.joinable())
        zipThread.join();

    if (sumThread.joinable())
        sumThread.join();

    if (postThread.joinable())
        postThread.join();
}

//==============================================================================
juce::File SoloRenderAudioProcessor::getAppFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("SoloRender");
}

juce::File SoloRenderAudioProcessor::getSheetFile() const
{
    return sheetFile == juce::File() ? getAppFolder().getChildFile ("sheet.txt") : sheetFile;
}

juce::File SoloRenderAudioProcessor::getStemsFolder() const
{
    if (customStemsFolder != juce::File())
        return customStemsFolder;

    return getAppFolder().getChildFile ("stems");
}

void SoloRenderAudioProcessor::setStemsFolder (const juce::File& folder)
{
    customStemsFolder = folder;
    writeSetting ("stemsFolder", folder == juce::File() ? juce::String() : folder.getFullPathName());

    const juce::ScopedLock lock (zipLock);
    zipPath.clear();
    zipError.clear();
}

juce::File SoloRenderAudioProcessor::getTrackNamesFile() const
{
    return getAppFolder().getChildFile ("track-names.txt");
}

void SoloRenderAudioProcessor::ensureDefaultSheet()
{
    if (getSheetFile().existsAsFile())
        return;

    getSheetFile().getParentDirectory().createDirectory();
    getSheetFile().replaceWithText (solorender::defaultSheetText());
}

void SoloRenderAudioProcessor::reloadSheet (bool forceReload)
{
    const auto file = getSheetFile();

    if (! file.existsAsFile())
        ensureDefaultSheet();

    const auto stamp = file.getLastModificationTime().toMilliseconds();
    const auto size = file.getSize();

    if (! forceReload && stamp == lastSheetStamp && size == lastSheetSize)
        return;

    lastSheetStamp = stamp;
    lastSheetSize = size;

    auto parsed = solorender::parseSheet (file.loadFileAsString().toStdString(), maxTrack);

    if (! parsed.isValid())
        parsed.error = "SHEET FOUT: " + parsed.error;

    sheet = std::move (parsed);
}

void SoloRenderAudioProcessor::refreshGating()
{
    const int track = (int) std::lround (trackParam->load (std::memory_order_relaxed));
    const int mode = (int) std::lround (modeParam->load (std::memory_order_relaxed));
    const bool armed = recordParam->load (std::memory_order_relaxed) > 0.5f;

    const auto* pass = sheet.activePass();
    const bool inPass = sheet.isValid() && track > 0 && pass != nullptr && pass->contains (track);

    bool audible = true;

    if (mode == captureMode)
    {
        // Op de master: nooit dempen, alleen opnemen wat er (na alle bussen en sends) aankomt.
        gate.setAudible (true);
        audibleNow.store (true, std::memory_order_relaxed);
        trackNow.store (track, std::memory_order_relaxed);
        modeNow.store (mode, std::memory_order_relaxed);
        // Alleen opnemen tijdens een render die met Start begon: gewoon afspelen (ook met een
        // oude 'gewapende' sessie uit het project) mag nooit stems overschrijven.
        recordNow.store (armed && sheet.isValid() && renderRunning, std::memory_order_relaxed);
        return;
    }

    if (sheet.isValid() && track > 0)
    {
        if (mode == 0)       // Solo gate: only tracks in the active pass survive
            audible = inPass;
        else if (mode == 1)  // Mute gate: tracks in the active pass are silenced
            audible = ! inPass;
    }

    gate.setAudible (audible);
    audibleNow.store (audible, std::memory_order_relaxed);
    trackNow.store (track, std::memory_order_relaxed);
    modeNow.store (mode, std::memory_order_relaxed);
    recordNow.store (armed && track > 0 && audible, std::memory_order_relaxed);
}

juce::String SoloRenderAudioProcessor::getSheetText() const
{
    return getSheetFile().loadFileAsString();
}

bool SoloRenderAudioProcessor::applySheetText (const juce::String& text, juce::String& errorOut)
{
    allDone = false;

    const auto file = getSheetFile();

    if (! file.replaceWithText (text))
    {
        errorOut = "Kon de sheet niet schrijven: " + file.getFullPathName();
        return false;
    }

    reloadSheet (true);
    refreshGating();
    publishStatus();

    if (! sheet.isValid())
    {
        errorOut = juce::String (sheet.error);
        return false;
    }

    return true;
}

//==============================================================================
void SoloRenderAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    finishTake();   // host herstart audio midden in een take (bv. na een export)
    preparedSampleRate = sampleRate;

    juce::ignoreUnused (samplesPerBlock);

    gate.prepare (sampleRate);
    gate.snapTo (audibleNow.load (std::memory_order_relaxed));
    recorder.prepare (juce::jmax (1, getTotalNumInputChannels()), sampleRate);
}

void SoloRenderAudioProcessor::releaseResources()
{
    // FL Studio beeindigt een export zo (geen blok meer met 'niet spelen'): telt als einde take.
    finishTake();
    recorder.endTake();
}

bool SoloRenderAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out;
}

void SoloRenderAudioProcessor::finishTake()
{
    if (! recorder.isCapturing())
        return;

    const double wallSeconds = juce::jmax (0.001, (juce::Time::getMillisecondCounterHiRes() - takeWallStartMs) / 1000.0);
    const double audioSeconds = (double) takeSamples / juce::jmax (1.0, preparedSampleRate);
    lastTakeSpeed.store (takeWasOffline ? 1000.0f : (float) (audioSeconds / wallSeconds), std::memory_order_relaxed);
    lastTakeAudioSeconds.store ((float) audioSeconds, std::memory_order_relaxed);
    lastTakePeak.store (recorder.takePeak(), std::memory_order_relaxed);

    recorder.endTake();

    if (isCaptureMode())
        takeEnded.store (true, std::memory_order_relaxed);
}

void SoloRenderAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                             juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    bool playing = false;
    juce::int64 songSample = 0;

    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
        {
            playing = position->getIsPlaying();

            if (const auto t = position->getTimeInSamples())
                songSample = *t;
        }

    // FL's export (File > Export) rendert offline, sneller dan realtime. Dan mag deze thread
    // even wachten: we openen het bestand direct en gooien geen audio weg.
    const bool offline = isNonRealtime();

    // Diagnose voor in het venster: wat meldt de host tijdens een export?
    if (offline)  offlineBlocks.fetch_add (1, std::memory_order_relaxed);
    if (playing)  playingBlocks.fetch_add (1, std::memory_order_relaxed);

    // FL Studio meldt een export (VST3) niet als offline render: alleen als 'spelen'. Daarom
    // nemen we op tijdens spelen of offline renderen, en beoordelen we na afloop aan de
    // snelheid of het een export was (sneller dan realtime). Zie handleCaptureFinished.
    const bool armedNow = recordNow.load (std::memory_order_relaxed);
    const bool wantCapture = armedNow && (playing || offline);

    // Een opname pas beeindigen als er ~0,3 s (audio) niet gespeeld is: een host kan tijdens
    // een export af en toe een blok zonder 'spelen' sturen. Dat mag de take niet opknippen.
    if (wantCapture)
        idleSamples = 0;
    else if (recorder.isCapturing())
        idleSamples += (juce::int64) numSamples;

    // Bij renderen in de VST: na het stoppen nog 'tail' seconden doorschrijven, zodat galm en
    // delay uitklinken (FL laat de effecten na stop gewoon doorlopen).
    const auto idleLimit = (juce::int64) (0.3 * preparedSampleRate)
                           + (juce::int64) tailSamplesNow.load (std::memory_order_relaxed);
    const bool shouldCapture = wantCapture
                               || (armedNow && recorder.isCapturing() && idleSamples < idleLimit);

    if (shouldCapture && ! recorder.isCapturing())
    {
        takesStarted.fetch_add (1, std::memory_order_relaxed);
        takeStartSample.store (songSample, std::memory_order_relaxed);   // voor "optellen tot mix"
        recorder.beginTake();
        takeWallStartMs = juce::Time::getMillisecondCounterHiRes();
        takeSamples = 0;
        takeWasOffline = offline;

        // Op de Master kan dit een export zijn (FL meldt die als 'spelen', niet als offline):
        // open het bestand meteen, zodat een snelle render geen audio kwijtraakt.
        if (offline || isCaptureMode())
            openPlannedStemNow();
    }

    if (recorder.isCapturing())
    {
        takeSamples += (juce::int64) numSamples;
        takeWasOffline = takeWasOffline || offline;
    }

    if (! shouldCapture && recorder.isCapturing())
    {
        finishTake();

        if (offline)
            recorder.closeTakeFile();
    }

    // Record before gating so a stem always contains the full track signal.
    // Ook de blokken in de 'niet spelen'-marge: zo blijft de stem sample-precies gelijk
    // lopen met wat de host rendert (hooguit ~0,3 s extra staart aan het eind).
    if (recorder.isCapturing())
    {
        // Blokkerend alleen bij (mogelijk) sneller-dan-realtime renderen; bij gewoon afspelen
        // loopt de schrijf-thread bij en wacht dit nooit.
        if (offline || isCaptureMode())
            recorder.pushBlocking (buffer.getArrayOfReadPointers(), numChannels, numSamples);
        else
            recorder.push (buffer.getArrayOfReadPointers(), numChannels, numSamples);
    }

    gate.processBlock (buffer.getArrayOfWritePointers(), numChannels, numSamples);
}

//==============================================================================
juce::File SoloRenderAudioProcessor::currentStemFile()
{
    const auto takeName = juce::String (sheet.takeName.empty() ? "take" : sheet.takeName);
    const auto folder = getStemsFolder().getChildFile (takeName);

    if (isCaptureMode())
    {
        const auto* pass = sheet.activePass();

        if (pass == nullptr)
            return {};

        std::string name;

        if (pass->soloTrack > 0)
        {
            const auto it = tracks.find (pass->soloTrack);
            name = (it != tracks.end() && it->second.name.isNotEmpty()) ? it->second.name.toStdString()
                                                                         : trackNameFor (pass->soloTrack).toStdString();
        }
        return folder.getChildFile (juce::String (solorender::masterStemFileName (*pass, sheet.activeIndex + 1, name)));
    }

    const int track = trackNow.load (std::memory_order_relaxed);

    if (track <= 0)
        return {};

    return folder.getChildFile (juce::String::formatted ("track-%03d.wav", track));
}

juce::String SoloRenderAudioProcessor::trackNameFor (int track)
{
    const auto file = getTrackNamesFile();
    const auto stamp = file.existsAsFile() ? file.getLastModificationTime().toMilliseconds() : 0;

    if (stamp != namesStamp)
    {
        namesStamp = stamp;
        namesCache = solorender::parseTrackNames (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string());
    }

    const auto it = namesCache.find (track);
    return it != namesCache.end() ? juce::String (it->second) : juce::String();
}

void SoloRenderAudioProcessor::updateTrackProperties (const TrackProperties& properties)
{
    const juce::SpinLock::ScopedLockType lock (hostNameLock);
    hostTrackName = nameFrom (properties.name);
}

void SoloRenderAudioProcessor::publishTrackName()
{
    if (isCaptureMode())
        return;

    const int track = trackNow.load (std::memory_order_relaxed);

    juce::String name;
    {
        const juce::SpinLock::ScopedLockType lock (hostNameLock);
        name = hostTrackName.trim();
    }

    if (track <= 0 || name.isEmpty() || (track == publishedTrack && name == publishedName))
        return;

    const juce::ScopedLock lock (namesFileLock());
    const auto file = getTrackNamesFile();
    auto names = solorender::parseTrackNames (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string());
    names[track] = name.toStdString();

    file.getParentDirectory().createDirectory();

    if (file.replaceWithText (juce::String (solorender::formatTrackNames (names))))
    {
        publishedTrack = track;
        publishedName = name;
    }
}

void SoloRenderAudioProcessor::handleCaptureFinished()
{
    // Niet recorder.secondsRecorded(): een prepareToPlay na de export zet die op 0.
    const auto seconds = (double) lastTakeAudioSeconds.load (std::memory_order_relaxed);
    // De sheet staat nog op de pass die net is opgenomen, dus dit is precies dat bestand.
    const auto shown = currentStemFile().getFileName();

    if (seconds < 1.0)
    {
        // te kort (even op play gedrukt): niet doorschuiven, maar wel laten zien
        captureNote = "Te korte opname genegeerd (" + juce::String (seconds, 2) + " s).";
        return;
    }

    // Gewoon afspelen loopt op realtime-snelheid (x1). Een export rendert sneller. Alleen
    // een export telt; een afspeel-opname gooien we weg zodat de volgorde klopt.
    const float speed = lastTakeSpeed.load (std::memory_order_relaxed);

    // Renderen in de VST: het script speelt het nummer realtime af, dat telt gewoon.
    const bool realtimeRender = renderRunning && getRenderInVst();

    // Turbo: wij hebben de export zelf gestart. Een zwaar project rendert soms trager dan
    // realtime; dat blijft gewoon een export en mag niet als 'afspelen' worden weggegooid.
    const bool turboExport = turboActive()
                             && (turboStep == TurboStep::waitSave || turboStep == TurboStep::waitRender
                                 || turboStep == TurboStep::rendering);

    if (! realtimeRender && ! turboExport && speed < minExportSpeed)
    {
        currentStemFile().deleteFile();

        // Net onderbroken in FL (stop tijdens renderen in de VST): die melding laten staan.
        if (captureNote.startsWith ("Render onderbroken"))
        {
            captureNote = "Render onderbroken (afspelen gestopt in FL). De halve stem is weggegooid.";
            return;
        }

        captureNote = "Afspelen genegeerd (x" + juce::String (speed, 1) + ", geen export). Doe File > Export > WAV voor "
                      + shown + ".";
        return;
    }

    // Goedgekeurde opname: onthoud waar in het nummer hij begon, en welk bestand het is.
    recordStartPosition (shown, takeStartSample.load (std::memory_order_relaxed));

    // Helemaal stil (onder -100 dB)? Bijna altijd een routing-kwestie: melden aan het eind.
    if (renderRunning && lastTakePeak.load (std::memory_order_relaxed) < 1.0e-5f)
    {
        const auto stem = shown.upToLastOccurrenceOf (".", false, false);

        if (! silentStems.contains (stem))
            silentStems.add (stem);
    }

    if (renderRunning)
        if (const auto* done = sheet.activePass())
        {
            renderedFiles.erase (std::remove_if (renderedFiles.begin(), renderedFiles.end(),
                                                 [&] (const RenderedFile& f) { return f.file == shown; }),
                                 renderedFiles.end());
            renderedFiles.push_back ({ shown, done->isMix, done->fxOff });
        }

    if (! sheet.autoAdvance)
    {
        captureNote = "Opgenomen: " + shown;
        return;
    }

    const int next = solorender::nextPassIndex (sheet);

    if (next < 0)
    {
        allDone = true;
        const bool wasSession = renderRunning;

        if (renderRunning)
        {
            renderRunning = false;
            needStop = true;
            ++stopSeq;
        }

        tailSamplesNow = 0;
        const int count = (int) sheet.passes.size();
        const auto note = (count == 1 ? juce::String ("Klaar: de stem staat in de map '")
                                      : "Klaar: alle " + juce::String (count) + " stems staan in de map '")
                          + juce::String (sheet.takeName) + "'.";
        captureNote = note;

        if (! wasSession)
            return;

        doneNote = note;

        if (getSumToMix())
            startSumToMix();       // daarna (pollSumToMix) de rest van de nabewerking
        else
            startPostProcess();

        return;
    }

    const auto text = getSheetText().toStdString();
    juce::String error;

    if (! applySheetText (juce::String (solorender::withActivePass (text, next + 1)), error))
    {
        captureNote = "Kon niet doorschuiven: " + error;
        return;
    }

    const auto* pass = sheet.activePass();
    captureNote = "Opgenomen: " + shown + " (x" + juce::String (speed, 1) + ").  Volgende: " + juce::String (pass != nullptr ? pass->name : std::string ("?"))
                  + " (" + juce::String (next + 1) + " van " + juce::String ((int) sheet.passes.size())
                  + (realtimeRender ? juce::String (").") : juce::String ("). Exporteer opnieuw."));
    planStemPath();
}

void SoloRenderAudioProcessor::planStemPath()
{
    const auto file = currentStemFile();
    const auto path = file == juce::File() ? std::string() : file.getFullPathName().toStdString();

    const std::lock_guard<std::mutex> lock (plannedMutex);
    plannedStemPath = path;
}

void SoloRenderAudioProcessor::openPlannedStemNow()
{
    std::string path;

    {
        const std::lock_guard<std::mutex> lock (plannedMutex);
        path = plannedStemPath;
    }

    if (path.empty())
        return;

    // Wacht hooguit ~200 ms op de schrijf-thread; mag, want dit is een offline render.
    // Vraagt de timer hetzelfde pad ook aan, dan negeert de recorder dat dubbele verzoek.
    std::string error;
    recorder.openTakeFile (path, error);
}

void SoloRenderAudioProcessor::handleRecorderFiles()
{
    if (recorder.isCapturing() && ! recorder.hasFile())
    {
        const auto takeName = juce::String (sheet.takeName.empty() ? "take" : sheet.takeName);
        const auto file = currentStemFile();

        if (file == juce::File())
            return;

        std::string error;

        if (recorder.openTakeFile (file.getFullPathName().toStdString(), error))
        {
            takeInfo.stemPath = file.getFullPathName();
            takeInfo.takeName = takeName;
        }
        else
        {
            takeInfo.stemPath = juce::String (error);
        }
    }
    else if (! recorder.isCapturing() && recorder.hasFile())
    {
        recorder.closeTakeFile();
    }

    // Bij een export opent de audio-thread het bestand zelf; toon dat pad dan ook.
    if (recorder.hasFile())
    {
        const auto current = recorder.currentFilePath();

        if (! current.empty())
            takeInfo.stemPath = juce::String (current);
    }
}

void SoloRenderAudioProcessor::timerCallback()
{
    reloadSheet (false);
    refreshGating();
    planStemPath();
    handleRecorderFiles();
    publishTrackName();
    publishSoloInsert();

    autoSelectMasterMode();

    // Alleen de instance op de Master praat met FL (ook als hij nog niet op Capture staat).
    if (isCaptureMode() || isOnMaster() || getActiveEditor() != nullptr)
        driveBridge();

    // Pas doorschuiven als het bestand dicht is, anders verandert de naam halverwege.
    if (takeEnded.load (std::memory_order_relaxed) && ! recorder.hasFile())
    {
        takeEnded.store (false, std::memory_order_relaxed);

        if (isCaptureMode())
            handleCaptureFinished();
    }

    pollSumToMix();
    pollPostProcess();
    pollTurbo();

    if (weTransferPending && ! zipBusy.load())
    {
        weTransferPending = false;

        if (getZipFile().existsAsFile())
            openWeTransfer();
    }

    publishStatus();
}

void SoloRenderAudioProcessor::publishStatus()
{
    Status s;

    s.track = trackNow.load (std::memory_order_relaxed);
    s.numPasses = (int) sheet.passes.size ();
    s.activeIndex = sheet.activeIndex;
    s.sheetValid = sheet.isValid();
    s.errorText = sheet.error;
    s.armed = recordParam->load (std::memory_order_relaxed) > 0.5f;
    s.audible = audibleNow.load (std::memory_order_relaxed);
    s.recording = recorder.isCapturing();
    s.summing = sumBusy.load() || postBusy.load();
    s.turbo = turboActive();
    s.sumProgress = sumProgress.load();
    s.recordedSeconds = recorder.secondsRecorded();
    s.droppedFrames = recorder.framesDropped();
    s.takeName = sheet.takeName;
    s.stemPath = takeInfo.stemPath;
    s.mode = modeNow.load (std::memory_order_relaxed);
    s.note = captureNote;
    s.offlineBlocks = offlineBlocks.load (std::memory_order_relaxed);
    s.playingBlocks = playingBlocks.load (std::memory_order_relaxed);
    s.takesStarted = takesStarted.load (std::memory_order_relaxed);
    s.lastTakeSpeed = lastTakeSpeed.load (std::memory_order_relaxed);
    s.lastTakeSeconds = lastTakeAudioSeconds.load (std::memory_order_relaxed);
    s.allDone = allDone;

    for (const auto& pass : sheet.passes)
    {
        s.passNames.add (juce::String (pass.name));
        s.passTracks.push_back (pass.soloTrack);
        s.passDry.push_back (pass.fxOff);
        s.passGroups.push_back (pass.groupTracks);
    }

    if (getGroupSimilar())
        for (const auto& g : currentGroups())
            for (int t : g.tracks)
                s.groupOf[t] = juce::String (g.name);

    s.rendering = renderRunning;
    s.renderInVst = getRenderInVst();
    s.listening = listenTrack;
    s.scriptConnected = bridge.scriptAlive();

    {
        const juce::SpinLock::ScopedLockType lock (hostNameLock);
        s.trackName = hostTrackName;
    }

    if (const auto* pass = sheet.activePass())
    {
        s.passName = pass->name;
        s.tracksText = juce::String (solorender::describeTracks (solorender::tracksOf (*pass, maxTrack)));
    }
    else
    {
        s.passName = "-";
    }

    const juce::ScopedLock lock (statusLock);
    statusSnapshot = s;
}

SoloRenderAudioProcessor::Status SoloRenderAudioProcessor::getStatus() const
{
    const juce::ScopedLock lock (statusLock);
    return statusSnapshot;
}

//==============================================================================
juce::AudioProcessorEditor* SoloRenderAudioProcessor::createEditor()
{
    return new SoloRenderAudioProcessorEditor (*this);
}

void SoloRenderAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("sheetPath", getSheetFile().getFullPathName(), nullptr);

    juce::MemoryOutputStream stream (destData, true);
    state.writeToStream (stream);
}

void SoloRenderAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);

    if (! state.isValid())
        return;

    if (state.hasProperty ("sheetPath"))
    {
        const juce::File stored (state.getProperty ("sheetPath").toString());

        if (stored != juce::File())
            sheetFile = stored;
    }

    apvts.replaceState (state);
    reloadSheet (true);
    refreshGating();
    publishStatus();
}

//==============================================================================
// JUCE vraagt de plugin via deze functie aan; zonder deze functie linkt de build niet.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SoloRenderAudioProcessor();
}

//==============================================================================
void SoloRenderAudioProcessor::publishSoloInsert()
{
    int wanted = 0;
    const bool armed = recordParam->load (std::memory_order_relaxed) > 0.5f;

    if (isCaptureMode() && armed && sheet.isValid() && sheet.autoAdvance && ! allDone)
        if (const auto* pass = sheet.activePass())
            wanted = pass->soloTrack;

    const int current = (int) std::lround (soloInsertParam->load (std::memory_order_relaxed));

    if (wanted == current)
        return;

    if (auto* param = apvts.getParameter (soloInsertId))
    {
        // FL Studio werkt zijn eigen kopie van een VST3-parameter alleen bij binnen een
        // "gebaar" (begin/eind), net als wanneer je aan een knop draait. Daarna vragen we
        // de host ook nog alle waarden opnieuw te lezen; anders ziet het FL-script 0.
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) wanted));
        param->endChangeGesture();
        updateHostDisplay (juce::AudioProcessor::ChangeDetails{}.withParameterInfoChanged (true));
    }
}

bool SoloRenderAudioProcessor::startMixStems (const juce::String& inserts, bool withMix,
                                              juce::String& errorOut, const juce::String& take,
                                              const juce::String& dryInserts,
                                              const std::vector<solorender::TrackGroup>& groups)
{
    const auto range = inserts.trim().isEmpty() ? juce::String ("1-8") : inserts.trim();
    const auto text = solorender::mixStemsSheetText (range.toStdString(), withMix, take.toStdString(),
                                                     dryInserts.toStdString(), groups);
    const auto check = solorender::parseSheet (text, maxTrack);

    if (! check.isValid())
    {
        errorOut = "Inserts '" + range + "': " + juce::String (check.error);
        return false;
    }

    if (! applySheetText (juce::String (text), errorOut))
        return false;

    allDone = false;
    renderRunning = true;   // een sessie loopt: alleen dan neemt de master op

    if (auto* mode = apvts.getParameter (modeId))
    {
        mode->beginChangeGesture();
        mode->setValueNotifyingHost (mode->convertTo0to1 ((float) captureMode));
        mode->endChangeGesture();
    }

    setRecordParam (true);

    refreshGating();
    planStemPath();
    publishSoloInsert();

    const auto* pass = sheet.activePass();
    captureNote = "Klaar om te beginnen: " + juce::String (pass != nullptr ? pass->name : std::string ("?"))
                  + " (1 van " + juce::String ((int) sheet.passes.size()) + "). Doe File > Export > WAV.";
    publishStatus();
    return true;
}

//==============================================================================
// Studio: inserts, beluisteren, renderen in de VST, batches, zip en mail.
//==============================================================================
namespace
{
const juce::Identifier selectedKey ("selected");
const juce::Identifier dryKey ("dry");
const juce::Identifier inVstKey ("renderInVst");
const juce::Identifier withMixKey ("withMix");
const juce::Identifier emailKey ("email");
const juce::Identifier sumKey ("sumToMix");
const juce::Identifier groupSimilarKey ("groupSimilar");

juce::String appleScriptString (const juce::String& s)
{
    return "\"" + s.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\"";
}
} // namespace

std::set<int> SoloRenderAudioProcessor::getIntSet (const juce::Identifier& key) const
{
    std::set<int> out;
    const auto list = juce::StringArray::fromTokens (apvts.state.getProperty (key).toString(), ",", "");

    for (const auto& item : list)
        if (item.trim().getIntValue() > 0)
            out.insert (item.trim().getIntValue());

    return out;
}

void SoloRenderAudioProcessor::setIntSet (const juce::Identifier& key, const std::set<int>& values)
{
    juce::StringArray list;

    for (int v : values)
        list.add (juce::String (v));

    apvts.state.setProperty (key, list.joinIntoString (","), nullptr);
}

std::vector<SoloRenderAudioProcessor::TrackRow> SoloRenderAudioProcessor::getTracks() const
{
    std::vector<TrackRow> out;

    if (! tracks.empty())
    {
        for (const auto& [index, row] : tracks)
            out.push_back (row);

        return out;
    }

    // Nog geen script: toon een voorbeeldlijst zodat je toch kunt kiezen.
    for (int i = 1; i <= 16; ++i)
        out.push_back ({ i, "Insert " + juce::String (i), true, false, {}, false });

    return out;
}

SoloRenderAudioProcessor::RoutingText SoloRenderAudioProcessor::getRoutingText (int track) const
{
    RoutingText out;
    const auto it = tracks.find (track);

    if (it == tracks.end() || ! it->second.routesKnown)
        return out;

    const auto arrow = juce::String::fromUTF8 ("\xe2\x86\x92 ");   // ->
    const auto back  = juce::String::fromUTF8 ("\xe2\x86\x90 ");   // <-

    auto label = [this] (int index)
    {
        if (index == 0)
            return juce::String ("Master");

        const auto t = tracks.find (index);
        const auto name = t != tracks.end() ? t->second.name : juce::String();
        return juce::String (index) + (name.isNotEmpty() && ! name.startsWithIgnoreCase ("insert ") ? " " + name : juce::String());
    };

    // Waar gaat hij heen
    juce::StringArray to, scTo;
    for (const auto& r : it->second.routes)
        (r.sidechain ? scTo : to).add (label (r.dest));

    // Wat komt er binnen
    juce::StringArray from, scFrom;
    for (const auto& [index, row] : tracks)
        for (const auto& r : row.routes)
            if (r.dest == track && index != track)
                (r.sidechain ? scFrom : from).add (label (index));

    out.audio = to.isEmpty() ? juce::String ("niet naar de Master") : arrow + to.joinIntoString (", ");
    if (! from.isEmpty())
        out.audio << "    " << back << from.joinIntoString (", ");

    juce::StringArray sc;
    if (! scTo.isEmpty())   sc.add ("sidechain " + arrow + scTo.joinIntoString (", "));
    if (! scFrom.isEmpty()) sc.add ("sidechain " + back + scFrom.joinIntoString (", "));
    out.sidechain = sc.joinIntoString ("    ");

    return out;
}

bool SoloRenderAudioProcessor::isScriptConnected() const
{
    return bridge.scriptAlive();
}

bool SoloRenderAudioProcessor::isSelected (int track) const   { return getIntSet (selectedKey).count (track) > 0; }
bool SoloRenderAudioProcessor::isDry (int track) const        { return getIntSet (dryKey).count (track) > 0; }

void SoloRenderAudioProcessor::setSelected (int track, bool on)
{
    auto set = getIntSet (selectedKey);
    on ? (void) set.insert (track) : (void) set.erase (track);
    setIntSet (selectedKey, set);
}

void SoloRenderAudioProcessor::setDry (int track, bool on)
{
    auto set = getIntSet (dryKey);
    on ? (void) set.insert (track) : (void) set.erase (track);
    setIntSet (dryKey, set);
}

void SoloRenderAudioProcessor::selectAll (bool on)
{
    std::set<int> set;

    if (on)
        for (const auto& row : getTracks())
            if (row.used)
                set.insert (row.index);

    setIntSet (selectedKey, set);
}

void SoloRenderAudioProcessor::renameTrack (int track, const juce::String& newName)
{
    const auto name = newName.trim().replaceCharacters ("|\r\n", "   ");

    if (track <= 0 || name.isEmpty())
        return;

    bridge.send ({ "REN", std::to_string (track), name.toStdString() });

    // Meteen tonen; het script bevestigt met de echte naam.
    auto& row = tracks[track];
    row.index = track;
    row.name = name;
    row.used = true;
}

void SoloRenderAudioProcessor::listen (int track)
{
    if (renderRunning)
        return;

    if (track <= 0 || track == listenTrack)
    {
        if (listenTrack > 0)
        {
            listenTrack = 0;
            needStop = true;
            ++stopSeq;
        }

        return;
    }

    listenTrack = track;
    ++listenSeq;
}

bool SoloRenderAudioProcessor::getRenderInVst() const { return (bool) apvts.state.getProperty (inVstKey, true); }
void SoloRenderAudioProcessor::setRenderInVst (bool inVst) { apvts.state.setProperty (inVstKey, inVst, nullptr); }
bool SoloRenderAudioProcessor::getWithMix() const { return (bool) apvts.state.getProperty (withMixKey, true); }
void SoloRenderAudioProcessor::setWithMix (bool on) { apvts.state.setProperty (withMixKey, on, nullptr); }
bool SoloRenderAudioProcessor::getGroupSimilar() const { return (bool) apvts.state.getProperty (groupSimilarKey, true); }
void SoloRenderAudioProcessor::setGroupSimilar (bool on) { apvts.state.setProperty (groupSimilarKey, on, nullptr); }

std::vector<solorender::TrackGroup> SoloRenderAudioProcessor::currentGroups() const
{
    // Alleen met echte namen uit FL (dus met script), en alleen gekozen inserts met fx.
    // Een groep-pass vraagt script v4+ (de 'keep'-lijst); een ouder script zou anders de
    // hele mix als groep-stem opnemen.
    if (tracks.empty() || scriptVersion < 4)
        return {};

    const auto selected = getIntSet (selectedKey);
    const auto dry = getIntSet (dryKey);
    std::vector<std::pair<int, std::string>> named;

    for (const auto& [index, row] : tracks)
        if (selected.count (index) > 0 && dry.count (index) == 0)
            named.emplace_back (index, row.name.toStdString());

    return solorender::findTrackGroups (named);
}

bool SoloRenderAudioProcessor::getNoSidechain() const { return (bool) apvts.state.getProperty ("noSidechain", false); }
void SoloRenderAudioProcessor::setNoSidechain (bool on) { apvts.state.setProperty ("noSidechain", on, nullptr); lastToken.clear(); }

bool SoloRenderAudioProcessor::getSumToMix() const { return (bool) apvts.state.getProperty (sumKey, false); }
void SoloRenderAudioProcessor::setSumToMix (bool on) { apvts.state.setProperty (sumKey, on, nullptr); }
juce::String SoloRenderAudioProcessor::getEmail() const { return apvts.state.getProperty (emailKey).toString(); }
void SoloRenderAudioProcessor::setEmail (const juce::String& email) { apvts.state.setProperty (emailKey, email.trim(), nullptr); }

void SoloRenderAudioProcessor::setRecordParam (bool on)
{
    if (auto* rec = apvts.getParameter (recordId))
    {
        rec->beginChangeGesture();
        rec->setValueNotifyingHost (on ? 1.0f : 0.0f);
        rec->endChangeGesture();
    }
}

bool SoloRenderAudioProcessor::startRender (juce::String& errorOut)
{
    const auto selected = getIntSet (selectedKey);

    if (selected.empty())
    {
        errorOut = "Vink eerst minstens een insert aan.";
        return false;
    }

    // Optellen en inpakken lezen/schrijven in dezelfde map: een nieuwe render zou daar
    // halverwege bestanden overschrijven.
    if (sumBusy.load() || postBusy.load())
    {
        errorOut = "Wacht even: de nabewerking van de vorige render loopt nog.";
        return false;
    }

    if (zipBusy.load())
    {
        errorOut = "Wacht even: de zip wordt nog gemaakt.";
        return false;
    }

    const bool inVst = getRenderInVst();

    if (inVst && ! bridge.scriptAlive())
    {
        errorOut = "Het FL-script is niet verbonden. Kies 'Via Export' of zet het script aan (Options > MIDI settings).";
        return false;
    }

    std::vector<int> list (selected.begin(), selected.end());
    std::vector<int> dry;

    for (int t : getIntSet (dryKey))
        if (selected.count (t) > 0)
            dry.push_back (t);

    const bool sum = getSumToMix();
    mixKeep.clear();

    if (sum)
    {
        // De referentie moet alleen de gekozen inserts bevatten (met fx). Dat regelt het script.
        if (! bridge.scriptAlive())
        {
            errorOut = "Voor 'Optellen tot mix' moet het FL-script verbonden zijn.";
            return false;
        }

        if (scriptVersion < 4)
        {
            errorOut = "Het FL-script is net bijgewerkt. Sluit FL een keer helemaal af (Cmd+Q) en open het opnieuw.";
            return false;
        }

        for (int t : list)
            if (std::find (dry.begin(), dry.end(), t) == dry.end())
                mixKeep.push_back (t);

        if (mixKeep.empty())
        {
            errorOut = "'Optellen tot mix' werkt met stems met effecten. Alle gekozen inserts staan op DRY.";
            return false;
        }
    }

    listenTrack = 0;
    renderedFiles.clear();
    silentStems.clear();
    doneNote.clear();
    const auto takeName = renderTakeName();
    moveOldStemsAside (getStemsFolder().getChildFile (takeName));

    // Staart alleen bij renderen in de VST; bij Turbo regelt FL's eigen export de staart.
    tailSamplesNow = inVst ? (int) (tailSecondsSetting * juce::jmax (1.0, preparedSampleRate)) : 0;

    // Gelijke namen samen (Lead 1 + Lead 2 = "Lead"): het script zet dan alle leden tegelijk aan.
    std::vector<solorender::TrackGroup> groups;

    if (getGroupSimilar() && bridge.scriptAlive())
        groups = currentGroups();

    if (! startMixStems (juce::String (solorender::compactTrackList (list)), getWithMix() || sum, errorOut, takeName,
                         juce::String (solorender::compactTrackList (dry)), groups))
        return false;

    ++renderRun;
    renderRunning = true;
    needStop = false;

    turboStep = TurboStep::idle;
    turboPass = -1;
    turboTries = 0;
    turboFailed = false;
    turboWaitLogged = false;

    const auto* pass = sheet.activePass();
    const auto first = pass != nullptr ? juce::String (pass->name) : juce::String ("?");
    captureNote = inVst ? "Render loopt: " + first + " (1 van " + juce::String ((int) sheet.passes.size()) + ")."
                        : (turboActive() ? "Turbo start: " + first + " (1 van " + juce::String ((int) sheet.passes.size()) + ")."
                                         : "Klaar voor export: " + first + ". Doe File > Export > WAV.");

    if (turboActive())
        turboLog ("=== Turbo start, " + juce::String ((int) sheet.passes.size()) + " passes");
    publishStatus();
    return true;
}

void SoloRenderAudioProcessor::stopRender()
{
    if (! renderRunning && listenTrack == 0)
        return;

    const bool turboWasBusy = turboActive() && turboStep == TurboStep::waitSave;

    tailSamplesNow = 0;
    renderRunning = false;
    listenTrack = 0;
    needStop = true;
    ++stopSeq;
    setRecordParam (false);
    captureNote = "Gestopt. Wat al klaar was staat in de map.";

    if (turboWasBusy && flauto::savePanelOpen())
    {
        juce::String info;
        flauto::cancelSavePanel (info);
        turboLog ("gestopt door gebruiker, opslagvenster annuleren: " + info);
    }
    publishStatus();
}

void SoloRenderAudioProcessor::driveBridge()
{
    if (wrapperType == wrapperType_Undefined)   // tests / nagebootste host: niet echt naar FL sturen
        return;

    bridge.open();

    if (! bridge.isOpen())
        return;

    const auto now = juce::Time::getMillisecondCounter();

    // Ook als het script wel antwoordt maar zijn HI (met versie) is kwijtgeraakt: opnieuw groeten.
    if ((! bridge.scriptAlive() && now - lastHello > 2000)
        || (bridge.scriptAlive() && scriptVersion == 0 && now - lastHello > 5000))
    {
        lastHello = now;
        bridge.send ({ "HELLO" });
    }
    else if (now - lastPing > 1500)
    {
        lastPing = now;
        bridge.send ({ "PING" });
    }

    // Gewenste stand in FL: welke insert solo, met of zonder fx, en wat het transport doet.
    int solo = 0, dry = 0, transport = 0, render = 0;
    std::string keep;   // referentie-mix van alleen deze inserts ("2-5,7"), leeg = hele mix
    juce::String token;
    const bool armed = recordParam->load (std::memory_order_relaxed) > 0.5f;
    const auto* pass = sheet.activePass();

    if (listenTrack > 0)
    {
        solo = listenTrack;
        dry = isDry (listenTrack) ? 1 : 0;
        transport = 1;
        token = "L" + juce::String (listenSeq) + "-" + juce::String (dry);
    }
    else if (renderRunning && armed && ! allDone && pass != nullptr)
    {
        solo = pass->soloTrack;
        dry = pass->fxOff ? 1 : 0;

        if (pass->isMix && ! mixKeep.empty())
            keep = solorender::compactTrackList (mixKeep);

        if (! pass->groupTracks.empty())   // groep: geen solo, alleen deze inserts laten horen
        {
            solo = 0;
            dry = 0;
            keep = solorender::compactTrackList (pass->groupTracks);
        }

        if (getRenderInVst())
        {
            transport = 2;
            render = 1;
            token = "R" + juce::String (renderRun) + "-" + juce::String (sheet.activeIndex);
        }
        else
        {
            token = "E" + juce::String (renderRun) + "-" + juce::String (sheet.activeIndex);
        }
    }
    else if (armed && ! allDone && sheet.autoAdvance && pass != nullptr)
    {
        // Oude manier (Start zonder lijst, of na herstart): alleen solo, export door de gebruiker.
        solo = pass->soloTrack;
        dry = pass->fxOff ? 1 : 0;
        token = "A" + juce::String (sheet.activeIndex) + "-" + juce::String (solo) + "-" + juce::String (dry);
    }
    else
    {
        transport = needStop ? 3 : 0;
        token = "I" + juce::String (stopSeq);
    }

    if (token != lastToken || now - lastSetSent > 1000)
    {
        // 8e veld: sidechain uit (alleen tijdens renderen, niet bij luisteren of stilstand)
        const bool noSc = getNoSidechain() && renderRunning;
        bridge.send ({ "SET", std::to_string (solo), std::to_string (dry), std::to_string (transport),
                       std::to_string (render),
                       (token + (keep.empty() ? "" : "-K") + (noSc ? "-S" : "")).toStdString(),
                       keep, noSc ? "1" : "0" });
        lastToken = token;
        lastSetSent = now;

        if (transport == 3)
            needStop = false;
    }
}

void SoloRenderAudioProcessor::handleBridgeMessage (const std::vector<std::string>& fields)
{
    if (fields.empty())
        return;

    const auto& cmd = fields[0];

    if (cmd == "HI")
    {
        scriptVersion = fields.size() >= 2 ? juce::String (fields[1]).getIntValue() : 0;
        lastToken.clear();   // stand opnieuw doorgeven
    }
    else if (cmd == "T" && fields.size() >= 5)
    {
        const int index = juce::String (fields[1]).getIntValue();

        if (index > 0)
        {
            auto& row = tracks[index];
            row.index = index;
            row.name = juce::String::fromUTF8 (fields[2].c_str());
            row.used = fields[3] == "1";
            row.hasFx = fields[4] == "1";
        }
    }
    else if (cmd == "R" && fields.size() >= 3)
    {
        // R | insert | "0a,9s" (a = audio, s = sidechain) | kan sidechain herkennen (1/0)
        const int index = juce::String (fields[1]).getIntValue();

        if (index > 0)
        {
            auto& row = tracks[index];
            row.index = index;
            row.routes.clear();
            row.routesKnown = true;

            for (const auto& part : juce::StringArray::fromTokens (juce::String::fromUTF8 (fields[2].c_str()), ",", ""))
            {
                const auto t = part.trim();
                if (t.isEmpty())
                    continue;

                Route route;
                route.dest = t.getIntValue();
                route.sidechain = t.endsWithChar ('s');
                row.routes.push_back (route);
            }
        }

        if (fields.size() >= 4)
            sidechainDetect = fields[3] == "1";
    }
    else if (cmd == "STOPPED")
    {
        if (renderRunning)
        {
            renderRunning = false;
            setRecordParam (false);
            captureNote = "Render onderbroken (afspelen gestopt in FL).";
        }

        listenTrack = 0;
    }
    else if (cmd == "SEL")
    {
        // Het script speelt alleen de tijdselectie uit de playlist (in plaats van het hele nummer).
        if (fields.size() >= 2 && fields[1] == "1" && renderRunning && ! captureNote.contains ("tijdselectie"))
            captureNote << "  (Alleen de tijdselectie uit de playlist.)";
    }
    else if (cmd == "END")
    {
        // Einde nummer: de opname sluit zichzelf af (~0,3 s stilte) en schuift dan door.
    }
}

juce::File SoloRenderAudioProcessor::getBatchesFile() const
{
    return getAppFolder().getChildFile ("batches.txt");
}

juce::StringArray SoloRenderAudioProcessor::getBatchNames() const
{
    juce::StringArray names;
    const auto file = getBatchesFile();

    for (const auto& b : solorender::parseBatches (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string()))
        names.add (juce::String::fromUTF8 (b.name.c_str()));

    return names;
}

bool SoloRenderAudioProcessor::applyBatch (const juce::String& name)
{
    const auto file = getBatchesFile();

    for (const auto& b : solorender::parseBatches (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string()))
    {
        if (juce::String::fromUTF8 (b.name.c_str()) != name)
            continue;

        setIntSet (selectedKey, std::set<int> (b.tracks.begin(), b.tracks.end()));
        setIntSet (dryKey, std::set<int> (b.dry.begin(), b.dry.end()));

        // Namen uit de batch: alleen op inserts die nog een standaardnaam hebben (Insert 3),
        // zodat we nooit een naam overschrijven die je in dit project zelf koos.
        int renamed = 0;

        if (bridge.scriptAlive())
            for (const auto& [t, nm] : b.names)
            {
                const auto it = tracks.find (t);
                const auto current = it != tracks.end() ? it->second.name : juce::String();
                const auto wanted = juce::String::fromUTF8 (nm.c_str());

                if (solorender::isDefaultTrackName (current.toStdString()) && current != wanted)
                {
                    renameTrack (t, wanted);
                    ++renamed;
                }
            }

        captureNote = "Batch '" + name + "' gekozen"
                      + (renamed > 0 ? ", " + juce::String (renamed) + (renamed == 1 ? " insert" : " inserts") + " hernoemd." : juce::String ("."));
        return true;
    }

    return false;
}

void SoloRenderAudioProcessor::saveBatch (const juce::String& name)
{
    const auto clean = name.trim().replaceCharacters ("|\r\n", "   ");

    if (clean.isEmpty())
        return;

    const auto file = getBatchesFile();
    auto batches = solorender::parseBatches (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string());
    batches.erase (std::remove_if (batches.begin(), batches.end(),
                                   [&] (const solorender::Batch& b) { return juce::String::fromUTF8 (b.name.c_str()) == clean; }),
                   batches.end());

    solorender::Batch batch;
    batch.name = clean.toStdString();

    for (int t : getIntSet (selectedKey))
        batch.tracks.push_back (t);

    for (int t : getIntSet (dryKey))
        if (getIntSet (selectedKey).count (t) > 0)
            batch.dry.push_back (t);

    // De echte namen van deze inserts meebewaren (vaste namen per artiest).
    for (int t : batch.tracks)
    {
        const auto it = tracks.find (t);

        if (it != tracks.end() && ! solorender::isDefaultTrackName (it->second.name.toStdString()))
            batch.names[t] = it->second.name.toStdString();
    }

    if (batch.tracks.empty())
        return;

    batches.push_back (batch);
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::String::fromUTF8 (solorender::formatBatches (batches).c_str()));
}

void SoloRenderAudioProcessor::deleteBatch (const juce::String& name)
{
    const auto file = getBatchesFile();
    auto batches = solorender::parseBatches (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string());
    batches.erase (std::remove_if (batches.begin(), batches.end(),
                                   [&] (const solorender::Batch& b) { return juce::String::fromUTF8 (b.name.c_str()) == name; }),
                   batches.end());
    file.replaceWithText (juce::String::fromUTF8 (solorender::formatBatches (batches).c_str()));
}

juce::String SoloRenderAudioProcessor::renderTakeName() const
{
    // "<projectnaam> stems", zodat renders van verschillende nummers elkaar niet overschrijven.
    const auto project = juce::File::createLegalFileName (flauto::projectName()).trim();

    if (project.isEmpty() || project.equalsIgnoreCase ("untitled"))
        return "Mix stems";

    return project + " stems";
}

juce::File SoloRenderAudioProcessor::getCurrentTakeFolder() const
{
    return getStemsFolder().getChildFile (juce::String (sheet.takeName.empty() ? "Mix stems" : sheet.takeName));
}

juce::File SoloRenderAudioProcessor::getZipFile() const
{
    const auto folder = getCurrentTakeFolder();
    return folder.getSiblingFile (folder.getFileName() + ".zip");
}

void SoloRenderAudioProcessor::startZip()
{
    if (zipBusy.load())
        return;

    if (sumBusy.load())
    {
        const juce::ScopedLock lock (zipLock);
        zipError = "Wacht tot het optellen klaar is.";
        return;
    }

    if (zipThread.joinable())
        zipThread.join();

    const auto folder = getCurrentTakeFolder();
    const auto files = folder.findChildFiles (juce::File::findFiles, false, "*.wav");
    const auto target = getZipFile();

    {
        const juce::ScopedLock lock (zipLock);
        zipError.clear();
        zipPath.clear();
    }

    if (files.isEmpty())
    {
        const juce::ScopedLock lock (zipLock);
        zipError = "Geen stems gevonden in '" + folder.getFileName() + "'.";
        return;
    }

    juce::int64 total = 0;

    for (const auto& f : files)
        total += f.getSize();

    if (target.getBytesFreeOnVolume() < total + 50 * 1024 * 1024)
    {
        const juce::ScopedLock lock (zipLock);
        zipError = "Te weinig vrije ruimte voor de zip (" + juce::File::descriptionOfSizeInBytes (total) + " nodig).";
        return;
    }

    zipBusy = true;
    zipProgress = 0.0;

    zipThread = std::thread ([this, files, target]
    {
        juce::ZipFile::Builder builder;

        for (const auto& f : files)
            builder.addFile (f, 0, f.getFileName());   // WAV laat zich nauwelijks inpakken: opslaan is veel sneller

        const auto temp = target.getSiblingFile (target.getFileNameWithoutExtension() + ".partial");
        temp.deleteFile();
        bool ok = false;

        {
            juce::FileOutputStream out (temp);

            if (out.openedOk())
                ok = builder.writeToStream (out, &zipProgress);
        }

        if (ok)
        {
            target.deleteFile();
            ok = temp.moveFileTo (target);
        }
        else
        {
            temp.deleteFile();
        }

        {
            const juce::ScopedLock lock (zipLock);

            if (ok)
                zipPath = target.getFullPathName();
            else
                zipError = "Inpakken mislukt (schijf vol?).";
        }

        zipBusy = false;
    });
}

SoloRenderAudioProcessor::ZipState SoloRenderAudioProcessor::getZipState() const
{
    ZipState z;
    z.busy = zipBusy.load();
    z.progress = (float) zipProgress;

    const juce::ScopedLock lock (zipLock);
    z.error = zipError;
    z.path = zipPath;

    if (z.path.isEmpty() && ! z.busy && getZipFile().existsAsFile())
        z.path = getZipFile().getFullPathName();

    return z;
}

bool SoloRenderAudioProcessor::mailStems (juce::String& messageOut)
{
    const auto email = getEmail();
    const auto zip = getZipFile();

    if (zipBusy.load())
    {
        messageOut = "Even wachten: de zip wordt nog gemaakt.";
        return false;
    }

    if (! zip.existsAsFile())
    {
        messageOut = "Maak eerst een zip.";
        return false;
    }

    const auto take = getCurrentTakeFolder().getFileName();
    const auto count = getCurrentTakeFolder().findChildFiles (juce::File::findFiles, false, "*.wav").size();
    const auto subject = "Stems - " + (take.endsWith (" stems") ? take.dropLastCharacters (6) : take);
    const auto body = "Hoi,\n\nHierbij de stems van " + take + " (" + juce::String (count) + " bestanden).\n\nGemaakt met SoloRender.\n";

   #if JUCE_MAC
    juce::String script;
    script << "tell application \"Mail\"\n"
           << "  set m to make new outgoing message with properties {subject:" << appleScriptString (subject)
           << ", content:" << appleScriptString (body) << ", visible:true}\n"
           << "  tell m\n";

    if (email.isNotEmpty())
        script << "    make new to recipient at end of to recipients with properties {address:" << appleScriptString (email) << "}\n";

    script << "    make new attachment with properties {file name:(POSIX file " << appleScriptString (zip.getFullPathName())
           << ")} at after the last paragraph\n"
           << "  end tell\n"
           << "  activate\n"
           << "end tell\n";

    if (! mailProcess.start (juce::StringArray { "/usr/bin/osascript", "-e", script }, 0))
    {
        messageOut = "Mail kon niet worden geopend.";
        return false;
    }

    messageOut = "Mail is geopend met de zip als bijlage. Controleer en druk zelf op Verstuur.";
   #else
    juce::URL ("mailto:" + email + "?subject=" + juce::URL::addEscapeChars (subject, true)
               + "&body=" + juce::URL::addEscapeChars (body + "\nBijlage: " + zip.getFileName(), true))
        .launchInDefaultBrowser();
    zip.revealToUser();
    messageOut = "Je mailprogramma is geopend. Sleep de zip (staat geselecteerd) erin als bijlage.";
   #endif

    if (zip.getSize() > 20 * 1024 * 1024)
        messageOut << " Let op: " << juce::File::descriptionOfSizeInBytes (zip.getSize())
                   << " is te groot voor gewone mail; Mail gebruikt dan Mail Drop (iCloud).";

    return true;
}

void SoloRenderAudioProcessor::openWeTransfer()
{
    const auto zip = getZipFile();
    juce::URL ("https://wetransfer.com/").launchInDefaultBrowser();
    zip.revealToUser();
    captureNote = "WeTransfer is geopend. Sleep " + zip.getFileName() + " (staat geselecteerd in Finder) in het venster"
                  + (getEmail().isNotEmpty() ? ", vul " + getEmail() + " in" : juce::String())
                  + " en klik op Verzenden.";
}

bool SoloRenderAudioProcessor::shareViaWeTransfer (juce::String& messageOut)
{
    if (sumBusy.load())
    {
        messageOut = "Wacht tot het optellen klaar is.";
        return false;
    }

    if (zipBusy.load())
    {
        weTransferPending = true;
        messageOut = "De zip wordt gemaakt; daarna opent WeTransfer vanzelf.";
        return true;
    }

    // Altijd een verse zip van de huidige stems: een oude zip kan stems van een vorige render bevatten.
    startZip();

    if (! zipBusy.load())
    {
        const juce::ScopedLock lock (zipLock);
        messageOut = zipError.isNotEmpty() ? zipError : juce::String ("Kon geen zip maken.");
        return false;
    }

    weTransferPending = true;
    messageOut = "Zip maken... daarna opent WeTransfer vanzelf.";
    return true;
}

//==============================================================================
// FL-koppeling: script installeren/bijwerken, en de Master herkennen.
//==============================================================================
juce::File SoloRenderAudioProcessor::getSettingsFile() const
{
    return getAppFolder().getChildFile ("settings.txt");
}

juce::String SoloRenderAudioProcessor::readSetting (const juce::String& key) const
{
    juce::StringArray lines;
    lines.addLines (getSettingsFile().loadFileAsString());

    for (const auto& line : lines)
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
            return line.fromFirstOccurrenceOf ("=", false, false).trim();

    return {};
}

void SoloRenderAudioProcessor::writeSetting (const juce::String& key, const juce::String& value)
{
    juce::StringArray lines, out;
    lines.addLines (getSettingsFile().loadFileAsString());
    bool replaced = false;

    for (const auto& line : lines)
    {
        if (line.trim().isEmpty())
            continue;

        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
        {
            out.add (key + "=" + value);
            replaced = true;
        }
        else
        {
            out.add (line);
        }
    }

    if (! replaced)
        out.add (key + "=" + value);

    getSettingsFile().getParentDirectory().createDirectory();
    getSettingsFile().replaceWithText (out.joinIntoString ("\n") + "\n");
}

juce::File SoloRenderAudioProcessor::getKnownFlHardwareFolder() const
{
    const auto stored = readSetting ("flHardware");

    if (stored.isNotEmpty() && juce::File (stored).isDirectory())
        return juce::File (stored);

    const auto standard = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                              .getChildFile ("Image-Line/FL Studio/Settings/Hardware");

    return standard.isDirectory() ? standard : juce::File();
}

bool SoloRenderAudioProcessor::isFlScriptInstalled() const
{
    const auto hw = getKnownFlHardwareFolder();
    return hw != juce::File() && hw.getChildFile ("SoloRender/device_SoloRender.py").existsAsFile();
}

bool SoloRenderAudioProcessor::installFlScript (const juce::File& chosen, juce::String& messageOut)
{
    // Uitzoeken waar "Settings/Hardware" zit. De gebruiker kiest meestal zijn FL user data
    // folder (zie FL: Options > File settings), soms de Hardware-map zelf.
    juce::File hw;

    if (chosen == juce::File())
        hw = getKnownFlHardwareFolder();
    else if (chosen.getFileName() == "Hardware")
        hw = chosen;
    else if (chosen.getFileName() == "SoloRender" && chosen.getParentDirectory().getFileName() == "Hardware")
        hw = chosen.getParentDirectory();
    else if (chosen.getChildFile ("FL Studio/Settings/Hardware").isDirectory() || ! chosen.getChildFile ("Settings").isDirectory())
        hw = chosen.getChildFile ("FL Studio/Settings/Hardware");
    else
        hw = chosen.getChildFile ("Settings/Hardware");

    if (hw == juce::File())
    {
        messageOut = "Kies je FL user data folder (in FL: Options > File settings > User data folder).";
        return false;
    }

    const auto target = hw.getChildFile ("SoloRender/device_SoloRender.py");
    target.getParentDirectory().createDirectory();

    if (! target.replaceWithData (BinaryData::device_SoloRender_py, (size_t) BinaryData::device_SoloRender_pySize))
    {
        messageOut = "Kon het script niet schrijven in " + target.getParentDirectory().getFullPathName();
        return false;
    }

    writeSetting ("flHardware", hw.getFullPathName());
    messageOut = "FL-koppeling geinstalleerd. Herstart FL Studio: FL koppelt het script dan zelf aan de poort SoloRender.";
    return true;
}

void SoloRenderAudioProcessor::autoUpdateFlScript()
{
    // Staat er een oudere versie van het script? Dan vervangen we hem stil: plugin en script
    // horen bij elkaar. (FL laadt de nieuwe versie bij de volgende start of 'Reload script'.)
    const auto hw = getKnownFlHardwareFolder();

    if (hw == juce::File())
        return;

    const auto target = hw.getChildFile ("SoloRender/device_SoloRender.py");
    const juce::MemoryBlock embedded (BinaryData::device_SoloRender_py, (size_t) BinaryData::device_SoloRender_pySize);
    juce::MemoryBlock current;

    if (target.existsAsFile() && target.loadFileAsData (current) && current == embedded)
        return;

    target.getParentDirectory().createDirectory();
    target.replaceWithData (embedded.getData(), embedded.getSize());
}

bool SoloRenderAudioProcessor::isOnMaster() const
{
    const juce::SpinLock::ScopedLockType lock (hostNameLock);
    return hostTrackName.trim().equalsIgnoreCase ("Master");
}

void SoloRenderAudioProcessor::autoSelectMasterMode()
{
    // Op de Master is alleen Capture zinvol (Solo gate zou de hele mix kunnen dempen).
    if (masterChecked || ! isOnMaster())
        return;

    masterChecked = true;

    if (! isCaptureMode())
        if (auto* mode = apvts.getParameter (modeId))
        {
            mode->beginChangeGesture();
            mode->setValueNotifyingHost (mode->convertTo0to1 ((float) captureMode));
            mode->endChangeGesture();
        }
}

//==============================================================================
// Optellen tot mix
//==============================================================================
namespace
{
const char* positionsFileName = "_posities.txt";
const char* originalsFolderName = "_origineel";
} // namespace

void SoloRenderAudioProcessor::moveOldStemsAside (const juce::File& folder)
{
    // Stems van een vorige render (met andere namen) zouden anders in de zip en de mail
    // belanden. Ze gaan naar "_vorige render"; daar staat alleen de render ervoor.
    if (! folder.isDirectory())
        return;

    const auto old = folder.findChildFiles (juce::File::findFiles, false, "*.wav");
    const auto positions = folder.getChildFile (positionsFileName);
    const auto originals = folder.getChildFile (originalsFolderName);
    const auto zipFile = folder.getSiblingFile (folder.getFileName() + ".zip");

    if (old.isEmpty() && ! positions.existsAsFile() && ! originals.isDirectory() && ! zipFile.existsAsFile())
        return;

    const auto aside = folder.getChildFile ("_vorige render");
    aside.deleteRecursively();
    aside.createDirectory();

    for (const auto& f : old)
        f.moveFileTo (aside.getChildFile (f.getFileName()));

    if (positions.existsAsFile())
        positions.moveFileTo (aside.getChildFile (positions.getFileName()));

    if (originals.isDirectory())
        originals.moveFileTo (aside.getChildFile (originals.getFileName()));

    if (zipFile.existsAsFile())
        zipFile.moveFileTo (aside.getChildFile (zipFile.getFileName()));

    const juce::ScopedLock lock (zipLock);
    zipPath.clear();
    zipError.clear();
}

void SoloRenderAudioProcessor::recordStartPosition (const juce::String& fileName, juce::int64 startSample)
{
    const auto file = getCurrentTakeFolder().getChildFile (positionsFileName);
    auto positions = solorender::parseStartPositions (file.existsAsFile() ? file.loadFileAsString().toStdString() : std::string());
    const auto name = fileName.toStdString();
    bool found = false;

    for (auto& p : positions)
        if (p.first == name)
        {
            p.second = (int64_t) startSample;
            found = true;
        }

    if (! found)
        positions.emplace_back (name, (int64_t) startSample);

    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::String::fromUTF8 (solorender::formatStartPositions (positions).c_str()));
}

void SoloRenderAudioProcessor::startSumToMix()
{
    if (sumBusy.load())
        return;

    if (sumThread.joinable())
        sumThread.join();

    const auto folder = getCurrentTakeFolder();
    const auto posFile = folder.getChildFile (positionsFileName);
    const auto positions = solorender::parseStartPositions (posFile.existsAsFile() ? posFile.loadFileAsString().toStdString()
                                                                                   : std::string());

    auto positionOf = [&] (const juce::String& name) -> int64_t
    {
        for (const auto& p : positions)
            if (p.first == name.toStdString())
                return p.second;
        return 0;
    };

    juce::String mixName;
    juce::StringArray stems;

    for (const auto& f : renderedFiles)
    {
        if (f.isMix)
            mixName = f.file;
        else if (! f.dry)
            stems.add (f.file);
    }

    if (mixName.isEmpty() || stems.isEmpty() || ! folder.getChildFile (mixName).existsAsFile())
    {
        captureNote = "Optellen tot mix overgeslagen: geen referentie-mix of stems gevonden.";
        return;
    }

    // Originelen apart zetten; de nieuwe stems komen op hun plek.
    const auto originals = folder.getChildFile (originalsFolderName);
    originals.createDirectory();

    solorender::SumJob job;
    job.mixPath = folder.getChildFile (mixName).getFullPathName().toStdString();
    job.mixStart = positionOf (mixName);

    for (const auto& name : stems)
    {
        const auto src = folder.getChildFile (name);
        const auto dst = originals.getChildFile (name);
        dst.deleteFile();

        if (! src.moveFileTo (dst))
        {
            captureNote = "Optellen tot mix mislukt: kon '" + name + "' niet verplaatsen.";
            return;
        }

        job.stemIn.push_back (dst.getFullPathName().toStdString());
        job.stemStart.push_back (positionOf (name));
        job.stemOut.push_back (src.getFullPathName().toStdString());
    }

    sumBusy = true;
    sumFinished = false;
    sumProgress = 0.0f;
    captureNote = "Optellen tot mix... (" + juce::String (stems.size()) + " stems)";

    sumThread = std::thread ([this, job]
    {
        solorender::SumReport report;
        std::string error;
        const bool ok = solorender::sumStemsToMix (job, report, error, &sumProgress);
        juce::String message;

        if (ok)
        {
            const double db = report.residualDb();
            message = "Klaar: de stems tellen nu precies op tot de mix.";

            if (db > -200.0)
                message << " (Het verschil was " << juce::String (db, 1) << " dB; originelen staan in '_origineel'.)";

            if (db > -6.0)
                message << " Let op: de stems weken sterk af van de mix. Meestal komt dat door routing: een gekozen insert stuurt door naar een andere gekozen insert (dan zit hetzelfde geluid in twee stems), of een compressor/limiter op de Master. Kan ook: iets willekeurigs (random, vrije LFO).";
        }
        else
        {
            // Terugzetten zoals het was.
            for (size_t i = 0; i < job.stemIn.size(); ++i)
            {
                const juce::File out (juce::String::fromUTF8 (job.stemOut[i].c_str()));
                const juce::File in (juce::String::fromUTF8 (job.stemIn[i].c_str()));
                out.deleteFile();
                in.moveFileTo (out);
            }

            message = "Optellen tot mix mislukt: " + juce::String::fromUTF8 (error.c_str()) + ". De originele stems zijn teruggezet.";
        }

        {
            const juce::ScopedLock lock (sumLock);
            sumResult = message;
        }

        sumFinished = true;
        sumBusy = false;
    });
}

void SoloRenderAudioProcessor::pollSumToMix()
{
    if (sumBusy.load())
    {
        captureNote = "Optellen tot mix... " + juce::String (juce::roundToInt (sumProgress.load() * 100.0f)) + "%";
        return;
    }

    if (sumFinished.exchange (false))
    {
        {
            const juce::ScopedLock lock (sumLock);
            captureNote = sumResult;
            doneNote = sumResult;
        }

        startPostProcess();
    }
}

//==============================================================================
// Nabewerking: WAV-formaat omzetten (als gekozen), stille stems melden, geluidje.
juce::StringArray SoloRenderAudioProcessor::wavFormatNames()
{
    return { "WAV 24-bit (zoals FL)",
             "WAV 32-bit float (zoals FL)",
             "WAV 24-bit 44,1 kHz",
             "WAV 24-bit 48 kHz",
             "WAV 16-bit 44,1 kHz (cd)",
             "WAV 24-bit 96 kHz" };
}

static bool wavFormatFor (int index, solorender::WavFormat& out)
{
    switch (index)
    {
        case 1: out = { 0.0, 32 };      return true;
        case 2: out = { 44100.0, 24 };  return true;
        case 3: out = { 48000.0, 24 };  return true;
        case 4: out = { 44100.0, 16 };  return true;
        case 5: out = { 96000.0, 24 };  return true;
        default: return false;          // zoals FL: niets omzetten
    }
}

void SoloRenderAudioProcessor::setWavFormat (int index)
{
    wavFormatChoice = juce::jlimit (0, wavFormatNames().size() - 1, index);
    writeSetting ("wavFormat", juce::String (wavFormatChoice));
}

void SoloRenderAudioProcessor::setTailSeconds (int seconds)
{
    tailSecondsSetting = juce::jlimit (0, 30, seconds);
    writeSetting ("tail", juce::String (tailSecondsSetting));
}

void SoloRenderAudioProcessor::startPostProcess()
{
    solorender::WavFormat format;

    if (postBusy.load() || ! wavFormatFor (wavFormatChoice, format) || renderedFiles.empty())
    {
        renderFinished (doneNote);
        return;
    }

    if (postThread.joinable())
        postThread.join();

    const auto folder = getCurrentTakeFolder();
    juce::StringArray files;

    for (const auto& f : renderedFiles)
        if (folder.getChildFile (f.file).existsAsFile())
            files.add (folder.getChildFile (f.file).getFullPathName());

    postBusy = true;
    postFinished = false;
    postProgress = 0.0f;
    captureNote = "Omzetten naar " + wavFormatNames()[wavFormatChoice] + "...";

    postThread = std::thread ([this, files, format]
    {
        juce::String message;
        int done = 0;

        for (int i = 0; i < files.size(); ++i)
        {
            const juce::File src (files[i]);

            // Staat het al goed (zelfde rate en bitdiepte)? Dan niets doen.
            {
                solorender::WavFileReader probe;
                std::string err;

                if (probe.open (src.getFullPathName().toStdString(), err))
                {
                    const bool sameRate = format.sampleRate <= 0.0 || std::abs (probe.rate() - format.sampleRate) < 0.5;
                    const bool sameBits = format.bits == 32 ? probe.isFloatData()
                                                            : (! probe.isFloatData() && probe.bitsPerSample() == format.bits);

                    if (sameRate && sameBits)
                    {
                        postProgress = (float) (i + 1) / (float) files.size();
                        continue;
                    }
                }
            }

            const auto tmp = src.getSiblingFile (src.getFileNameWithoutExtension() + ".omzetten.wav");
            std::string error;
            std::atomic<float> fileProgress { 0.0f };

            // Voortgang: per bestand doorgeven aan het totaal.
            std::atomic<bool> stop { false };
            std::thread ticker ([&]
            {
                while (! stop.load())
                {
                    postProgress = ((float) i + fileProgress.load()) / (float) files.size();
                    std::this_thread::sleep_for (std::chrono::milliseconds (100));
                }
            });

            const bool ok = solorender::convertWav (src.getFullPathName().toStdString(), tmp.getFullPathName().toStdString(),
                                                    format, error, &fileProgress);
            stop = true;
            ticker.join();

            if (! ok || ! tmp.existsAsFile() || ! tmp.moveFileTo (src))
            {
                tmp.deleteFile();
                message = "Omzetten van " + src.getFileName() + " mislukt: " + juce::String::fromUTF8 (error.c_str())
                          + " De andere stems staan er wel.";
                break;
            }

            ++done;
        }

        if (message.isEmpty())
            message = done > 0 ? "Omgezet naar " + wavFormatNames()[wavFormatChoice] + " (" + juce::String (done) + " bestanden)."
                               : juce::String();

        {
            const juce::ScopedLock lock (sumLock);
            postResult = message;
        }

        postFinished = true;
        postBusy = false;
    });
}

void SoloRenderAudioProcessor::pollPostProcess()
{
    if (postBusy.load())
    {
        captureNote = "Omzetten naar " + wavFormatNames()[wavFormatChoice] + "... "
                      + juce::String (juce::roundToInt (postProgress.load() * 100.0f)) + "%";
        return;
    }

    if (postFinished.exchange (false))
    {
        juce::String extra;
        {
            const juce::ScopedLock lock (sumLock);
            extra = postResult;
        }

        renderFinished (doneNote + (extra.isNotEmpty() ? " " + extra : juce::String()));
    }
}

void SoloRenderAudioProcessor::renderFinished (const juce::String& note)
{
    auto text = note;

    if (! silentStems.isEmpty())
        text << "  LET OP: " << silentStems.joinIntoString (", ")
             << (silentStems.size() == 1 ? " was helemaal stil" : " waren helemaal stil")
             << ". Komt er in FL geluid uit die insert? Kijk of je sporen er echt naartoe gerouteerd zijn.";

    captureNote = text;
    doneNote.clear();
    flauto::playDoneSound (! silentStems.isEmpty());
}

//==============================================================================
// Turbo: FL's eigen export per stem starten (alleen Mac). Stappen per stem:
//   settle     - het script zet de juiste insert solo (even wachten)
//   waitSave   - File > Export > Wave file... is ingedrukt, wacht op het opslagvenster
//   waitRender - opslagvenster ingevuld, wacht op FL's render-venster en druk op Start
//   rendering  - FL rendert; wij nemen op; klaar als de pass doorschuift
//==============================================================================
bool SoloRenderAudioProcessor::turboAvailable()
{
    return flauto::available();
}

bool SoloRenderAudioProcessor::turboActive() const
{
    return wrapperType != wrapperType_Undefined && renderRunning && ! getRenderInVst() && ! allDone
           && ! turboFailed && turboAvailable();
}

juce::File SoloRenderAudioProcessor::turboTarget() const
{
    // FL schrijft zijn eigen export hierheen; wij gebruiken onze eigen opname en ruimen dit op.
    return getAppFolder().getChildFile ("_fl-export").getChildFile ("solorender-pass.wav");
}

void SoloRenderAudioProcessor::turboLog (const juce::String& line) const
{
    const auto file = getAppFolder().getChildFile ("turbo-log.txt");

    if (file.getSize() > 512 * 1024)
        file.deleteFile();

    file.appendText (juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + line + "\n");
}

void SoloRenderAudioProcessor::turboFail (const juce::String& why)
{
    const bool panelWasOurs = turboStep == TurboStep::waitSave && turboSavePrepared;

    turboFailed = true;
    turboStep = TurboStep::idle;
    turboLog ("MISLUKT: " + why + "\n" + flauto::describeWindows());

    // Ons ingevulde opslagvenster niet laten openstaan.
    if (panelWasOurs && flauto::savePanelOpen())
    {
        juce::String info;
        flauto::cancelSavePanel (info);
        turboLog ("opslagvenster annuleren: " + info);
    }
    captureNote = "Turbo gestopt: " + why + ". Ga verder met Cmd+R per stem (SoloRender schuift zelf door), of kies In VST.";
}

void SoloRenderAudioProcessor::turboProtectOutput (const juce::File& flOutput)
{
    turboFlOutput = flOutput;

    if (flOutput == juce::File())
        return;

    turboLog ("FL schrijft naar: " + flOutput.getFullPathName());

    for (const auto& b : turboBackups)
        if (b.first == flOutput)
            return;   // al opzij gezet; wat daar nu staat is van ons

    if (! flOutput.existsAsFile())
        return;

    // Een bestaand bestand (bijv. je eigen eerdere export) niet laten overschrijven.
    auto backup = flOutput.getSiblingFile (flOutput.getFileNameWithoutExtension() + " (bewaard door SoloRender)"
                                           + flOutput.getFileExtension());
    backup = backup.getNonexistentSibling (false);

    if (flOutput.moveFileTo (backup))
    {
        turboBackups.emplace_back (flOutput, backup);
        turboLog ("bestaand bestand opzij gezet: " + backup.getFileName());
    }
    else
    {
        turboLog ("LET OP: kon " + flOutput.getFileName() + " niet opzij zetten");
    }
}

void SoloRenderAudioProcessor::turboCleanOutput()
{
    // Alleen FL's export van deze pass: het bestand moet nieuwer zijn dan de start van de pass.
    if (turboFlOutput != juce::File() && turboFlOutput.existsAsFile()
        && turboFlOutput.getLastModificationTime() >= turboPassStart - juce::RelativeTime::seconds (2.0))
    {
        turboFlOutput.deleteFile();
    }

    turboFlOutput = juce::File();
}

void SoloRenderAudioProcessor::turboRestoreBackups()
{
    for (const auto& [original, backup] : turboBackups)
    {
        if (! backup.existsAsFile())
            continue;

        if (original.existsAsFile())
            continue;   // er staat iets nieuws: niets overschrijven, de reservekopie blijft staan

        if (backup.moveFileTo (original))
            turboLog ("teruggezet: " + original.getFileName());
    }

    turboBackups.clear();
}

void SoloRenderAudioProcessor::pollTurbo()
{
    if (! turboActive())
    {
        // Klaar, gestopt of mislukt: FL's laatste export opruimen en opzij gezette bestanden
        // terugzetten (pas als FL niet meer in zijn export-actie zit).
        if (turboMenuDepth == 0 && (turboFlOutput != juce::File() || ! turboBackups.empty())
            && flauto::menuItemState ({ "File", "Export", "Wave file" }) == 1)
        {
            turboCleanOutput();
            turboRestoreBackups();
        }

        turboStep = TurboStep::idle;
        return;
    }

    const auto now = juce::Time::getMillisecondCounter();
    const auto* pass = sheet.activePass();
    const auto passName = pass != nullptr ? juce::String (pass->name) : juce::String ("?");
    const auto progress = " (" + juce::String (sheet.activeIndex + 1) + " van " + juce::String ((int) sheet.passes.size()) + ")";

    switch (turboStep)
    {
        case TurboStep::idle:
        {
            if (recorder.isCapturing())
                return;

            if (sheet.activeIndex != turboPass)
            {
                turboPass = sheet.activeIndex;
                turboTries = 0;
            }
            else if (++turboTries > 2)
            {
                turboFail ("de export van " + passName + " lukte 2 keer niet");
                return;
            }

            turboTarget().deleteFile();
            turboStep = TurboStep::settle;
            turboSince = now;
            captureNote = "Turbo: " + passName + " klaarzetten" + progress;
            break;
        }

        case TurboStep::settle:
        {
            if (now - turboSince < 800 || turboMenuDepth > 0)   // solo laten landen; vorige export eerst helemaal af
                return;

            // FL is na een export nog even bezig ("Finalizing"); het menu staat dan grijs.
            const juce::StringArray exportMenu { "File", "Export", "Wave file" };
            const int menuState = flauto::menuItemState (exportMenu);

            if (menuState == -1)
            {
                turboFail ("het menu File > Export > Wave file is niet gevonden");
                return;
            }

            if (menuState == 0)
            {
                if (! turboWaitLogged)
                {
                    turboLog ("menu nog grijs (FL is bezig), even wachten");
                    turboWaitLogged = true;
                }

                if (now - turboSince > 30000)
                    turboFail ("FL bleef 30 s bezig (File > Export bleef grijs)");

                return;
            }

            turboWaitLogged = false;
            turboPassStart = juce::Time::getCurrentTime();
            turboBaseline = flauto::visibleWindows();
            turboLog ("pass " + juce::String (turboPass + 1) + " '" + passName + "': File > Export > Wave file");

            // Eerst de stap zetten: FL opent het opslagvenster (en later het render-venster)
            // modaal BINNEN deze menu-aanroep. Onze timer loopt daar gewoon door en handelt
            // die vensters dan af; pas als FL klaar is komt pressMenu terug.
            turboStep = TurboStep::waitSave;
            turboSince = now;
            turboSavePrepared = false;
            turboEnterCount = 0;
            turboLastEnter = 0;
            const int passBefore = turboPass;

            ++turboMenuDepth;
            const bool pressed = flauto::pressMenu (exportMenu);
            --turboMenuDepth;

            if (! pressed && turboStep == TurboStep::waitSave && turboPass == passBefore)
            {
                turboFail ("File > Export > Wave file kon niet worden gekozen");
            }

            return;
        }

        case TurboStep::waitSave:
        {
            if (const int panel = flauto::savePanelWindow())
            {
                if (! turboSavePrepared)
                {
                    const auto target = turboTarget();
                    turboLog ("opslagvenster gevonden -> " + target.getFullPathName());

                    if (! flauto::prepareSavePanel (target))
                    {
                        turboFail ("het opslagvenster kon niet worden ingevuld");
                        return;
                    }

                    turboSavePrepared = true;
                    turboSince = now;
                    return;
                }

                // Even laten landen (het venster draait deels in een ander proces), dan Enter = Save.
                // Hooguit 3 keer, met 1,5 s ertussen.
                if (now - turboSince > 600 && now - turboLastEnter > 1500)
                {
                    if (turboEnterCount >= 3)
                    {
                        turboFail ("het opslagvenster ging niet dicht (Save niet gelukt)");
                        return;
                    }

                    // Waar FL echt gaat schrijven (het venster negeert soms onze map/naam).
                    if (turboEnterCount == 0)
                        turboProtectOutput (flauto::savePanelFile());

                    ++turboEnterCount;
                    turboLastEnter = now;

                    // FL's modale sessie met "OK" beëindigen. Geen gesimuleerde toetsen naar FL:
                    // een Return liet FL eerder vastlopen.
                    juce::ignoreUnused (panel);
                    juce::String info;
                    const bool ok = flauto::confirmSavePanel (info);
                    turboLog ("opslagvenster bevestigen (stopModal): " + juce::String (ok ? "ok" : "mislukt") + "  " + info);
                }

                return;
            }

            if (turboSavePrepared)   // opslagvenster is dicht: door naar het render-venster
            {
                turboLog ("opslagvenster dicht");
                turboStep = TurboStep::waitRender;
                turboSince = now;
                turboWindow = 0;
                turboPressed = false;
                turboSawCapture = false;
                return;
            }

            if (recorder.isCapturing())   // FL rendert al (geen opslagvenster nodig)
            {
                turboStep = TurboStep::rendering;
                turboSince = now;
                turboSawCapture = true;
                return;
            }

            if (now - turboSince > 8000)
                turboFail ("FL opende geen opslagvenster");

            break;
        }

        case TurboStep::waitRender:
        {
            if (recorder.isCapturing())
            {
                turboLog ("render loopt");
                turboStep = TurboStep::rendering;
                turboSince = now;
                turboSawCapture = true;
                captureNote = "Turbo: " + passName + " wordt geëxporteerd" + progress;
                return;
            }

            if (turboWindow == 0)
            {
                // Alleen het venster waar FL modaal op wacht: dat is het render-venster.
                // (Een willekeurig 'nieuw' venster kan een hulpvenster van het opslagvenster
                // zijn; een Return daarheen liet FL vastlopen in een eindeloze lus.)
                const int w = flauto::modalWindowNumber();

                if (w != 0 && ! turboBaseline.contains (w))
                {
                    turboWindow = w;
                    turboSince = now;
                    turboLog ("render-venster: '" + flauto::windowTitle (w) + "'");
                }
            }

            if (turboWindow != 0 && ! turboPressed && now - turboSince > 500)
            {
                // Nog steeds het modale render-venster? Anders niets sturen en opnieuw zoeken.
                if (flauto::modalWindowNumber() != turboWindow)
                {
                    turboWindow = 0;
                    return;
                }

                turboPressed = true;

                // Klik op FL's Start-knop (rechtsonder in het render-venster). Geen Return-toets:
                // die liet FL twee keer vastlopen in een eindeloze lus.
                int winW = 0, winH = 0;

                if (! flauto::windowSize (turboWindow, winW, winH) || winW < 200 || winH < 200)
                {
                    turboFail ("het render-venster heeft een onverwachte grootte");
                    return;
                }

                const float x = (float) winW - 41.0f, y = (float) winH - 24.0f;
                turboLog ("klik op Start (" + juce::String (x) + ", " + juce::String (y) + ") in "
                          + juce::String (winW) + "x" + juce::String (winH));
                flauto::clickInWindow (turboWindow, x, y);
                turboSince = now;
                return;
            }

            if (turboPressed && now - turboSince > 6000)
            {
                turboFail ("het render-venster startte niet (Start niet ingedrukt?)");
                return;
            }

            if (! turboPressed && now - turboSince > 8000)
                turboFail ("FL's render-venster verscheen niet");

            break;
        }

        case TurboStep::rendering:
        {
            if (recorder.isCapturing())
            {
                turboSawCapture = true;
                turboSince = now;
                return;
            }

            // Klaar met deze pass als hij is doorgeschoven (of alles klaar is).
            if (sheet.activeIndex != turboPass || allDone)
            {
                // FL schrijft zijn bestand nog af ("Finalizing"): pas opruimen als hij klaar is.
                if (flauto::menuItemState ({ "File", "Export", "Wave file" }) == 0)
                    return;

                turboLog ("klaar: " + juce::String (turboPass + 1));
                turboTarget().deleteFile();
                turboCleanOutput();
                turboStep = TurboStep::idle;

                if (allDone)
                    turboRestoreBackups();

                return;
            }

            // Opname afgelopen maar niet doorgeschoven (bijv. afgekeurd): na even wachten opnieuw.
            if (now - turboSince > 4000 && flauto::menuItemState ({ "File", "Export", "Wave file" }) != 0)
            {
                turboLog ("pass niet doorgeschoven, opnieuw. Notitie: " + captureNote);
                turboCleanOutput();
                turboStep = TurboStep::idle;
            }

            break;
        }
    }
}
