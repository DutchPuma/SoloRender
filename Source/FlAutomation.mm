#include "FlAutomation.h"

#import <AppKit/AppKit.h>

namespace
{
NSString* toNS (const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }
juce::String fromNS (NSString* s) { return s != nil ? juce::String::fromUTF8 ([s UTF8String]) : juce::String(); }

juce::String normalise (const juce::String& title)
{
    auto t = title.trim().toLowerCase();
    t = t.replace (juce::String::fromUTF8 ("\xe2\x80\xa6"), "");   // ellipsis
    while (t.endsWith ("."))
        t = t.dropLastCharacters (1);
    return t.trim();
}

NSMenuItem* findItem (NSMenu* menu, const juce::String& wanted)
{
    if (menu == nil)
        return nil;

    const auto w = normalise (wanted);

    for (NSMenuItem* item in [menu itemArray])
        if (normalise (fromNS ([item title])) == w)
            return item;

    // tweede kans: begint met (bijv. "Wave file" vs "Wave file (Cmd+R)")
    for (NSMenuItem* item in [menu itemArray])
        if (normalise (fromNS ([item title])).startsWith (w))
            return item;

    return nil;
}

NSWindow* windowWithNumber (int number)
{
    for (NSWindow* w in [NSApp windows])
        if ((int) [w windowNumber] == number)
            return w;

    return nil;
}
} // namespace

