#include "PluginEditor.h"

namespace
{
namespace col
{
const juce::Colour bg       { 0xff0f1216 };
const juce::Colour bgTop    { 0xff151a21 };
const juce::Colour card     { 0xff181d24 };
const juce::Colour cardHi   { 0xff1f252e };
const juce::Colour rowHi    { 0xff222a35 };
const juce::Colour border   { 0xff2a313c };
const juce::Colour field    { 0xff11151a };
const juce::Colour text     { 0xffe8ebf0 };
const juce::Colour dim      { 0xff8a94a3 };
const juce::Colour faint    { 0xff545e6c };
const juce::Colour accent   { 0xffff7a2f };   // oranje, past bij FL
const juce::Colour green    { 0xff4fd58c };
const juce::Colour red      { 0xffff5a5f };
const juce::Colour amber    { 0xffffc24a };
} // namespace col

juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

/** "Track 12" -> "12", "Mix" -> "MIX". */
juce::String shortName (const juce::String& name)
{
    const auto digits = name.retainCharacters ("0123456789");
    return digits.isNotEmpty() ? digits : name.substring (0, 4).toUpperCase();
}

void drawCard (juce::Graphics& g, juce::Rectangle<int> r)
{
    if (r.isEmpty())
        return;

    g.setColour (col::card);
    g.fillRoundedRectangle (r.toFloat(), 10.0f);
    g.setColour (col::border);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f);
}

constexpr int rowHeight = 48;      // 34 voor de bediening + een regel routing eronder
constexpr int rowTop = 34;
} // namespace

//==============================================================================
SoloLookAndFeel::SoloLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, col::bg);
    setColour (juce::TextButton::buttonColourId, col::cardHi);
    setColour (juce::TextButton::buttonOnColourId, col::accent);
    setColour (juce::TextButton::textColourOffId, col::text);
    setColour (juce::TextButton::textColourOnId, col::bg);
    setColour (juce::ToggleButton::textColourId, col::text);
    setColour (juce::ToggleButton::tickColourId, col::accent);
    setColour (juce::ComboBox::backgroundColourId, col::field);
    setColour (juce::ComboBox::textColourId, col::text);
    setColour (juce::ComboBox::outlineColourId, col::border);
    setColour (juce::ComboBox::arrowColourId, col::dim);
    setColour (juce::PopupMenu::backgroundColourId, col::card);
    setColour (juce::PopupMenu::textColourId, col::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, col::bg);
    setColour (juce::TextEditor::backgroundColourId, col::field);
    setColour (juce::TextEditor::textColourId, col::text);
    setColour (juce::TextEditor::outlineColourId, col::border);
    setColour (juce::TextEditor::focusedOutlineColourId, col::accent);
    setColour (juce::TextEditor::highlightColourId, col::accent.withAlpha (0.35f));
    setColour (juce::CaretComponent::caretColourId, col::accent);
    setColour (juce::Label::textColourId, col::dim);
    setColour (juce::Label::textWhenEditingColourId, col::text);
    setColour (juce::Label::backgroundWhenEditingColourId, col::field);
    setColour (juce::Label::outlineWhenEditingColourId, col::accent);
    setColour (juce::TooltipWindow::backgroundColourId, col::cardHi);
    setColour (juce::TooltipWindow::textColourId, col::text);
    setColour (juce::TooltipWindow::outlineColourId, col::border);
    setColour (juce::ScrollBar::thumbColourId, col::border);
}

namespace
{
juce::TextLayout layoutTooltip (const juce::String& text)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::topLeft);
    s.append (text, font (13.5f), col::text);
    s.setLineSpacing (2.0f);

    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, 300.0f);
    return layout;
}
} // namespace

juce::Rectangle<int> SoloLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                        juce::Rectangle<int> parentArea)
{
    const auto layout = layoutTooltip (tipText);
    const int w = (int) std::ceil (layout.getWidth()) + 26;
    const int h = (int) std::ceil (layout.getHeight()) + 20;

    // Naast de muis, en binnen het venster: rechts/onder als er plek is, anders links/boven.
    const int x = screenPos.x + w + 18 > parentArea.getRight() ? screenPos.x - w - 6 : screenPos.x + 16;
    const int y = screenPos.y + h + 24 > parentArea.getBottom() ? screenPos.y - h - 8 : screenPos.y + 20;

    return juce::Rectangle<int> (x, y, w, h).constrainedWithin (parentArea);
}

void SoloLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<float> ((float) width, (float) height);
    g.fillAll (col::cardHi);
    g.setColour (col::accent.withAlpha (0.55f));
    g.drawRect (r, 1.0f);
    g.setColour (col::accent);
    g.fillRect (r.withWidth (3.0f));   // oranje streepje links, zoals de rest van de plugin

    layoutTooltip (text).draw (g, r.reduced (14.0f, 10.0f).withTrimmedLeft (2.0f));
}

void SoloLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                            bool isMouseOverButton, bool isButtonDown)
{
    auto r = button.getLocalBounds().toFloat().reduced (0.5f);
    auto c = backgroundColour;

    if (! button.isEnabled())
        c = c.withMultipliedAlpha (0.4f);
    else if (isButtonDown)
        c = c.darker (0.15f);
    else if (isMouseOverButton)
        c = c.brighter (0.12f);

    g.setColour (c);
    g.fillRoundedRectangle (r, 7.0f);

    if (backgroundColour != col::accent)
    {
        g.setColour (isMouseOverButton ? col::faint : col::border);
        g.drawRoundedRectangle (r, 7.0f, 1.0f);
    }
}

juce::Font SoloLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    const bool primary = button.findColour (juce::TextButton::buttonColourId) == col::accent;
    return font (juce::jmin (15.0f, (float) buttonHeight * 0.45f), primary);
}

void SoloLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool isMouseOverButton, bool)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const float h = juce::jmin (18.0f, bounds.getHeight() - 4.0f);
    const float w = h * 1.8f;
    auto pill = juce::Rectangle<float> (bounds.getX() + 1.0f, bounds.getCentreY() - h * 0.5f, w, h);
    const bool on = button.getToggleState();

    g.setColour (on ? col::accent : (isMouseOverButton ? col::faint : col::border));
    g.fillRoundedRectangle (pill, h * 0.5f);

    const float knob = h - 4.0f;
    const float x = on ? pill.getRight() - knob - 2.0f : pill.getX() + 2.0f;
    g.setColour (on ? col::bg : col::dim);
    g.fillEllipse (x, pill.getY() + 2.0f, knob, knob);

    if (button.getButtonText().isNotEmpty())
    {
        g.setColour (button.isEnabled() ? col::text : col::faint);
        g.setFont (font (14.0f));
        g.drawFittedText (button.getButtonText(), bounds.withTrimmedLeft (w + 9.0f).toNearestInt(),
                          juce::Justification::centredLeft, 1);
    }
}

void SoloLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (col::field);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (box.hasKeyboardFocus (true) ? col::accent : col::border);
    g.drawRoundedRectangle (r, 7.0f, 1.0f);

    juce::Path arrow;
    const float cx = (float) width - 14.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.0f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (col::dim);
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::PopupMenu::Options SoloLookAndFeel::getOptionsForComboBoxPopupMenu (juce::ComboBox& box, juce::Label& label)
{
    auto options = LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label);

    // Keuzelijsten onderin het venster klappen omhoog open, zodat ze niet buiten beeld vallen.
    if (auto* top = box.getTopLevelComponent())
    {
        const auto centre = top->getLocalPoint (&box, box.getLocalBounds().getCentre());

        if (centre.y > top->getHeight() / 2)
            options = options.withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::upwards);
    }

    return options;
}

