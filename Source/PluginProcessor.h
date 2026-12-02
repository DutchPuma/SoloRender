#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <mutex>
#include <string>

#include "Core/SilenceGate.h"
#include "Core/SoloSheet.h"
#include "Core/SumToMaster.h"
#include "Core/WavRecorder.h"
#include "FlBridge.h"

#include <set>
#include <thread>

/**
    SoloRender: gates a mixer insert according to a shared instruction sheet and can
    record its own input to a stem WAV. One instance per FL Studio mixer track.
*/
class SoloRenderAudioProcessor : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    struct Status
    {
        juce::String passName, takeName, tracksText, errorText, stemPath, note, trackName;
        int activeIndex = 0;
        int mode = 0;          ///< 0 solo gate, 1 mute gate, 2 off, 3 capture (master)
        int numPasses = 0;
        int track = 0;
        bool sheetValid = false;
        bool audible = true;
        bool armed = false;
        bool recording = false;
        double recordedSeconds = 0.0;
        juce::uint64 droppedFrames = 0;
        juce::uint32 offlineBlocks = 0, playingBlocks = 0, takesStarted = 0;   ///< diagnose
        float lastTakeSpeed = 0.0f, lastTakeSeconds = 0.0f;
        juce::StringArray passNames;   ///< naam per pass, voor de voortgangsbalk
        std::vector<int> passTracks;   ///< insert per pass (0 = mix)
        std::vector<bool> passDry;     ///< per pass: zonder effecten
        std::vector<std::vector<int>> passGroups;   ///< per pass: leden als het een groep is (anders leeg)
        std::map<int, juce::String> groupOf;        ///< insert -> groepsnaam (alleen als groeperen aan staat)
        bool allDone = false;
        bool rendering = false;        ///< een render-sessie loopt (Start gedrukt, nog niet klaar)
        bool renderInVst = true;
        int listening = 0;             ///< insert die nu beluisterd wordt (0 = geen)
        bool scriptConnected = false;
        bool summing = false;          ///< "optellen tot mix" loopt na de render
        bool turbo = false;            ///< Turbo stuurt FL's export aan
        float sumProgress = 0.0f;
    };

    SoloRenderAudioProcessor();
    ~SoloRenderAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SoloRender"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    /** De host (FL Studio) geeft hier de naam van de mixer track door. */
    void updateTrackProperties (const TrackProperties& properties) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    juce::AudioProcessorValueTreeState apvts;

    juce::File getSheetFile() const;
    juce::File getStemsFolder() const;
    /** Eigen exportmap kiezen (geldt voor alle projecten). Leeg = standaard (Documenten/SoloRender/stems). */
    void setStemsFolder (const juce::File& folder);
    bool hasCustomStemsFolder() const { return customStemsFolder != juce::File(); }
    juce::File getTrackNamesFile() const;

    static constexpr int captureMode = 3;

    /** Reads the sheet from disk (only when it changed, unless forceReload). */
    void reloadSheet (bool forceReload);

    juce::String getSheetText() const;

    /** Writes the sheet, reparses it and updates the gate. Returns false + error on failure. */
    bool applySheetText (const juce::String& text, juce::String& errorOut);

    Status getStatus() const;

    /** De 1-klik-start op de Master: maakt de sheet ("each: <inserts> [+mix]"), zet deze
        instance op Capture met opnemen aan, en begint bij de eerste insert. Het FL-script
        leest de parameter "Solo insert" en zet die insert op solo. */
    bool startMixStems (const juce::String& inserts, bool withMix, juce::String& errorOut,
                        const juce::String& take = "Mix stems", const juce::String& dryInserts = {},
                        const std::vector<solorender::TrackGroup>& groups = {});

    //==============================================================================
    // Studio: alles vanuit de plugin (via het FL-script). Alleen op de message thread.

    struct Route
    {
        int dest = 0;            // 0 = Master
        bool sidechain = false;  // send-level 0: alleen sidechain, geen geluid
    };

    struct TrackRow
    {
        int index = 0;
        juce::String name;
        bool used = false;
        bool hasFx = false;
        std::vector<Route> routes;   // waar deze insert heen gaat (van het FL-script)
        bool routesKnown = false;
    };

    /** Routing van een insert in mensentaal, voor onder de naam in de lijst.
        audio: "-> Master" / "-> 9 VOCALS   <- 2 Lead 1, 3 Lead 2"
        sidechain: "sidechain -> 9 VOCALS" (leeg als er geen sidechain is) */
    struct RoutingText
    {
        juce::String audio, sidechain;
    };
    RoutingText getRoutingText (int track) const;
    /** Kan het script sidechain herkennen (FL 2024 of nieuwer)? */
    bool canDetectSidechain() const noexcept { return sidechainDetect; }

    /** Inserts zoals het FL-script ze doorgeeft (zonder script: 1..16 als voorbeeld). */
    std::vector<TrackRow> getTracks() const;
    bool isScriptConnected() const;
    juce::String getBridgePort() const { return bridge.getPortName() + "  (" + bridge.getDiagnostics() + ")"; }

    /** FL-koppeling: het ingebakken FL-script in FL's map "Settings/Hardware" zetten.
        chosen mag de FL user data folder zijn, of iets daarbinnen; leeg = bekende/standaard map. */
    bool installFlScript (const juce::File& chosen, juce::String& messageOut);
    /** De Hardware-map die we kennen (eerder gekozen) of de standaardplek, of {} als onbekend. */
    juce::File getKnownFlHardwareFolder() const;
    bool isFlScriptInstalled() const;

    bool isSelected (int track) const;
    void setSelected (int track, bool on);
    bool isDry (int track) const;
    void setDry (int track, bool on);
    void selectAll (bool on);

    void renameTrack (int track, const juce::String& newName);

    /** Beluister een insert (solo, met/zonder fx). Nog eens = stoppen. 0 = stoppen. */
    void listen (int track);
    int getListeningTrack() const noexcept { return listenTrack; }

    bool startRender (juce::String& errorOut);
    void stopRender();
    bool isRendering() const noexcept { return renderRunning; }

    bool getRenderInVst() const;
    void setRenderInVst (bool inVst);
    bool getWithMix() const;
    void setWithMix (bool on);
    /** Inserts met gelijke namen (Lead 1, Lead 2, ...) samen als één stem renderen. Scheelt passes. */
    bool getGroupSimilar() const;
    void setGroupSimilar (bool on);
    /** De groepen die een render nu zou maken (gekozen, niet-dry inserts met gelijke namen). */
    std::vector<solorender::TrackGroup> currentGroups() const;

    /** "Optellen tot mix": na de render de stems zo aanpassen dat ze samen precies de mix
        (van de gekozen inserts) vormen. Originelen gaan naar de submap "_origineel". */
    bool getSumToMix() const;
    void setSumToMix (bool on);

    /** "Sidechain uit": tijdens een stem zet het FL-script sidechain-routes van buiten de stem
        naar de stem even uit (en daarna precies terug). Anders zet FL bij solo de sidechain-bron
        (bv. de beat) mee aan en hoor je die in de stem. Standaard uit: het is een keuze. */
    bool getNoSidechain() const;
    void setNoSidechain (bool on);
    bool isSumming() const noexcept { return sumBusy.load() || postBusy.load(); }

    /** WAV-formaat van de stems (index in wavFormatNames()). 0 = zoals FL (24-bit, FL's samplerate). */
    static juce::StringArray wavFormatNames();
    int getWavFormat() const noexcept { return wavFormatChoice; }
    void setWavFormat (int index);

    /** Extra seconden na het einde (galm/delay laten uitklinken), bij renderen in de VST. */
    static juce::Array<int> tailChoices() { return { 0, 2, 5, 10 }; }
    int getTailSeconds() const noexcept { return tailSecondsSetting; }
    void setTailSeconds (int seconds);

    juce::StringArray getBatchNames() const;
    bool applyBatch (const juce::String& name);
    void saveBatch (const juce::String& name);
    void deleteBatch (const juce::String& name);

    struct ZipState
    {
        bool busy = false;
        float progress = 0.0f;
        juce::String path, error;
    };

    void startZip();
    ZipState getZipState() const;
    juce::File getCurrentTakeFolder() const;
    juce::File getZipFile() const;

    juce::String getEmail() const;
    void setEmail (const juce::String& email);
    /** Opent een nieuw mailtje met de zip als bijlage (Mac: Mail). False + uitleg bij fout. */
    bool mailStems (juce::String& messageOut);
    /** WeTransfer heeft geen openbare API meer: maak (zo nodig) de zip, open wetransfer.com en
        laat de zip in Finder zien, zodat je hem er alleen nog in sleept. */
    bool shareViaWeTransfer (juce::String& messageOut);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void timerCallback() override;

    juce::File getAppFolder() const;
    void ensureDefaultSheet();
    void refreshGating();
    void handleRecorderFiles();

    /** Het wav-pad voor deze instance in de huidige take (message thread). Op de master
        (Capture) hangt de naam af van de actieve pass, anders van het spoornummer. */
    juce::File currentStemFile();
    juce::String trackNameFor (int track);
    void publishTrackName();
    /** Na een opname op de master: door naar de volgende pass (auto: next). */
    void handleCaptureFinished();
    bool isCaptureMode() const noexcept { return modeNow.load (std::memory_order_relaxed) == captureMode; }
    /** Zet het pad klaar zodat de audio-thread het bij een export meteen kan openen. */
    void planStemPath();
    /** Audio-thread, alleen bij een offline render (FL's export): open het klaargezette pad. */
    void openPlannedStemNow();
    void publishStatus();

    std::atomic<float>* trackParam = nullptr;
    std::atomic<float>* modeParam = nullptr;
    std::atomic<float>* recordParam = nullptr;
    std::atomic<float>* soloInsertParam = nullptr;
    bool allDone = false;

    /** Houdt "Solo insert" gelijk aan de insert van de actieve pass (0 = geen solo). */
    void publishSoloInsert();
    void finishTake();
    std::atomic<juce::uint32> offlineBlocks { 0 }, playingBlocks { 0 };
    // Snelheid van de laatste opname t.o.v. realtime (export > 1, gewoon afspelen ~ 1).
    double takeWallStartMs = 0.0;
    double preparedSampleRate = 44100.0;
    juce::int64 takeSamples = 0;
    bool takeWasOffline = false;
    std::atomic<float> lastTakeSpeed { 0.0f };
    std::atomic<float> lastTakeAudioSeconds { 0.0f };
    std::atomic<juce::uint32> takesStarted { 0 };
    juce::int64 idleSamples = 0;