namespace flauto
{
bool available() { return NSApp != nil; }

static NSMenuItem* findMenuPath (const juce::StringArray& path)
{
    if (NSApp == nil || path.isEmpty())
        return nil;

    NSMenu* menu = [NSApp mainMenu];
    [menu update];
    NSMenuItem* item = nil;

    for (int i = 0; i < path.size(); ++i)
    {
        item = findItem (menu, path[i]);

        if (item == nil)
            return nil;

        if (i < path.size() - 1)
        {
            menu = [item submenu];

            if (menu == nil)
                return nil;

            [menu update];   // laat de app het menu vullen/bijwerken (en grijs/actief zetten)
        }
    }

    return item;
}

juce::String projectName()
{
    @try
    {
        // FL's hoofdvenster heet "<project>.flp - FL Studio 2025"
        for (NSWindow* w in [NSApp windows])
        {
            const auto title = fromNS ([w title]);
            const int at = title.indexOfIgnoreCase (".flp");

            if (at > 0)
                return title.substring (0, at).trim();
        }
    }
    @catch (NSException*) {}

    return {};
}

void playDoneSound (bool warning)
{
    @try
    {
        NSSound* s = [NSSound soundNamed: warning ? @"Basso" : @"Glass"];

        if (s != nil)
            [s play];
        else
            NSBeep();
    }
    @catch (NSException*) {}
}

int menuItemState (const juce::StringArray& path)
{
  @try
  {
    NSMenuItem* item = findMenuPath (path);

    if (item == nil)
        return -1;

    return [item isEnabled] ? 1 : 0;
  }
  @catch (NSException*) { return -1; }
}

bool pressMenu (const juce::StringArray& path)
{
  @try
  {
    NSMenuItem* item = findMenuPath (path);

    if (item == nil)
        return false;

    NSMenu* parent = [item menu];
    const NSInteger index = [parent indexOfItem: item];

    if (parent == nil || index < 0 || ! [item isEnabled])
        return false;

    [parent performActionForItemAtIndex: index];
    return true;
  }
  @catch (NSException*) { return false; }
}

static NSSavePanel* openSavePanel()
{
    for (NSWindow* w in [NSApp windows])
        if ([w isKindOfClass: [NSSavePanel class]] && [w isVisible])
            return (NSSavePanel*) w;

    return nil;
}

bool savePanelOpen() { return openSavePanel() != nil; }

bool prepareSavePanel (const juce::File& target)
{
    // Let op: het opslagvenster draait op nieuwe macOS-versies deels in een apart proces.
    // [panel ok:] gooit dan een exception (en dat liet FL crashen). Daarom alleen map en
    // naam zetten; bevestigen gaat met een gewone Enter-toets (zie sendKey).
    @try
    {
        NSSavePanel* panel = openSavePanel();

        if (panel == nil)
            return false;

        target.getParentDirectory().createDirectory();
        target.deleteFile();   // geen "Vervangen?"-vraag

        [panel setDirectoryURL: [NSURL fileURLWithPath: toNS (target.getParentDirectory().getFullPathName()) isDirectory: YES]];
        [panel setNameFieldStringValue: toNS (target.getFileName())];
        return true;
    }
    @catch (NSException*) { return false; }
}

/** FL's modale sessie van het opslagvenster beëindigen met `code`. Alleen als dat venster
    echt het modale venster is: anders zouden we een ander FL-venster dichtgooien. */
static bool endSavePanelModal (NSModalResponse code, juce::String& info)
{
    @try
    {
        NSSavePanel* panel = openSavePanel();

        if (panel == nil)
        {
            info = "geen opslagvenster";
            return false;
        }

        NSURL* url = [panel URL];
        NSWindow* modal = [NSApp modalWindow];
        info = "URL=" + (url != nil ? fromNS ([url path]) : juce::String ("(leeg)"))
             + " modal=" + juce::String (modal == panel ? "panel" : (modal == nil ? "geen" : "ander venster"));

        if (modal != nil && modal != panel)   // een ander FL-venster is modaal: niet aankomen
            return false;

        [NSApp stopModalWithCode: code];

        // stopModal werkt pas na het volgende event: stuur een leeg event om de lus wakker te maken.
        NSEvent* wake = [NSEvent otherEventWithType: NSEventTypeApplicationDefined
                                           location: NSZeroPoint
                                      modifierFlags: 0
                                          timestamp: 0
                                       windowNumber: 0
                                            context: nil
                                            subtype: 0
                                              data1: 0
                                              data2: 0];
        [NSApp postEvent: wake atStart: YES];
        return true;
    }
    @catch (NSException* e)
    {
        info << " exception: " << fromNS ([e reason]);
        return false;
    }
}

bool confirmSavePanel (juce::String& info) { return endSavePanelModal (NSModalResponseOK, info); }
bool cancelSavePanel (juce::String& info)  { return endSavePanelModal (NSModalResponseCancel, info); }

juce::File savePanelFile()
{
    @try
    {
        NSSavePanel* panel = openSavePanel();
        NSURL* url = panel != nil ? [panel URL] : nil;
        return url != nil ? juce::File (fromNS ([url path])) : juce::File();
    }
    @catch (NSException*) { return {}; }
}

int savePanelWindow()
{
    NSSavePanel* panel = openSavePanel();
    return panel != nil ? (int) [panel windowNumber] : 0;
}

int modalWindowNumber()
{
    @try
    {
        NSWindow* m = [NSApp modalWindow];

        if (m == nil || ! [m isVisible] || [m isKindOfClass: [NSSavePanel class]])
            return 0;

        // Het opslagvenster laat hulpvensters achter ("Save Panel Accessory View"): nooit daarheen.
        if (fromNS ([m title]).containsIgnoreCase ("Save Panel") || fromNS (NSStringFromClass ([m class])).containsIgnoreCase ("SavePanel"))
            return 0;

        return (int) [m windowNumber];
    }
    @catch (NSException*) { return 0; }
}

juce::Array<int> visibleWindows()
{
    juce::Array<int> result;

    for (NSWindow* w in [NSApp windows])
        if ([w isVisible])
            result.add ((int) [w windowNumber]);

    return result;
}

bool windowSize (int windowNumber, int& width, int& height)
{
    NSWindow* w = windowWithNumber (windowNumber);

    if (w == nil)
        return false;

    const NSRect content = [[w contentView] frame];
    width = (int) content.size.width;
    height = (int) content.size.height;
    return true;
}

juce::String windowTitle (int windowNumber)
{
    NSWindow* w = windowWithNumber (windowNumber);
    return w != nil ? fromNS ([w title]) : juce::String();
}

bool sendKey (int windowNumber, int keyCode, const juce::String& characters)
{
  @try
  {
    NSWindow* w = windowWithNumber (windowNumber);

    if (w == nil)
        return false;

    [w makeKeyAndOrderFront: nil];
    NSString* chars = toNS (characters);
    const NSTimeInterval now = [[NSProcessInfo processInfo] systemUptime];

    for (NSEventType type : { NSEventTypeKeyDown, NSEventTypeKeyUp })
    {
        NSEvent* e = [NSEvent keyEventWithType: type
                                      location: NSZeroPoint
                                 modifierFlags: 0
                                     timestamp: now
                                  windowNumber: [w windowNumber]
                                       context: nil
                                    characters: chars
                   charactersIgnoringModifiers: chars
                                     isARepeat: NO
                                       keyCode: (unsigned short) keyCode];
        [NSApp postEvent: e atStart: NO];
    }

    return true;
  }
  @catch (NSException*) { return false; }
}

bool clickInWindow (int windowNumber, float x, float y)
{
  @try
  {
    NSWindow* w = windowWithNumber (windowNumber);

    if (w == nil)
        return false;

    [w makeKeyAndOrderFront: nil];
    const NSRect content = [[w contentView] frame];
    const NSPoint p = NSMakePoint (x, content.size.height - y);   // AppKit telt van onderen
    const NSTimeInterval now = [[NSProcessInfo processInfo] systemUptime];

    for (NSEventType type : { NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp })
    {
        NSEvent* e = [NSEvent mouseEventWithType: type
                                        location: p
                                   modifierFlags: 0
                                       timestamp: now
                                    windowNumber: [w windowNumber]
                                         context: nil
                                     eventNumber: 0
                                      clickCount: 1
                                        pressure: 1.0f];
        [NSApp postEvent: e atStart: NO];
    }

    return true;
  }
  @catch (NSException*) { return false; }
}

juce::String describeWindows()
{
    juce::String s;

    for (NSWindow* w in [NSApp windows])
    {
        const NSRect f = [w frame];
        s << (int) [w windowNumber] << "  " << fromNS (NSStringFromClass ([w class]))
          << "  '" << fromNS ([w title]) << "'"
          << ([w isVisible] ? " zichtbaar" : " verborgen")
          << ([w isKeyWindow] ? " key" : "")
          << ([w isSheet] ? " sheet" : "")
          << "  " << (int) f.size.width << "x" << (int) f.size.height << "\n";
    }

    return s;
}
} // namespace flauto