juce::Font SoloLookAndFeel::getComboBoxFont (juce::ComboBox&) { return font (14.0f); }

void SoloLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height), 7.0f);
}

void SoloLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    const bool focused = editor.hasKeyboardFocus (true) && ! editor.isReadOnly();
    g.setColour (focused ? col::accent : col::border);
    g.drawRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f),
                            7.0f, focused ? 1.5f : 1.0f);
}

void SoloLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                     bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver, bool)
{
    auto thumb = isScrollbarVertical ? juce::Rectangle<int> (x + width / 2 - 2, thumbStartPosition, 4, thumbSize)
                                     : juce::Rectangle<int> (thumbStartPosition, y + height / 2 - 2, thumbSize, 4);
    g.setColour (isMouseOver ? col::faint : col::border);
    g.fillRoundedRectangle (thumb.toFloat(), 2.0f);
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool isMouseOver, bool isDown)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    auto c = on ? col::accent : col::cardHi;

    if (! isEnabled())
        c = c.withMultipliedAlpha (0.4f);
    else if (isDown)
        c = c.darker (0.15f);
    else if (isMouseOver)
        c = c.brighter (0.12f);

    g.setColour (c);
    g.fillRoundedRectangle (r, 7.0f);

    if (! on)
    {
        g.setColour (isMouseOver ? col::faint : col::border);
        g.drawRoundedRectangle (r, 7.0f, 1.0f);
    }

    const auto centre = r.getCentre();
    g.setColour (on ? col::bg : (isEnabled() ? col::text : col::faint));

    if (icon == Icon::play)
    {
        juce::Path p;
        p.addTriangle (centre.x - 4.0f, centre.y - 6.0f, centre.x - 4.0f, centre.y + 6.0f, centre.x + 6.0f, centre.y);
        g.fillPath (p);
    }
    else
    {
        g.fillRoundedRectangle (juce::Rectangle<float> (10.0f, 10.0f).withCentre (centre), 2.0f);
    }
}

//==============================================================================
InsertRow::InsertRow (SoloRenderAudioProcessor& p, int trackIndex) : proc (p), track (trackIndex)
{
    include.setTooltip ("Aanvinken = deze insert wordt een eigen stem bij het renderen.");
    include.onClick = [this] { proc.setSelected (track, include.getToggleState()); };
    addAndMakeVisible (include);

    name.setFont (font (14.0f));
    name.setColour (juce::Label::textColourId, col::text);
    name.setTooltip ("Naam van de insert. Dubbelklik om hem te hernoemen: de naam verandert ook in FL en wordt de bestandsnaam van de stem.");
    name.setInterceptsMouseClicks (false, false);   // dubbelklik komt bij de rij
    setTooltip (name.getTooltip());                 // daarom staat de uitleg op de rij zelf
    addAndMakeVisible (name);

    fxButton.setClickingTogglesState (false);
    fxButton.setTooltip ("FX: de stem klinkt met de effecten op deze insert. DRY: zonder de effecten van deze insert "
                         "(bussen, sends en master tellen wel mee). Klik om te wisselen.");
    fxButton.onClick = [this] { proc.setDry (track, ! proc.isDry (track)); };
    addAndMakeVisible (fxButton);

    listenButton.setTooltip ("Beluister alleen deze insert, precies zoals hij in de stem komt (met FX of DRY). Klik nog eens om te stoppen.");
    listenButton.onClick = [this] { proc.listen (track); };
    addAndMakeVisible (listenButton);
}

void InsertRow::refresh (const SoloRenderAudioProcessor::TrackRow& row, const SoloRenderAudioProcessor::Status& status)
{
    rowSelected = proc.isSelected (track);
    include.setToggleState (rowSelected, juce::dontSendNotification);

    if (row.name != lastName)
    {
        lastName = row.name;
        name.setText (row.name, juce::dontSendNotification);
    }

    const bool dry = proc.isDry (track);
    fxButton.setButtonText (dry ? "DRY" : "FX");
    fxButton.setColour (juce::TextButton::buttonColourId, dry ? col::amber.withAlpha (0.18f) : col::cardHi);
    fxButton.setColour (juce::TextButton::textColourOffId, dry ? col::amber : (row.hasFx ? col::green : col::dim));

    scriptOk = status.scriptConnected;
    const bool listening = status.listening == track;
    listenButton.setToggleState (listening, juce::dontSendNotification);
    listenButton.setIcon (listening ? IconButton::Icon::stop : IconButton::Icon::play);
    listenButton.setEnabled (scriptOk && ! status.rendering);

    bool active = false, done = false;

    for (size_t i = 0; i < status.passTracks.size(); ++i)
    {
        const auto& members = i < status.passGroups.size() ? status.passGroups[i] : std::vector<int>();
        const bool mine = status.passTracks[i] == track
                          || std::find (members.begin(), members.end(), track) != members.end();

        if (mine)
        {
            done = status.allDone || (int) i < status.activeIndex;
            active = ! status.allDone && (int) i == status.activeIndex && (status.rendering || status.armed);
        }
    }

    const auto it = status.groupOf.find (track);
    const auto group = it != status.groupOf.end() ? it->second : juce::String();

    const auto routing = proc.getRoutingText (track);
    const bool scOff = proc.getNoSidechain();

    if (active != isActivePass || done != isDone || group != groupName
        || routing.audio != routeAudio || routing.sidechain != routeSidechain || scOff != sidechainOff)
    {
        isActivePass = active;
        isDone = done;
        groupName = group;
        routeAudio = routing.audio;
        routeSidechain = routing.sidechain;
        sidechainOff = scOff;
        repaint();
    }
}

void InsertRow::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f, 2.0f);

    if (rowSelected || isActivePass)
    {
        g.setColour (isActivePass ? col::accent.withAlpha (0.12f) : col::rowHi);
        g.fillRoundedRectangle (r, 7.0f);
    }

    if (isActivePass)
    {
        g.setColour (col::accent);
        g.fillRoundedRectangle (r.withWidth (3.0f), 1.5f);
    }

    g.setColour (rowSelected ? col::text : col::faint);
    g.setFont (font (12.0f, true));
    g.drawText (juce::String (track).paddedLeft ('0', 2), juce::Rectangle<int> (44, 0, 26, rowTop),
                juce::Justification::centredLeft);

    // Routing onder de naam: waar gaat het geluid heen, wat komt erin, en sidechains
    if (routeAudio.isNotEmpty() || routeSidechain.isNotEmpty())
    {
        auto line = juce::Rectangle<int> (name.getX() + 4, rowTop - 3, listenButton.getRight() - name.getX() - 4, getHeight() - rowTop);
        g.setFont (font (11.0f));

        juce::GlyphArrangement ga;
        ga.addLineOfText (g.getCurrentFont(), routeAudio, 0.0f, 0.0f);
        const int audioW = juce::jmin (line.getWidth(), juce::roundToInt (ga.getBoundingBox (0, -1, true).getWidth()) + 14);

        g.setColour (col::dim);
        g.drawFittedText (routeAudio, line.removeFromLeft (audioW), juce::Justification::centredLeft, 1, 0.8f);

        if (routeSidechain.isNotEmpty())
        {
            auto text = routeSidechain;
            if (sidechainOff)
                text << "  (uit bij render)";
            g.setColour (sidechainOff ? col::dim.withAlpha (0.7f) : col::amber);
            g.drawFittedText (text, line, juce::Justification::centredLeft, 1, 0.8f);
        }
    }

    if (groupName.isNotEmpty())
    {
        // label: deze insert gaat samen met andere in de stem "Lead"
        const auto tagArea = juce::Rectangle<int> (name.getRight() - 112, 0, 90, rowTop).reduced (0, 9);
        const auto text = juce::String::fromUTF8 ("\xe2\x86\x92 ") + groupName;
        g.setColour (col::accent.withAlpha (0.14f));
        g.fillRoundedRectangle (tagArea.toFloat(), 6.0f);
        g.setColour (col::accent);
        g.setFont (font (11.0f, true));
        g.drawFittedText (text, tagArea.reduced (6, 0), juce::Justification::centred, 1);
    }

    if (isDone)
    {
        // vinkje
        const auto at = juce::Point<float> ((float) name.getRight() - 14.0f, (float) rowTop * 0.5f);
        juce::Path tick;
        tick.startNewSubPath (at.x - 5.0f, at.y);
        tick.lineTo (at.x - 1.5f, at.y + 3.5f);
        tick.lineTo (at.x + 5.0f, at.y - 4.0f);
        g.setColour (col::green);
        g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void InsertRow::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (scriptOk && name.getBounds().contains (e.getEventRelativeTo (this).getPosition()) && onRenameRequest)
        onRenameRequest (track, lastName);
}