public:
    static constexpr float minExportSpeed = 1.25f;
private:

    // --- Studio (message thread)
    void driveBridge();
    void handleBridgeMessage (const std::vector<std::string>& fields);
    std::set<int> getIntSet (const juce::Identifier& key) const;
    void setIntSet (const juce::Identifier& key, const std::set<int>& values);
    juce::File getBatchesFile() const;
    void setRecordParam (bool on);
    void autoUpdateFlScript();
    void autoSelectMasterMode();
    juce::File getSettingsFile() const;
    juce::String readSetting (const juce::String& key) const;
    void writeSetting (const juce::String& key, const juce::String& value);
    bool isOnMaster() const;
    bool masterChecked = false;

    FlBridge bridge;
    std::map<int, TrackRow> tracks;
    bool renderRunning = false;
    int renderRun = 0;
    int listenTrack = 0;
    int listenSeq = 0;
    int stopSeq = 0;
    bool needStop = false;
    juce::String lastToken;
    juce::uint32 lastSetSent = 0, lastHello = 0, lastPing = 0;

    // --- Optellen tot mix
    struct RenderedFile
    {
        juce::String file;
        bool isMix = false;
        bool dry = false;
    };

    std::vector<RenderedFile> renderedFiles;   // deze render, in volgorde
    std::vector<int> mixKeep;                  // referentie-mix: alleen deze inserts (leeg = hele mix)
    int scriptVersion = 0;                     // uit "HI|<versie>"; optellen vraagt versie 4+
    bool sidechainDetect = true;               // uit "R|..|..|<0/1>": FL kan send-levels lezen

    // --- Turbo: FL's export per stem zelf starten (Mac), zie FlAutomation.h
    enum class TurboStep { idle, settle, waitSave, waitRender, rendering };
    TurboStep turboStep = TurboStep::idle;
    juce::uint32 turboSince = 0;
    int turboPass = -1;
    int turboTries = 0;
    int turboWindow = 0;
    bool turboPressed = false;
    bool turboSawCapture = false;
    bool turboSavePrepared = false;
    int turboEnterCount = 0;
    juce::uint32 turboLastEnter = 0;
    bool turboFailed = false;
    int turboMenuDepth = 0;   // >0: we zitten nog in FL's export-menuactie (modale vensters)
    juce::Array<int> turboBaseline;
    bool turboWaitLogged = false;
    // FL's opslagvenster draait in een apart proces en negeert onze map/naam: FL schrijft
    // zijn export dan naast het project. Een bestaand bestand daar zetten we tijdelijk opzij
    // (en terug als Turbo klaar is); FL's verse export ruimen we na elke pass op.
    juce::File turboFlOutput;
    juce::Time turboPassStart;
    std::vector<std::pair<juce::File, juce::File>> turboBackups;   // origineel -> opzij gezet
    void turboProtectOutput (const juce::File& flOutput);
    void turboCleanOutput();
    void turboRestoreBackups();
    bool turboActive() const;
    void pollTurbo();
    void turboFail (const juce::String& why);
    void turboLog (const juce::String& line) const;
    juce::File turboTarget() const;
