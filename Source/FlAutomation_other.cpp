// Turbo (FL's export automatisch starten) is er voorlopig alleen op de Mac.
#include "FlAutomation.h"

#if ! JUCE_MAC
#include <juce_gui_basics/juce_gui_basics.h>

namespace flauto
{
bool available() { return false; }
juce::String projectName() { return {}; }
void playDoneSound (bool) { juce::LookAndFeel::getDefaultLookAndFeel().playAlertSound(); }
bool pressMenu (const juce::StringArray&) { return false; }
int menuItemState (const juce::StringArray&) { return -1; }
juce::File savePanelFile() { return {}; }
bool savePanelOpen() { return false; }
bool prepareSavePanel (const juce::File&) { return false; }
int savePanelWindow() { return 0; }
int modalWindowNumber() { return 0; }
bool confirmSavePanel (juce::String&) { return false; }
bool cancelSavePanel (juce::String&) { return false; }
juce::Array<int> visibleWindows() { return {}; }
juce::String windowTitle (int) { return {}; }
bool windowSize (int, int&, int&) { return false; }
bool sendKey (int, int, const juce::String&) { return false; }
bool clickInWindow (int, float, float) { return false; }
juce::String describeWindows() { return {}; }
} // namespace flauto
#endif