void InsertRow::resized()
{
    auto r = getLocalBounds().withHeight (rowTop).reduced (6, 4);
    include.setBounds (r.removeFromLeft (36));
    r.removeFromLeft (30);   // nummer
    listenButton.setBounds (r.removeFromRight (30));
    r.removeFromRight (6);
    fxButton.setBounds (r.removeFromRight (50));
    r.removeFromRight (6);
    name.setBounds (r);
}

//==============================================================================
SoloRenderAudioProcessorEditor::SoloRenderAudioProcessorEditor (SoloRenderAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lookAndFeel);

    // --- Inserts
    showAllToggle.setTooltip ("Ook inserts tonen waar niets op binnenkomt.");
    showAllToggle.onClick = [this] { rowsSignature.clear(); rebuildRows(); };
    addAndMakeVisible (showAllToggle);
    allButton.onClick = [this] { proc.selectAll (true); };
    noneButton.onClick = [this] { proc.selectAll (false); };
    addAndMakeVisible (allButton);
    addAndMakeVisible (noneButton);

    listViewport.setViewedComponent (&listContent, false);
    listViewport.setScrollBarsShown (true, false);
    listViewport.setScrollBarThickness (8);
    addAndMakeVisible (listViewport);

    // --- Render
    batchBox.setTextWhenNothingSelected ("Batch kiezen...");
    batchBox.setTextWhenNoChoicesAvailable ("Nog geen batches");
    batchBox.onChange = [this]
    {
        if (batchBox.getSelectedId() > 0 && proc.applyBatch (batchBox.getText()))
        {
            showMessage ("Batch '" + batchBox.getText() + "' geladen.", col::green);
        }
    };
    addAndMakeVisible (batchBox);

    deleteBatchButton.onClick = [this]
    {
        if (batchBox.getSelectedId() > 0)
        {
            proc.deleteBatch (batchBox.getText());
            refreshBatches();
        }
    };
    addAndMakeVisible (deleteBatchButton);

    saveBatchButton.setTooltip ("Bewaar de aangevinkte inserts met hun FX/DRY-keuze onder een naam.");
    saveBatchButton.onClick = [this]
    {
        askText ("Batch bewaren", "Naam voor deze selectie (bijv. Vocals dry):",
                 batchBox.getSelectedId() > 0 ? batchBox.getText() : juce::String(),
                 [this] (const juce::String& n)
                 {
                     if (n.trim().isEmpty())
                         return;

                     proc.saveBatch (n.trim());
                     refreshBatches();
                     batchBox.setText (n.trim(), juce::dontSendNotification);
                     showMessage ("Batch '" + n.trim() + "' bewaard.", col::green);
                 });
    };
    addAndMakeVisible (saveBatchButton);

    for (auto* b : { &inVstButton, &exportButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4711);
        addAndMakeVisible (b);
    }

    inVstButton.setTooltip ("De VST speelt het nummer zelf af en neemt elke stem op. Je hoeft niets in FL te doen (realtime).");
    exportButton.setTooltip ("Sneller (x6), maar per stem zelf File > Export > WAV in FL.");
    inVstButton.onClick = [this] { proc.setRenderInVst (true); };
    exportButton.onClick = [this] { proc.setRenderInVst (false); };

    mixToggle.setTooltip ("Als laatste ook de hele mix, als referentie.");
    mixToggle.onClick = [this] { proc.setWithMix (mixToggle.getToggleState()); };
    addAndMakeVisible (mixToggle);

    sumToggle.setTooltip ("Na de render de stems zo aanpassen dat ze samen precies de mix vormen, "
                          "ook met een compressor of limiter op de master. Originelen blijven bewaard in '_origineel'.");
    sumToggle.onClick = [this] { proc.setSumToMix (sumToggle.getToggleState()); };
    addAndMakeVisible (sumToggle);

    groupToggle.onClick = [this] { proc.setGroupSimilar (groupToggle.getToggleState()); };
    addAndMakeVisible (groupToggle);

    sidechainToggle.setTooltip ("Sidechain uit tijdens het renderen. Zonder dit zet FL bij solo ook de bron van een sidechain aan "
                                "(bv. de beat die je vocals laat pompen), en hoor je die in de stem. Met dit aan zet SoloRender "
                                "die sidechain-routes per stem even uit en daarna precies terug. Nadeel: het pompen/ducken "
                                "door die sidechain zit dan niet in de stem. In de lijst zie je de sidechains in oranje.");
    sidechainToggle.onClick = [this] { proc.setNoSidechain (sidechainToggle.getToggleState()); };
    addAndMakeVisible (sidechainToggle);

    startButton.setColour (juce::TextButton::buttonColourId, col::accent);
    startButton.setColour (juce::TextButton::textColourOffId, col::bg);
    startButton.onClick = [this] { startOrStop(); };
    addAndMakeVisible (startButton);

    // --- Delen
    zipButton.setTooltip ("Pak alle stems in een .zip (naast de map met stems).");
    zipButton.onClick = [this] { proc.startZip(); };
    addAndMakeVisible (zipButton);

    emailButton.setTooltip ("Naar wie de stems gaan. Klik om te wijzigen.");
    emailButton.onClick = [this]
    {
        askText ("E-mailadres", "Naar wie moeten de stems?", proc.getEmail(),
                 [this] (const juce::String& e) { proc.setEmail (e.trim()); });
    };
    addAndMakeVisible (emailButton);

    mailButton.setTooltip ("Opent een nieuw mailtje met de zip als bijlage. Je verstuurt het zelf.");
    mailButton.onClick = [this]
    {
        juce::String msg;
        const bool ok = proc.mailStems (msg);
        showMessage (msg, ok ? col::green : col::amber);
    };
    addAndMakeVisible (mailButton);

    folderButton.onClick = [this] { openStemsFolder(); };
    addAndMakeVisible (folderButton);

    chooseFolderButton.onClick = [this] { chooseStemsFolder(); };
    addAndMakeVisible (chooseFolderButton);

    weTransferButton.onClick = [this]
    {
        juce::String msg;
        const bool ok = proc.shareViaWeTransfer (msg);
        showMessage (msg, ok ? col::green : col::red);
    };
    addAndMakeVisible (weTransferButton);

    linkButton.setColour (juce::TextButton::buttonColourId, col::amber.withAlpha (0.25f));
    linkButton.setTooltip ("Zet het FL-script op de goede plek. Daarna FL herstarten: FL koppelt het dan zelf.");
    linkButton.onClick = [this] { linkWithFl(); };
    addChildComponent (linkButton);

    // --- Onderbalk
    modeLabel.setText ("Modus", juce::dontSendNotification);
    modeLabel.setFont (font (13.0f));
    addAndMakeVisible (modeLabel);

    formatBox.addItemList (SoloRenderAudioProcessor::wavFormatNames(), 1);
    formatBox.setSelectedItemIndex (proc.getWavFormat(), juce::dontSendNotification);
    formatBox.onChange = [this] { proc.setWavFormat (formatBox.getSelectedItemIndex()); };
    addAndMakeVisible (formatBox);

    {
        const auto choices = SoloRenderAudioProcessor::tailChoices();

        for (int i = 0; i < choices.size(); ++i)
            tailBox.addItem (choices[i] == 0 ? juce::String ("Staart: geen") : "Staart: " + juce::String (choices[i]) + " s", i + 1);

        tailBox.setSelectedItemIndex (juce::jmax (0, choices.indexOf (proc.getTailSeconds())), juce::dontSendNotification);
        tailBox.onChange = [this]
        {
            const auto c = SoloRenderAudioProcessor::tailChoices();
            proc.setTailSeconds (c[juce::jmax (0, tailBox.getSelectedItemIndex())]);
        };
        addAndMakeVisible (tailBox);
    }

    modeBox.addItemList ({ "Solo gate", "Mute gate", "Uit", "Capture (master)" }, 1);
    modeBox.setTooltip ("Capture (master): op de Master, neemt per stem op met bussen, sends en master-effecten.");
    addAndMakeVisible (modeBox);
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "mode", modeBox);

    recordButton.setTooltip ("Opnemen staat aan zodra je op Start drukt.");
    addAndMakeVisible (recordButton);
    recordAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "record", recordButton);

    advancedButton.setClickingTogglesState (true);
    advancedButton.onClick = [this] { setAdvancedVisible (advancedButton.getToggleState()); };
    addAndMakeVisible (advancedButton);

    // --- Geavanceerd
    sheetEditor.setMultiLine (true, true);
    sheetEditor.setReturnKeyStartsNewLine (true);
    sheetEditor.setTabKeyUsedAsCharacter (false);
    sheetEditor.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain)));
    sheetEditor.setIndents (10, 8);
    lastLoadedText = proc.getSheetText();
    sheetEditor.setText (lastLoadedText, false);
    sheetEditor.onTextChange = [this] { editorDirty = true; };
    addChildComponent (sheetEditor);
    applyButton.onClick = [this] { saveSheet(); };
    reloadButton.onClick = [this] { reloadSheet(); };
    addChildComponent (applyButton);
    addChildComponent (reloadButton);
    diagLabel.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain)));
    diagLabel.setColour (juce::Label::textColourId, col::faint);
    addChildComponent (diagLabel);

    status = proc.getStatus();
    refreshBatches();
    rebuildRows();

    setResizable (true, true);
    setResizeLimits (820, baseHeight, 1600, baseHeight + advancedHeight + 500);
    setupTooltips();
    setSize (920, baseHeight);
    startTimerHz (30);
}