public:
    /** Turbo kan op dit systeem (Mac: FL's menubalk is bereikbaar). */
    static bool turboAvailable();
private:
    void recordStartPosition (const juce::String& fileName, juce::int64 startSample);
    void moveOldStemsAside (const juce::File& takeFolder);
    void startSumToMix();
    void pollSumToMix();
    std::thread sumThread;
    std::atomic<bool> sumBusy { false };
    std::atomic<bool> sumFinished { false };
    std::atomic<float> sumProgress { 0.0f };
    juce::CriticalSection sumLock;
    juce::String sumResult;
    std::atomic<juce::int64> takeStartSample { 0 };

    // --- Na de render: stille stems melden en (zo gekozen) het WAV-formaat omzetten
    int wavFormatChoice = 0;
    int tailSecondsSetting = 2;
    std::atomic<int> tailSamplesNow { 0 };          // audio-thread: hoe lang na stoppen doorschrijven
    std::atomic<float> lastTakePeak { 0.0f };
    juce::StringArray silentStems;                  // deze render: stems zonder geluid
    juce::String doneNote;                          // melding voor na de nabewerking
    void startPostProcess();
    void pollPostProcess();
    void renderFinished (const juce::String& note);
    juce::String renderTakeName() const;
    std::thread postThread;
    std::atomic<bool> postBusy { false };
    std::atomic<bool> postFinished { false };
    std::atomic<float> postProgress { 0.0f };
    juce::String postResult;

    std::thread zipThread;
    std::atomic<bool> zipBusy { false };
    double zipProgress = 0.0;
    mutable juce::CriticalSection zipLock;
    juce::String zipError, zipPath;
    juce::ChildProcess mailProcess;
    juce::File customStemsFolder;          // uit settings.txt ("stemsFolder"), leeg = standaard
    bool weTransferPending = false;        // zip wordt gemaakt; daarna WeTransfer openen
    void openWeTransfer();

    solorender::Sheet sheet;   // message thread only
    juce::File sheetFile;
    juce::int64 lastSheetStamp = -1;
    juce::int64 lastSheetSize = -1;

    solorender::SilenceGate gate;
    solorender::WavRecorder recorder;

    std::atomic<bool> audibleNow { true };
    std::atomic<bool> recordNow { false };
    std::atomic<int> trackNow { 0 };
    std::atomic<int> modeNow { 0 };
    std::atomic<bool> takeEnded { false };

    juce::SpinLock hostNameLock;
    juce::String hostTrackName;          // van updateTrackProperties
    juce::String publishedName;          // laatst weggeschreven naam
    int publishedTrack = 0;

    juce::int64 namesStamp = -1;
    std::map<int, std::string> namesCache;

    juce::String captureNote;

    struct TakeInfo
    {
        juce::String stemPath;
        juce::String takeName;
    };

    TakeInfo takeInfo;

    std::mutex plannedMutex;
    std::string plannedStemPath;

    mutable juce::CriticalSection statusLock;
    Status statusSnapshot;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloRenderAudioProcessor)
};
