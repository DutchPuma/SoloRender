#include <thread>
#include <chrono>
// Nagebootste FL-mixer: draait de échte SoloRender-plugincode zoals FL hem bij een export
// aanroept, zonder FL Studio.
//
//   spoor 1 (220 Hz) ─┐
//                     ├─ drumbus (verzadiging: tanh) ─┐
//   spoor 2 (440 Hz) ─┘                               ├─ Master ── SoloRender (Capture)
//   spoor 3 (880 Hz) ─────────────────────────────────┘
//
// Elk spoor heeft SoloRender als laatste insert (Solo gate). De sheet is "each: 1-3 +mix"
// met "auto: next". We doen vier "exports" (offline, sneller dan realtime) en controleren:
//   - vier wav-bestanden met de goede namen,
//   - per stem alleen dat ene spoor te horen,
//   - de drumbus-verzadiging zit in de stems van spoor 1 en 2 (dat kan FL's Split mixer
//     tracks níet), en niet in spoor 3,
//   - de sheet is na elke export vanzelf doorgeschoven en eindigt op "Klaar".

#include "../Source/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;

void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FOUT", what.toRawUTF8());

    if (! ok)
        ++failures;
}

struct FakePlayHead : juce::AudioPlayHead
{
    bool playing = false;
    juce::int64 samples = 0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setTimeInSamples (samples);
        return info;
    }
};