SoloRenderAudioProcessorEditor::~SoloRenderAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void SoloRenderAudioProcessorEditor::rebuildRows()
{
    const auto all = proc.getTracks();
    const bool showAll = showAllToggle.getToggleState();
    juce::String signature (showAll ? "A" : "U");
    std::vector<int> visible;

    for (const auto& row : all)
        if (showAll || row.used || proc.isSelected (row.index))
        {
            visible.push_back (row.index);
            signature << "," << row.index;
        }

    if (signature == rowsSignature)
        return;

    rowsSignature = signature;
    rows.clear();

    for (int index : visible)
    {
        auto* row = rows.add (new InsertRow (proc, index));
        row->onRenameRequest = [this] (int t, const juce::String& current)
        {
            askText ("Insert " + juce::String (t) + " hernoemen", "Nieuwe naam (ook in de mixer van FL):", current,
                     [this, t] (const juce::String& n)
                     {
                         if (n.trim().isNotEmpty())
                         {
                             proc.renameTrack (t, n.trim());
                             showMessage ("Insert " + juce::String (t) + " heet nu '" + n.trim() + "'.", col::green);
                         }
                     });
        };
        listContent.addAndMakeVisible (row);
    }

    resized();
}

void SoloRenderAudioProcessorEditor::refreshBatches()
{
    const auto current = batchBox.getText();
    batchBox.clear (juce::dontSendNotification);
    const auto names = proc.getBatchNames();

    for (int i = 0; i < names.size(); ++i)
        batchBox.addItem (names[i], i + 1);

    if (names.contains (current))
        batchBox.setText (current, juce::dontSendNotification);
}

//==============================================================================
void SoloRenderAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (col::bgTop, 0.0f, 0.0f, col::bg, 0.0f, (float) getHeight() * 0.6f, false));
    g.fillAll();

    paintHeader (g);

    for (auto r : { insertsCard, renderCard, progressCard, shareCard })
        drawCard (g, r);

    if (advancedVisible)
        drawCard (g, advancedCard);

    int selectedCount = 0;

    for (const auto& row : proc.getTracks())
        if (proc.isSelected (row.index))
            ++selectedCount;

    paintCardTitle (g, insertsCard, "Inserts", juce::String (selectedCount) + " gekozen");
    paintCardTitle (g, renderCard, "Renderen");
    paintCardTitle (g, shareCard, "Delen");

    // Kolomkoppen boven de lijst
    {
        auto h = insertsCard.reduced (14, 0).withTop (listViewport.getY() - 18).withHeight (16);
        g.setColour (col::faint);
        g.setFont (font (11.0f, true));
        g.drawText ("STEM", h.withTrimmedLeft (6).withWidth (40), juce::Justification::centredLeft);
        g.drawText ("NAAM  (dubbelklik = hernoemen)", h.withTrimmedLeft (78), juce::Justification::centredLeft);
        g.drawText ("FX", h.withTrimmedRight (52).removeFromRight (40), juce::Justification::centred);
        g.drawText ("LUISTER", h.removeFromRight (56), juce::Justification::centred);
    }

    if (! status.scriptConnected && ! noListArea.isEmpty())
    {
        g.setColour (col::amber.withAlpha (0.12f));
        g.fillRoundedRectangle (noListArea.toFloat(), 7.0f);
        g.setColour (col::amber);
        g.setFont (font (12.5f));
        const auto text = proc.isFlScriptInstalled()
            ? juce::String ("Nog geen verbinding met FL. Herstart FL Studio eenmalig: FL koppelt het script dan zelf "
                            "(voorbeeldlijst tot die tijd).")
            : juce::String ("Nog niet gekoppeld met FL (voorbeeldlijst). Klik op 'Koppelen met FL' en herstart FL "
                            "eenmalig. Daarna gaat het vanzelf.");
        g.drawFittedText (text, noListArea.reduced (10, 4).withTrimmedRight (linkButton.isVisible() ? 150 : 0),
                          juce::Justification::centredLeft, 3);
    }

    // Zip-status
    if (! zipInfoArea.isEmpty())
    {
        juce::String t;
        juce::Colour c = col::dim;

        if (zip.busy)
        {
            t = "Inpakken... " + juce::String (juce::roundToInt (zip.progress * 100.0f)) + "%";
            c = col::accent;
        }
        else if (zip.error.isNotEmpty())
        {
            t = zip.error;
            c = col::red;
        }
        else if (zip.path.isNotEmpty())
        {
            const juce::File f (zip.path);
            t = f.getFileName() + "  (" + juce::File::descriptionOfSizeInBytes (f.getSize()) + ")";
            c = col::green;
        }
        else
        {
            t = "Nog geen zip.";
        }

        g.setColour (c);
        g.setFont (font (12.5f));
        g.drawFittedText (t, zipInfoArea, juce::Justification::centredLeft, 1);

        if (zip.busy)
        {
            auto bar = zipInfoArea.toFloat().removeFromBottom (3.0f);
            g.setColour (col::border);
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (col::accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * zip.progress), 1.5f);
        }
    }

    paintProgress (g);

    g.setColour (col::border);
    g.drawHorizontalLine (footerArea.getY() - 1, (float) footerArea.getX(), (float) footerArea.getRight());
}

