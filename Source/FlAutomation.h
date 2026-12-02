#pragma once

#include <juce_core/juce_core.h>

/**
    Turbo: FL Studio's eigen export (sneller dan realtime) vanuit de plugin starten.

    De plugin draait binnen het FL-proces, dus hij kan FL's menubalk gebruiken
    (File > Export > Wave file...), het opslagvenster zelf invullen en in het
    render-venster op Start drukken. Er zijn geen extra rechten voor nodig: alles
    gebeurt binnen FL zelf, niet via een ander programma.

    Alleen op de Mac (FL gebruikt daar een gewone macOS-menubalk). Elders geeft
    available() false en blijft "Via Export" handmatig.

    Alles hier alleen op de message thread (= main thread op de Mac).
*/
namespace flauto
{
bool available();

/** Menu-item indrukken via een pad, bijv. {"File", "Export", "Wave file"}.
    Hoofdletters en "..." aan het eind tellen niet mee. */
bool pressMenu (const juce::StringArray& path);

/** Naam van het open FL-project zonder .flp (uit de venstertitel), leeg als onbekend. */
juce::String projectName();

/** Kort geluidje als een render klaar is (een ander geluid als er iets aandacht vraagt). */
void playDoneSound (bool warning);

/** Staat van een menu-item: -1 = niet gevonden, 0 = grijs (bijv. FL is nog bezig), 1 = te kiezen. */
int menuItemState (const juce::StringArray& path);

/** Is er nu een opslagvenster (NSSavePanel) open in FL? */
bool savePanelOpen();

/** Zet map + naam in het open opslagvenster (nog niet bevestigen). */
bool prepareSavePanel (const juce::File& target);

/** Bevestig het open opslagvenster (als "Save"). Werkt ook als het venster in een apart
    macOS-proces draait: we beëindigen FL's modale sessie met "OK". info = wat er gebeurde. */
bool confirmSavePanel (juce::String& info);

/** Het open opslagvenster sluiten als "Annuleer" (FL exporteert dan niets). */
bool cancelSavePanel (juce::String& info);

/** Het bestand dat het open opslagvenster nu zou opslaan (leeg = geen venster). */
juce::File savePanelFile();

/** Vensternummer van het open opslagvenster (0 = geen). Bevestigen: sendKey (nummer, 36, "\r"). */
int savePanelWindow();

/** Het venster waar FL nu modaal op wacht (bijv. het render-venster), 0 = geen.
    Nooit een opslagvenster of een van zijn hulpvensters. */
int modalWindowNumber();

/** Nummers van alle zichtbare vensters (om nieuwe vensters te herkennen). */
juce::Array<int> visibleWindows();

/** Grootte van een venster in punten (0x0 als onbekend). */
bool windowSize (int windowNumber, int& width, int& height);

/** Titel van een venster (leeg als onbekend). */
juce::String windowTitle (int windowNumber);

/** Stuur een toets naar een venster van FL. keyCode: macOS virtual key (36 = Return). */
bool sendKey (int windowNumber, int keyCode, const juce::String& characters);

/** Klik in een venster op (x, y) in vensterpunten vanaf linksboven. */
bool clickInWindow (int windowNumber, float x, float y);

/** Overzicht van alle vensters (klasse, titel, zichtbaar, key, grootte), voor het logboek. */
juce::String describeWindows();
} // namespace flauto