void setParam (SoloRenderAudioProcessor& p, const char* id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

void pump (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

double goertzel (const float* x, int n, double freq, double sr)
{
    const double k = 2.0 * std::cos (2.0 * juce::MathConstants<double>::pi * freq / sr);
    double s1 = 0.0, s2 = 0.0;

    for (int i = 0; i < n; ++i)
    {
        const double s = x[i] + k * s1 - s2;
        s2 = s1;
        s1 = s;
    }

    return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) / n;
}

struct Analysis
{
    bool ok = false;
    double seconds = 0.0, peak = 0.0, a220 = 0.0, a440 = 0.0, a880 = 0.0;
};

Analysis analyse (const juce::File& file)
{
    Analysis a;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return a;

    const int n = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buf ((int) reader->numChannels, n);
    reader->read (&buf, 0, n, 0, true, true);

    // Het midden: zonder de 8 ms in- en uitfade van de gate.
    const int start = n / 4, len = n / 2;
    const auto* x = buf.getReadPointer (0) + start;

    a.ok = n > 0;
    a.seconds = n / reader->sampleRate;
    a.peak = buf.getMagnitude (0, start, len);
    a.a220 = goertzel (x, len, 220.0, reader->sampleRate);
    a.a440 = goertzel (x, len, 440.0, reader->sampleRate);
    a.a880 = goertzel (x, len, 880.0, reader->sampleRate);
    return a;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    constexpr double sr = 48000.0;
    constexpr int block = 512;
    constexpr float amp = 0.3f;

    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("solorender-zelftest");
    tmp.deleteRecursively();
    tmp.createDirectory();
    const auto sheetFile = tmp.getChildFile ("sheet.txt");
    sheetFile.replaceWithText ("A: 1\n");   // wordt door Start overschreven

    SoloRenderAudioProcessor track1, track2, track3, master;
    SoloRenderAudioProcessor* all[] = { &track1, &track2, &track3, &master };
    FakePlayHead head;

    const auto stemsDir = master.getStemsFolder().getChildFile ("_zelftest");
    stemsDir.deleteRecursively();

    for (auto* p : all)
    {
        // Alle instances op dezelfde (tijdelijke) sheet, zoals FL ze uit het project laadt.
        auto state = p->apvts.copyState();
        state.setProperty ("sheetPath", sheetFile.getFullPathName(), nullptr);
        juce::MemoryBlock mb;
        juce::MemoryOutputStream out (mb, false);
        state.writeToStream (out);
        out.flush();
        p->setStateInformation (mb.getData(), (int) mb.getSize());

        p->setPlayHead (&head);
        p->setNonRealtime (true);   // FL's File > Export rendert offline
        p->prepareToPlay (sr, block);
    }

    setParam (track1, "track", 1.0f);
    setParam (track2, "track", 2.0f);
    setParam (track3, "track", 3.0f);
    for (auto* p : { &track1, &track2, &track3 })
        setParam (*p, "mode", 0.0f);                       // Solo gate

    setParam (master, "track", 0.0f);
    pump (300);

    // De 1-klik-start, zoals de knop "Start mix-stems" hem aanroept.
    juce::String startError;
    expect (master.startMixStems ("1-3", true, startError, "_zelftest"), "Start mix-stems met inserts 1-3: " + startError);
    expect (master.getStatus().mode == SoloRenderAudioProcessor::captureMode, "Start zet de master op Capture");
    master.setRenderInVst (false);   // deze test doet File > Export na (snel), niet renderen in de VST

    auto soloInsert = [&] { return (int) std::lround (master.apvts.getRawParameterValue ("soloinsert")->load()); };

    pump (400);

    juce::AudioBuffer<float> b1 (2, block), b2 (2, block), b3 (2, block), mix (2, block);
    juce::MidiBuffer midi;
    double phase1 = 0.0, phase2 = 0.0, phase3 = 0.0;
    const double twoPi = juce::MathConstants<double>::twoPi;

    auto render = [&] (int numBlocks, bool playing)
    {
        head.playing = playing;

        for (int b = 0; b < numBlocks; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const float s1 = amp * (float) std::sin (phase1);
                const float s2 = amp * (float) std::sin (phase2);
                const float s3 = amp * (float) std::sin (phase3);
                phase1 += twoPi * 220.0 / sr;
                phase2 += twoPi * 440.0 / sr;
                phase3 += twoPi * 880.0 / sr;

                for (int ch = 0; ch < 2; ++ch)
                {
                    b1.setSample (ch, i, s1);
                    b2.setSample (ch, i, s2);
                    b3.setSample (ch, i, s3);
                }
            }

            track1.processBlock (b1, midi);
            track2.processBlock (b2, midi);
            track3.processBlock (b3, midi);

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    const float bus = 0.7f * std::tanh (2.0f * (b1.getSample (ch, i) + b2.getSample (ch, i)));
                    mix.setSample (ch, i, bus + b3.getSample (ch, i));
                }

            master.processBlock (mix, midi);
            head.samples += block;
        }
    };

    const int passBlocks = (int) (1.5 * sr / block);

    // Gewoon afspelen (realtime) mag op de Master niets opnemen en de volgorde niet verschuiven.
    for (auto* p : { &track1, &track2, &track3, &master })
        p->setNonRealtime (false);
    head.samples = 0;
    // Echt realtime: na elk blok even wachten, zoals een host die gewoon afspeelt.
    for (int b = 0; b < passBlocks; ++b)
    {
        render (1, true);
        std::this_thread::sleep_for (std::chrono::microseconds ((int) (1.0e6 * block / sr)));
    }
    render ((int) (0.5 * sr / block), false);   // stilstand: take sluit na ~0,3 s
    pump (600);
    expect (soloInsert() == 1, "realtime afspelen schuift niet door (solo insert = " + juce::String (soloInsert()) + ")");
    expect (master.getStatus().note.contains ("genegeerd"), "realtime afspelen wordt genegeerd: " + master.getStatus().note);
    expect (! stemsDir.getChildFile ("01 Track 1.wav").existsAsFile(), "afspeel-opname is weggegooid");
    for (auto* p : { &track1, &track2, &track3, &master })
        p->setNonRealtime (true);

    for (int pass = 1; pass <= 4; ++pass)
    {
        expect (soloInsert() == (pass <= 3 ? pass : 0),
                "pass " + juce::String (pass) + ": 'Solo insert' voor het FL-script = " + juce::String (soloInsert()));
        head.samples = 0;
        // Oneven passes zoals FL Studio: 'spelen', NIET offline, maar sneller dan realtime.
        // Even passes zoals een host met echte offline render, zonder 'spelen'.
        const bool flStyle = (pass % 2 == 1);
        for (auto* p : { &track1, &track2, &track3, &master })
            p->setNonRealtime (! flStyle);
        if (flStyle)
        {
            // FL-achtig: af en toe een blok zonder 'spelen' midden in de export.
            for (int played = 0; played < passBlocks;)
            {
                const int n = juce::jmin (9, passBlocks - played);
                render (n, true);
                played += n;
                if (played < passBlocks)
                    render (1, false);
            }
        }
        else
        {
            render (passBlocks, false);
        }
        for (auto* p : { &track1, &track2, &track3, &master })
            p->setNonRealtime (false);         // export klaar: terug naar realtime

        if (pass == 3)
        {
            // Zoals FL Studio na een export: audio stoppen en opnieuw voorbereiden,
            // zonder nog een blok 'niet spelen' te sturen.
            master.releaseResources();
            master.prepareToPlay (sr, block);
        }
        else
        {
            render ((int) (0.5 * sr / block), false);
        }
        pump (500);                   // timers: bestand dicht, sheet door naar de volgende
        const auto note = master.getStatus().note;
        std::printf ("pass %d: %s\n", pass, note.toRawUTF8());

        if (pass < 4)
            expect (note.contains (juce::String::formatted ("0%d ", pass)), "status noemt het bestand van pass " + juce::String (pass));
    }

    const auto expectStem = [&] (const juce::String& name, int which, bool viaBus)
    {
        const auto file = stemsDir.getChildFile (name);
        expect (file.existsAsFile(), name + " bestaat");

        const auto a = analyse (file);

        if (! a.ok)
            return a;

        // 1,5 s export + wat de host tussendoor/na afloop stuurt (max ~0,3 s staart + FL-gaten).
        expect (a.seconds > 1.45 && a.seconds < 2.1, name + ": lengte " + juce::String (a.seconds, 2) + " s");

        const double amps[] = { a.a220, a.a440, a.a880 };
        const double main = amps[which];

        for (int i = 0; i < 3; ++i)
            if (i != which)
                expect (amps[i] < main * 0.02, name + ": geen ander spoor te horen ("
                                                   + juce::String (amps[i] / main * 100.0, 2) + "%)");

        const double busPeak = 0.7 * std::tanh (2.0 * amp);
        const double wanted = viaBus ? busPeak : amp;
        expect (std::abs (a.peak - wanted) < 0.02,
                name + ": piek " + juce::String (a.peak, 3) + ", verwacht " + juce::String (wanted, 3)
                     + (viaBus ? " (met de drumbus-verzadiging)" : " (zonder bus)"));
        return a;
    };

    expectStem ("01 Track 1.wav", 0, true);
    expectStem ("02 Track 2.wav", 1, true);
    expectStem ("03 Track 3.wav", 2, false);

    const auto mixFile = stemsDir.getChildFile ("04 Mix - referentie.wav");
    expect (mixFile.existsAsFile(), "04 Mix - referentie.wav bestaat");
    const auto m = analyse (mixFile);
    expect (m.ok && m.a220 > 0.05 && m.a440 > 0.05 && m.a880 > 0.05, "mix bevat alle drie de sporen");

    const auto sheetAfter = sheetFile.loadFileAsString();
    expect (sheetAfter.contains ("active: 4"), "sheet is doorgeschoven tot pass 4");
    expect (master.getStatus().note.startsWith ("Klaar"), "status zegt Klaar");
    expect (soloInsert() == 0, "na afloop staat 'Solo insert' op 0 (script haalt solo eraf)");

    juce::Array<juce::File> files;
    stemsDir.findChildFiles (files, juce::File::findFiles, false, "*.wav");
    expect (files.size() == 4, "precies 4 wav-bestanden (" + juce::String (files.size()) + ")");

    for (auto* p : all)
        p->releaseResources();

    if (failures == 0)
    {
        stemsDir.deleteRecursively();
        tmp.deleteRecursively();
    }
    else
    {
        std::printf ("\nStems bewaard in %s\n", stemsDir.getFullPathName().toRawUTF8());
    }

    std::printf ("\nNagebootste export: %d fout(en)\n", failures);
    return failures == 0 ? 0 : 1;
}