void SoloRenderAudioProcessorEditor::paintCardTitle (juce::Graphics& g, juce::Rectangle<int> card, const juce::String& title,
                                                     const juce::String& extra)
{
    if (card.isEmpty())
        return;

    auto r = card.reduced (16, 0).withTop (card.getY() + 10).withHeight (22);
    g.setColour (col::text);
    g.setFont (font (15.0f, true));
    g.drawText (title, r, juce::Justification::centredLeft);

    if (extra.isNotEmpty())
    {
        g.setColour (col::dim);
        g.setFont (font (12.0f));
        g.drawText (extra, r.withTrimmedLeft ((int) juce::GlyphArrangement::getStringWidth (font (15.0f, true), title) + 10),
                    juce::Justification::centredLeft);
    }
}

void SoloRenderAudioProcessorEditor::paintHeader (juce::Graphics& g)
{
    auto r = headerArea;

    auto logo = r.removeFromLeft (30).toFloat().withSizeKeepingCentre (22.0f, 22.0f);
    g.setColour (col::accent);
    g.fillRoundedRectangle (logo.removeFromTop (6.0f), 3.0f);
    logo.removeFromTop (2.0f);
    g.setColour (col::accent.withAlpha (0.65f));
    g.fillRoundedRectangle (logo.removeFromTop (6.0f).withTrimmedRight (6.0f), 3.0f);
    logo.removeFromTop (2.0f);
    g.setColour (col::accent.withAlpha (0.35f));
    g.fillRoundedRectangle (logo.removeFromTop (6.0f).withTrimmedRight (11.0f), 3.0f);

    r.removeFromLeft (8);
    auto titleArea = r.removeFromLeft (300);
    g.setColour (col::text);
    g.setFont (font (21.0f, true));
    g.drawText ("SoloRender", titleArea.removeFromTop (r.getHeight() / 2 + 4), juce::Justification::bottomLeft);
    g.setColour (col::dim);
    g.setFont (font (11.0f));
    g.drawText ("STEMS ZOALS ZE IN DE MIX KLINKEN", titleArea, juce::Justification::topLeft);

    auto right = r.removeFromRight (420);
    paintStatusPill (g, right.removeFromRight (200).toFloat().withSizeKeepingCentre (200.0f, 28.0f));

    // Verbinding met FL
    right.removeFromRight (12);
    const bool ok = status.scriptConnected;
    const auto dotArea = right.removeFromRight (180);
    g.setColour (ok ? col::green : col::faint);
    g.fillEllipse ((float) dotArea.getX(), (float) dotArea.getCentreY() - 4.0f, 8.0f, 8.0f);
    g.setColour (ok ? col::dim : col::faint);
    g.setFont (font (12.0f));
    g.drawText (ok ? "FL verbonden" : "FL-script niet verbonden", dotArea.withTrimmedLeft (14), juce::Justification::centredLeft);
}

void SoloRenderAudioProcessorEditor::paintStatusPill (juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::String text;
    juce::Colour c;
    bool blink = false;
    const bool capture = status.mode == SoloRenderAudioProcessor::captureMode;

    if (status.errorText.isNotEmpty())                    { text = "SHEET-FOUT";        c = col::red; }
    else if (status.listening > 0)                        { text = "LUISTEREN " + juce::String (status.listening); c = col::accent; }
    else if (capture && status.recording)                 { text = "OPNAME";            c = col::red; blink = true; }
    else if (capture && status.allDone)                   { text = "KLAAR";             c = col::green; }
    else if (capture && status.rendering)                 { text = status.renderInVst ? "RENDER LOOPT" : "KLAAR VOOR EXPORT"; c = col::accent; }
    else if (capture && status.armed)                     { text = "KLAAR VOOR EXPORT"; c = col::accent; }
    else if (capture)                                     { text = "STANDBY";           c = col::faint; }
    else if (status.mode == 2)                            { text = "UIT";               c = col::faint; }
    else                                                  { text = status.audible ? "KLINKT" : "STIL";
                                                            c = status.audible ? col::green : col::amber; }

    const float textW = juce::GlyphArrangement::getStringWidth (font (12.0f, true), text);
    auto pill = area.withLeft (area.getRight() - (textW + 34.0f));

    g.setColour (c.withAlpha (0.14f));
    g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
    g.setColour (c.withAlpha (0.55f));
    g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);

    const float alpha = blink ? 0.45f + 0.55f * (0.5f + 0.5f * std::sin (pulse * 2.0f)) : 1.0f;
    g.setColour (c.withAlpha (alpha));
    g.fillEllipse (pill.getX() + 11.0f, pill.getCentreY() - 4.0f, 8.0f, 8.0f);

    g.setColour (c);
    g.setFont (font (12.0f, true));
    g.drawText (text, pill.withTrimmedLeft (25.0f).withTrimmedRight (9.0f), juce::Justification::centredLeft);
}

