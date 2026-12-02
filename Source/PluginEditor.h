#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

/** Eigen look voor SoloRender: donker, ronde knoppen, schakelaars als pill. */
class SoloLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SoloLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool isMouseOverButton, bool isButtonDown) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox&, juce::Label&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;

    // Uitleg-ballonnetjes als je met de muis op een knop staat
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};

/** Knop met een getekend icoon (afspelen/stop), zonder tekst. */
class IconButton : public juce::Button
{
public:
    enum class Icon { play, stop };

    IconButton() : juce::Button ("icon") {}
    void setIcon (Icon newIcon) { if (icon != newIcon) { icon = newIcon; repaint(); } }
    void paintButton (juce::Graphics&, bool isMouseOver, bool isDown) override;

private:
    Icon icon = Icon::play;
};

class SoloRenderAudioProcessorEditor;

/** Eén regel in de inserts-lijst: meenemen, nummer, naam (dubbelklik = hernoemen), FX/DRY, luisteren. */
class InsertRow : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    InsertRow (SoloRenderAudioProcessor&, int trackIndex);

    void refresh (const SoloRenderAudioProcessor::TrackRow&, const SoloRenderAudioProcessor::Status&);
    int getTrack() const noexcept { return track; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    /** Dubbelklik op de naam: de editor vraagt de nieuwe naam in een eigen venster. */
    std::function<void (int track, const juce::String& currentName)> onRenameRequest;

private:
    SoloRenderAudioProcessor& proc;
    int track;
    juce::ToggleButton include { "" };
    juce::Label name;
    juce::TextButton fxButton { "FX" };
    IconButton listenButton;
    bool isActivePass = false, isDone = false, rowSelected = false, scriptOk = false;
    juce::String lastName;
    juce::String groupName;   // "Lead" als deze insert met andere samen één stem wordt
    juce::String routeAudio, routeSidechain;   // routing onder de naam
    bool sidechainOff = false;                  // "Sidechain uit" staat aan
};

class SoloRenderAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    explicit SoloRenderAudioProcessorEditor (SoloRenderAudioProcessor&);
    ~SoloRenderAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showMessage (const juce::String& text, juce::Colour colour);

    /** Vraagt tekst in een eigen venster. In FL gaan toetsen in het plugin-venster soms naar
        FL zelf (spatie = afspelen, L = pattern/song); een los venster krijgt ze wel. */
    void askText (const juce::String& title, const juce::String& message, const juce::String& initial,
                  std::function<void (const juce::String&)> onOk);

private:
    void timerCallback() override;
    void rebuildRows();
    void refreshBatches();
    void saveSheet();
    void reloadSheet();
    void openStemsFolder();
    void startOrStop();
    void setAdvancedVisible (bool shouldShow);

    void paintBackground (juce::Graphics&);
    void paintHeader (juce::Graphics&);
    void paintProgress (juce::Graphics&);
    void paintStatusPill (juce::Graphics&, juce::Rectangle<float> area);
    void paintCardTitle (juce::Graphics&, juce::Rectangle<int> card, const juce::String& title, const juce::String& extra = {});

    SoloRenderAudioProcessor& proc;
    SoloLookAndFeel lookAndFeel;
    void setupTooltips();

    // Inserts
    juce::ToggleButton showAllToggle { "Alle tonen" };
    juce::TextButton allButton { "Alles" }, noneButton { "Niets" };
    juce::Viewport listViewport;
    juce::Component listContent;
    juce::OwnedArray<InsertRow> rows;
    juce::String rowsSignature;

    // Render
    juce::ComboBox batchBox;
    juce::TextButton deleteBatchButton { "Wis" };
    juce::TextButton saveBatchButton { "Bewaar batch" };
    juce::TextButton inVstButton { "In VST (auto)" }, exportButton { "Via Export (snel)" };
    juce::ToggleButton mixToggle { "+ hele mix" };
    juce::ToggleButton sumToggle { "Optellen tot mix" };
    juce::ToggleButton groupToggle { "Groepeer gelijke namen" };
    juce::ToggleButton sidechainToggle { "Sidechain uit" };
    juce::TextButton startButton { "Start render" };

    // Delen
    juce::TextButton zipButton { "Zip maken" };
    juce::TextButton emailButton;
    juce::TextButton mailButton { "Mail" };
    juce::TextButton folderButton { "Stems map" };
    juce::TextButton chooseFolderButton { "Exportmap..." };
    juce::TextButton weTransferButton { "WeTransfer" };
    void chooseStemsFolder();
    juce::TextButton linkButton { "Koppelen met FL" };
    std::unique_ptr<juce::FileChooser> chooser;
    void linkWithFl();

    // Onderbalk
    juce::Label modeLabel;
    juce::ComboBox modeBox;
    juce::ComboBox formatBox, tailBox;
    juce::ToggleButton recordButton { "Opnemen" };
    juce::TextButton advancedButton { "Geavanceerd" };

    // Geavanceerd
    juce::TextEditor sheetEditor;
    juce::TextButton applyButton { "Opslaan & toepassen" };
    juce::TextButton reloadButton { "Herladen" };
    juce::Label diagLabel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> recordAttachment;

    SoloRenderAudioProcessor::Status status;
    SoloRenderAudioProcessor::ZipState zip;
    juce::String message;
    juce::Colour messageColour;
    juce::int64 messageUntil = 0;

    juce::Rectangle<int> headerArea, insertsCard, renderCard, progressCard, shareCard, footerArea, advancedCard;
    juce::Rectangle<int> headlineArea, progressBarArea, zipInfoArea, noListArea;

    juce::String lastLoadedText;
    bool editorDirty = false;
    bool advancedVisible = false;
    float pulse = 0.0f;
    juce::Image backgroundCache;
    juce::String backgroundKey;   // achtergrond (verlopen, raster, korrel) wordt maar één keer getekend

    static constexpr int baseHeight = 680;
    static constexpr int advancedHeight = 230;

    // Toont de uitleg (setTooltip) na ~0,6 s stilstaan met de muis. Als laatste, zodat hij
    // als eerste verdwijnt.
    juce::TooltipWindow tooltipWindow { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloRenderAudioProcessorEditor)
};