void SoloRenderAudioProcessorEditor::paintProgress (juce::Graphics& g)
{
    const bool capture = status.mode == SoloRenderAudioProcessor::captureMode;
    const int n = status.passNames.size();
    const bool hasMessage = message.isNotEmpty() && juce::Time::currentTimeMillis() < messageUntil;

    auto head = headlineArea;
    juce::String title, sub;
    juce::Colour titleColour = col::text;
    const bool running = capture && status.armed && ! status.allDone && n > 0;

    if (status.errorText.isNotEmpty())
    {
        title = "De sheet heeft een fout";
        sub = status.errorText;
        titleColour = col::red;
    }
    else if (status.listening > 0)
    {
        title = "Luisteren: insert " + juce::String (status.listening);
        sub = "Solo in FL. Klik nog eens op de knop om te stoppen.";
    }
    else if (capture && status.allDone)
    {
        title = n == 1 ? juce::String ("De stem staat klaar") : "Alle " + juce::String (n) + " stems staan klaar";
        sub = "Maak een zip of open de stems map.";
        titleColour = col::green;
    }
    else if (running && status.recording)
    {
        title = "Opnemen:  " + status.passName;
        sub = juce::String (status.recordedSeconds, 1) + " s   -   stap " + juce::String (status.activeIndex + 1)
              + " van " + juce::String (n) + (status.renderInVst ? "   -   FL speelt het nummer af" : "");
    }
    else if (running && status.rendering && status.renderInVst)
    {
        title = "Volgende:  " + status.passName;
        sub = "Stap " + juce::String (status.activeIndex + 1) + " van " + juce::String (n) + "   -   start vanzelf";
    }
    else if (running && status.turbo)
    {
        title = "Turbo:  " + status.passName;
        sub = "Stap " + juce::String (status.activeIndex + 1) + " van " + juce::String (n)
              + "   -   FL exporteert vanzelf, raak FL even niet aan";
    }
    else if (running)
    {
        title = "Exporteer nu:  " + status.passName;
        sub = "Stap " + juce::String (status.activeIndex + 1) + " van " + juce::String (n)
              + "   -   in FL: File > Export > WAV  (Cmd+R)";
    }
    else
    {
        title = "Kies je inserts en klik op Start";
        sub = status.renderInVst ? "In VST: de plugin speelt alles zelf af, jij hoeft niets in FL te doen."
                                 : (SoloRenderAudioProcessor::turboAvailable()
                                        ? "Turbo: FL exporteert elke stem zelf, veel sneller dan realtime."
                                        : "Via Export: per stem File > Export > WAV in FL (sneller).");
    }

    g.setColour (titleColour);
    g.setFont (font (19.0f, true));
    g.drawFittedText (title, head.removeFromTop (26), juce::Justification::centredLeft, 1);
    g.setColour (col::dim);
    g.setFont (font (13.0f));
    g.drawFittedText (sub, head.removeFromTop (20), juce::Justification::centredLeft, 1);

    auto bar = progressBarArea;

    if (n > 0 && capture)
    {
        auto labels = bar.removeFromBottom (16);
        const float gap = n > 24 ? 2.0f : 5.0f;
        const float segW = ((float) bar.getWidth() - gap * (float) (n - 1)) / (float) n;
        const float segH = 16.0f;
        const float y = (float) bar.getCentreY() - segH * 0.5f;

        for (int i = 0; i < n; ++i)
        {
            const auto seg = juce::Rectangle<float> ((float) bar.getX() + (float) i * (segW + gap), y, segW, segH);
            const bool done = status.allDone || i < status.activeIndex;
            const bool active = ! status.allDone && i == status.activeIndex && status.armed;
            const bool dry = i < (int) status.passDry.size() && status.passDry[(size_t) i];

            if (done)
            {
                g.setColour (col::green.withAlpha (0.85f));
                g.fillRoundedRectangle (seg, 4.0f);
            }
            else if (active)
            {
                const auto c = status.recording ? col::red : col::accent;
                const float a = 0.25f + 0.35f * (0.5f + 0.5f * std::sin (pulse * (status.recording ? 2.5f : 1.2f)));
                g.setColour (c.withAlpha (a));
                g.fillRoundedRectangle (seg, 4.0f);
                g.setColour (c);
                g.drawRoundedRectangle (seg.reduced (0.75f), 4.0f, 1.5f);
            }
            else
            {
                g.setColour (col::cardHi);
                g.fillRoundedRectangle (seg, 4.0f);
                g.setColour (dry ? col::amber.withAlpha (0.6f) : col::border);
                g.drawRoundedRectangle (seg.reduced (0.5f), 4.0f, 1.0f);
            }

            if (segW >= 14.0f)
            {
                g.setColour (active ? col::text : (done ? col::green : (dry ? col::amber : col::faint)));
                g.setFont (font (11.0f, active));
                g.drawText (shortName (status.passNames[i]),
                            juce::Rectangle<float> (seg.getX() - 4.0f, (float) labels.getY(), segW + 8.0f, 16.0f),
                            juce::Justification::centred);
            }
        }
    }

    auto noteArea = progressCard.reduced (16, 0).removeFromBottom (30);
    juce::String note = hasMessage ? message : (capture ? status.note : juce::String());
    juce::Colour noteColour = hasMessage ? messageColour : col::dim;

    if (! hasMessage && (note.startsWithIgnoreCase ("Kon ") || note.startsWithIgnoreCase ("Render onderbroken")))
        noteColour = col::red;
    else if (! hasMessage && note.startsWithIgnoreCase ("Afspelen genegeerd"))
        noteColour = col::amber;

    if (note.isNotEmpty())
    {
        g.setColour (noteColour);
        g.setFont (font (12.5f));
        g.drawFittedText (note, noteArea, juce::Justification::centredLeft, 1);
    }
}

void SoloRenderAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16, 12);

    headerArea = area.removeFromTop (48);
    area.removeFromTop (10);

    footerArea = area.removeFromBottom (38);
    {
        auto f = footerArea.withTrimmedTop (8);
        modeLabel.setBounds (f.removeFromLeft (46));
        modeBox.setBounds (f.removeFromLeft (170).reduced (0, 1));
        f.removeFromLeft (16);
        recordButton.setBounds (f.removeFromLeft (110));
        advancedButton.setBounds (f.removeFromRight (130).reduced (0, 1));
        f.removeFromRight (10);
        tailBox.setBounds (f.removeFromRight (juce::jmin (120, juce::jmax (90, f.getWidth() / 3))).reduced (0, 1));
        f.removeFromRight (8);
        formatBox.setBounds (f.removeFromRight (juce::jmin (200, juce::jmax (120, f.getWidth() - 8))).reduced (0, 1));
    }
    area.removeFromBottom (10);

    advancedCard = {};

    if (advancedVisible)
    {
        advancedCard = area.removeFromBottom (advancedHeight - 10);
        area.removeFromBottom (10);
        auto a = advancedCard.reduced (14, 12);
        auto buttons = a.removeFromBottom (30);
        applyButton.setBounds (buttons.removeFromLeft (170));
        buttons.removeFromLeft (8);
        reloadButton.setBounds (buttons.removeFromLeft (96));
        diagLabel.setBounds (buttons.withTrimmedLeft (10));
        a.removeFromBottom (8);
        sheetEditor.setBounds (a);
    }

    // Links: inserts. Rechts: renderen, voortgang, delen.
    const int leftW = juce::jlimit (360, 520, (int) ((float) area.getWidth() * 0.47f));
    insertsCard = area.removeFromLeft (leftW);
    area.removeFromLeft (12);

    {
        auto c = insertsCard.reduced (14, 0);
        auto top = c.withTop (insertsCard.getY() + 8).withHeight (26);
        noneButton.setBounds (top.removeFromRight (62));
        top.removeFromRight (6);
        allButton.setBounds (top.removeFromRight (62));
        top.removeFromRight (10);
        showAllToggle.setBounds (top.removeFromRight (110));

        auto body = insertsCard.reduced (8, 0).withTrimmedTop (60).withTrimmedBottom (8);
        noListArea = {};

        linkButton.setVisible (! status.scriptConnected);

        if (! status.scriptConnected)
        {
            noListArea = body.removeFromBottom (58).reduced (6, 4);
            linkButton.setBounds (noListArea.withTrimmedLeft (noListArea.getWidth() - 146).reduced (6, 12));
            body.removeFromBottom (4);
        }

        listViewport.setBounds (body);
        listContent.setSize (body.getWidth() - (rows.size() * rowHeight > body.getHeight() ? 10 : 0),
                             rows.size() * rowHeight);

        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, i * rowHeight, listContent.getWidth(), rowHeight);
    }

    renderCard = area.removeFromTop (198);
    groupToggle.setBounds (renderCard.reduced (16, 0).withTop (renderCard.getY() + 10).withHeight (22).removeFromRight (196));
    {
        auto r = renderCard.reduced (16, 0).withTrimmedTop (40).withTrimmedBottom (14);
        auto row1 = r.removeFromTop (30);
        deleteBatchButton.setBounds (row1.removeFromRight (56));
        row1.removeFromRight (6);
        saveBatchButton.setBounds (row1.removeFromRight (116));
        row1.removeFromRight (6);
        batchBox.setBounds (row1);

        r.removeFromTop (10);
        auto row2 = r.removeFromTop (30);
        inVstButton.setBounds (row2.removeFromLeft (row2.getWidth() / 2 - 3));
        row2.removeFromLeft (6);
        exportButton.setBounds (row2);

        r.removeFromTop (12);
        auto row3 = r.removeFromTop (60);
        auto toggles = row3.removeFromLeft (150);
        mixToggle.setBounds (toggles.removeFromTop (20));
        sumToggle.setBounds (toggles.removeFromTop (20));
        sidechainToggle.setBounds (toggles);
        row3 = row3.withSizeKeepingCentre (row3.getWidth(), 40);
        startButton.setBounds (row3.withTrimmedLeft (8));
    }
    area.removeFromTop (12);

    shareCard = area.removeFromBottom (162);
    {
        auto r = shareCard.reduced (16, 0).withTrimmedTop (40).withTrimmedBottom (12);
        auto row1 = r.removeFromTop (30);
        zipButton.setBounds (row1.removeFromLeft (110));
        folderButton.setBounds (row1.removeFromRight (110));
        row1.removeFromLeft (12);
        row1.removeFromRight (8);
        zipInfoArea = row1;

        r.removeFromTop (10);
        auto row2 = r.removeFromTop (30);
        mailButton.setBounds (row2.removeFromRight (100));
        row2.removeFromRight (8);
        weTransferButton.setBounds (row2.removeFromRight (110));
        row2.removeFromRight (8);
        emailButton.setBounds (row2);

        r.removeFromTop (10);
        chooseFolderButton.setBounds (r.removeFromTop (30));
    }
    area.removeFromBottom (12);

    progressCard = area;
    {
        auto pr = progressCard.reduced (16, 14);
        headlineArea = pr.removeFromTop (48);
        pr.removeFromTop (8);
        progressBarArea = pr.removeFromTop (40);
    }
}

//==============================================================================
void SoloRenderAudioProcessorEditor::timerCallback()
{
    pulse += 0.12f;

    const bool wasConnected = status.scriptConnected;
    status = proc.getStatus();
    zip = proc.getZipState();

    if (status.scriptConnected != wasConnected)
    {
        rowsSignature.clear();
        resized();
    }

    rebuildRows();

    const auto all = proc.getTracks();

    for (auto* row : rows)
        for (const auto& t : all)
            if (t.index == row->getTrack())
            {
                row->refresh (t, status);
                break;
            }

    inVstButton.setToggleState (status.renderInVst, juce::dontSendNotification);
    exportButton.setToggleState (! status.renderInVst, juce::dontSendNotification);
    {
        const bool sum = proc.getSumToMix();
        sumToggle.setToggleState (sum, juce::dontSendNotification);
        // Optellen heeft de referentie-mix nodig: dan staat "+ hele mix" vast aan.
        mixToggle.setToggleState (sum || proc.getWithMix(), juce::dontSendNotification);
        mixToggle.setEnabled (! sum && ! status.rendering);
        sumToggle.setEnabled (! status.rendering && ! status.summing);
        groupToggle.setToggleState (proc.getGroupSimilar(), juce::dontSendNotification);
        groupToggle.setEnabled (! status.rendering);
        sidechainToggle.setToggleState (proc.getNoSidechain(), juce::dontSendNotification);
        sidechainToggle.setEnabled (! status.rendering && proc.canDetectSidechain());
    }

    const bool busy = status.rendering || status.listening > 0;
    startButton.setButtonText (busy ? "Stop" : (status.renderInVst || SoloRenderAudioProcessor::turboAvailable() ? "Start render" : "Start (export)"));
    startButton.setColour (juce::TextButton::buttonColourId, busy ? col::red : col::accent);
    inVstButton.setEnabled (! status.rendering);
    exportButton.setEnabled (! status.rendering);
    zipButton.setEnabled (! zip.busy && ! status.recording && ! status.summing);
    mailButton.setEnabled (! zip.busy && zip.path.isNotEmpty());
    weTransferButton.setEnabled (! zip.busy && ! status.recording && ! status.summing);
    chooseFolderButton.setEnabled (! status.rendering && ! zip.busy && ! status.summing);
    formatBox.setEnabled (! status.rendering && ! status.summing);
    tailBox.setEnabled (! status.rendering);
    {
        const auto target = proc.getStemsFolder().getFullPathName();
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        chooseFolderButton.setButtonText ("Exportmap:  " + (target.startsWith (home) ? "~" + target.substring (home.length()) : target)
                                          + "   (klik om te wijzigen)");
    }
    chooseFolderButton.setTooltip ("Kies in welke map de stems komen. Nu: " + proc.getStemsFolder().getFullPathName()
                                   + " (de stems komen in een submap per project, bijv. 'puma - congo stems').");
    {
        const auto email = proc.getEmail();
        emailButton.setButtonText (email.isNotEmpty() ? "Aan: " + email : juce::String ("E-mailadres instellen..."));
        emailButton.setColour (juce::TextButton::textColourOffId, email.isNotEmpty() ? col::text : col::dim);
    }

    const auto fromDisk = proc.getSheetText();

    if (! editorDirty && fromDisk != lastLoadedText)
    {
        lastLoadedText = fromDisk;
        sheetEditor.setText (fromDisk, false);
    }

    if (advancedVisible)
    {
        juce::String d;
        d << "takes " << (int) status.takesStarted << "  |  laatste " << juce::String (status.lastTakeSeconds, 1)
          << " s  x" << juce::String (status.lastTakeSpeed, 1) << "  |  poort " << proc.getBridgePort();
        diagLabel.setText (d, juce::dontSendNotification);
    }

    repaint();
}

void SoloRenderAudioProcessorEditor::startOrStop()
{
    if (status.rendering || status.listening > 0)
    {
        proc.stopRender();
        proc.listen (0);
        return;
    }

    juce::String error;

    if (! proc.startRender (error))
    {
        showMessage (error, col::red);
        return;
    }

    message.clear();
    editorDirty = false;
    lastLoadedText = proc.getSheetText();
    sheetEditor.setText (lastLoadedText, false);
}

void SoloRenderAudioProcessorEditor::showMessage (const juce::String& text, juce::Colour colour)
{
    message = text;
    messageColour = colour;
    messageUntil = juce::Time::currentTimeMillis() + 8000;
    repaint();
}

void SoloRenderAudioProcessorEditor::setAdvancedVisible (bool shouldShow)
{
    if (advancedVisible == shouldShow)
        return;

    advancedVisible = shouldShow;
    advancedButton.setToggleState (shouldShow, juce::dontSendNotification);
    advancedButton.setButtonText (shouldShow ? "Verberg sheet" : "Geavanceerd");

    for (auto* c : std::initializer_list<juce::Component*> { &sheetEditor, &applyButton, &reloadButton, &diagLabel })
        c->setVisible (shouldShow);

    setResizeLimits (820, baseHeight + (shouldShow ? advancedHeight : 0), 1600, baseHeight + advancedHeight + 500);
    setSize (getWidth(), juce::jmax (baseHeight, getHeight() + (shouldShow ? advancedHeight : -advancedHeight)));
    resized();
}

void SoloRenderAudioProcessorEditor::saveSheet()
{
    juce::String error;

    if (! proc.applySheetText (sheetEditor.getText(), error))
    {
        showMessage (error, col::red);
        return;
    }

    editorDirty = false;
    lastLoadedText = sheetEditor.getText();
    showMessage ("Sheet opgeslagen.", col::green);
}

void SoloRenderAudioProcessorEditor::reloadSheet()
{
    proc.reloadSheet (true);
    lastLoadedText = proc.getSheetText();
    sheetEditor.setText (lastLoadedText, false);
    editorDirty = false;
}

void SoloRenderAudioProcessorEditor::openStemsFolder()
{
    auto folder = proc.getCurrentTakeFolder();

    if (! folder.isDirectory())
        folder = proc.getStemsFolder();

    folder.createDirectory();
    folder.startAsProcess();   // opent de map zelf (revealToUser selecteert hem alleen)
}

void SoloRenderAudioProcessorEditor::chooseStemsFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Kies de map voor je stems", proc.getStemsFolder());
    juce::Component::SafePointer<SoloRenderAudioProcessorEditor> safeThis (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safeThis] (const juce::FileChooser& fc)
                          {
                              if (safeThis == nullptr || fc.getResult() == juce::File())
                                  return;

                              const auto folder = fc.getResult();

                              if (! folder.isDirectory() || ! folder.hasWriteAccess())
                              {
                                  safeThis->showMessage ("In die map kan SoloRender niet schrijven. Kies een andere.", col::red);
                                  return;
                              }

                              safeThis->proc.setStemsFolder (folder);
                              safeThis->showMessage ("Stems gaan voortaan naar: " + folder.getFullPathName()
                                                     + "  (per project een eigen map)", col::green);
                          });
}

void SoloRenderAudioProcessorEditor::askText (const juce::String& title, const juce::String& messageText,
                                              const juce::String& initial,
                                              std::function<void (const juce::String&)> onOk)
{
    auto* window = new juce::AlertWindow (title, messageText, juce::MessageBoxIconType::NoIcon, nullptr);
    // Geen eigen LookAndFeel: het venster kan langer leven dan de editor.
    window->addTextEditor ("text", initial);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Annuleer", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->setAlwaysOnTop (true);

    if (auto* editor = window->getTextEditor ("text"))
    {
        editor->setFont (font (15.0f));
        editor->selectAll();
    }

    juce::Component::SafePointer<SoloRenderAudioProcessorEditor> safeThis (this);
    juce::Component::SafePointer<juce::AlertWindow> safeWindow (window);

    window->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, safeWindow, onOk] (int result)
    {
        if (result != 1 || safeThis == nullptr || safeWindow == nullptr)
            return;

        onOk (safeWindow->getTextEditorContents ("text"));
    }), true);

    if (auto* editor = window->getTextEditor ("text"))
        editor->grabKeyboardFocus();
}

void SoloRenderAudioProcessorEditor::linkWithFl()
{
    // Weten we waar FL's Hardware-map is? Dan meteen installeren.
    if (proc.getKnownFlHardwareFolder() != juce::File())
    {
        juce::String msg;
        const bool ok = proc.installFlScript ({}, msg);
        showMessage (msg, ok ? col::green : col::red);
        return;
    }

    // Anders: laat de gebruiker zijn FL user data folder kiezen (FL: Options > File settings).
    chooser = std::make_unique<juce::FileChooser> (
        "Kies je FL Studio user data folder (zie FL: Options > File settings)",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Image-Line"));

    juce::Component::SafePointer<SoloRenderAudioProcessorEditor> safeThis (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safeThis] (const juce::FileChooser& fc)
                          {
                              if (safeThis == nullptr || fc.getResult() == juce::File())
                                  return;

                              juce::String msg;
                              const bool ok = safeThis->proc.installFlScript (fc.getResult(), msg);
                              safeThis->showMessage (msg, ok ? col::green : col::red);
                          });
}

//==============================================================================
void SoloRenderAudioProcessorEditor::setupTooltips()
{
    // Inserts
    showAllToggle.setTooltip ("Toon ook lege inserts (waar geen geluid op binnenkomt). Standaard zie je alleen de inserts die je project gebruikt.");
    allButton.setTooltip ("Vink alle zichtbare inserts aan: ze krijgen allemaal een eigen stem.");
    noneButton.setTooltip ("Vink alle inserts uit.");

    // Renderen
    batchBox.setTooltip ("Laad een bewaarde selectie: welke inserts aan staan, welke DRY zijn, en hun namen. "
                         "Inserts die nog 'Insert 3' heten krijgen de bewaarde naam (eigen namen blijven staan).");
    saveBatchButton.setTooltip ("Bewaar de aangevinkte inserts, hun FX/DRY-keuze en hun namen onder een naam "
                                "(bijv. per artiest). Later heb je ze met een klik terug.");
    formatBox.setTooltip ("Formaat van de stems. 'Zoals FL' = precies wat FL maakt. Een andere samplerate of "
                          "bitdiepte wordt na de render omgezet (hoogwaardig, met dither bij 16-bit).");
    tailBox.setTooltip ("Bij renderen in de VST: zoveel seconden na het einde doorgaan, zodat galm en delay "
                        "uitklinken. Bij Turbo regelt FL de staart zelf (Tail: Leave remainder).");
    deleteBatchButton.setTooltip ("Verwijder de gekozen batch uit de lijst. Je stems blijven gewoon staan.");
    inVstButton.setTooltip ("SoloRender speelt het nummer zelf af en neemt elke stem automatisch op. Je hoeft niets in FL te doen. "
                            "Per stem duurt het zo lang als het nummer.");
    if (SoloRenderAudioProcessor::turboAvailable())
    {
        exportButton.setButtonText ("Turbo (export)");
        exportButton.setTooltip ("Veel sneller dan realtime: SoloRender laat FL zelf elke stem exporteren (File > Export > Wave file) "
                                 "en vult de vensters voor je in. Raak FL tijdens het renderen niet aan. Lukt het een keer niet, "
                                 "dan kun je verder met Cmd+R per stem.");
    }
    else
    {
        exportButton.setTooltip ("Sneller dan realtime: je doet per stem zelf File > Export > WAV in FL. SoloRender zet steeds de juiste insert klaar.");
    }
    mixToggle.setTooltip ("Rendert aan het eind ook de hele mix als referentie ('Mix - referentie'). Handig voor wie de stems krijgt.");
    sumToggle.setTooltip ("Past de stems na de render zo aan dat ze samen precies je mix vormen, ook met een compressor of limiter op de master. "
                          "Je originele stems blijven bewaard in de map '_origineel'. Het FL-script moet verbonden zijn.");
    groupToggle.setTooltip ("Inserts met dezelfde naam en een ander nummer (Lead 1, Lead 2, ADL1, ADL2) worden samen een stem: "
                            "'Lead', 'ADL'. Minder stems, dus sneller renderen. Standaardnamen zoals 'Insert 5' en DRY-inserts "
                            "blijven los. Een oranje label in de lijst laat zien welke inserts samen gaan.");
    startButton.setTooltip ("Start het renderen van alle aangevinkte inserts. Tijdens het renderen wordt dit de Stop-knop.");

    // Delen
    zipButton.setTooltip ("Pak alle stems van de laatste render in een .zip, klaar om te versturen. De zip komt naast de map met stems.");
    emailButton.setTooltip ("Het e-mailadres waar de stems heen gaan. Klik om het in te stellen of te wijzigen.");
    mailButton.setTooltip ("Opent een nieuwe e-mail in Mail met de zip als bijlage. Je controleert en verstuurt hem zelf.");
    folderButton.setTooltip ("Open de map met je stems in Finder.");
    weTransferButton.setTooltip ("Maakt een verse zip van je stems, opent wetransfer.com en laat de zip in Finder zien. Sleep hem erin en klik op Verzenden. (WeTransfer laat plugins niet zelf uploaden.)");
    linkButton.setTooltip ("Zet het FL-script op de goede plek, zodat SoloRender met FL kan praten. Herstart daarna FL een keer (Cmd+Q).");

    // Onderbalk
    modeBox.setTooltip ("Hoe deze SoloRender werkt. Op de Master hoort 'Capture (master)': dat gaat vanzelf. "
                        "De andere modi zijn voor een SoloRender op losse inserts (oude manier).");
    recordButton.setTooltip ("Staat aan als SoloRender klaarstaat om op te nemen. Gaat vanzelf aan als je op Start drukt.");
    advancedButton.setTooltip ("Toon de technische instellingen: de render-instructies en de verbinding met FL. Normaal heb je dit niet nodig.");

    // Geavanceerd
    sheetEditor.setTooltip ("De render-instructies als tekst. Alleen voor gevorderden: de knoppen hierboven maken dit voor je.");
    applyButton.setTooltip ("Sla de aangepaste instructies op en gebruik ze meteen.");
    reloadButton.setTooltip ("Lees de instructies opnieuw van schijf. Je wijzigingen hier gaan dan verloren.");
    diagLabel.setTooltip ("Verbindingsinfo met FL (poort en tellers). Handig als er iets niet werkt.");
}
