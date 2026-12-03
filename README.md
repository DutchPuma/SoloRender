# SoloRender — solo-render VST3 voor FL Studio

[**Download en uitleg: dutchpuma.github.io/SoloRender →**](https://dutchpuma.github.io/SoloRender/)

**Download (nu gratis):** [SoloRender 1.0.4 voor macOS](https://github.com/DutchPuma/SoloRender/releases/tag/v1.0.4) — VST3 + AU, universeel. Geen account of sleutel nodig.

**Versie 1.0.4** · universeel (arm64 + x86_64), macOS 11+ · pluginval **strictness 10** groen voor VST3 én AU ·
[changelog](CHANGELOG.md) · [demo (42 s)](demo/solorender-1.0.0-demo.mp4)

## In twee minuten in FL Studio

```bash
unzip SoloRender-1.0.4-macOS.zip && cd SoloRender-1.0.4-macOS && bash install.sh
```

1. **Options → Manage plugins → Find more plugins** (VST3-map aanzetten).
2. SoloRender **als laatste** in de insert van elk spoor dat een stem wordt;
   één op de **Master**, Mode **Capture (master)**.
3. Per instance **Mixer track** = spoilernummer, **Record stems** aan.
4. **Geavanceerd** → sheet: `each: 2-12 !7 +mix` → **Opslaan & toepassen**.
5. **File → Export → WAV**, door tot de status **Klaar** zegt.
6. De stems staan in `~/Documents/SoloRender/stems/Mix stems/`.

Eén plugin die je op elke mixer track (insert **of** bus) zet. Alle instances lezen dezelfde
instructie-sheet, dus je zegt één keer welke sporen mee mogen doen en de rest zwijgt — geen
geklik in solo/mute-knoppen meer.

Voorbeeld dat je vroeg — *"spoor 1 niet, 4 niet, de rest tot 10 wel"*:

```
active: A
A: 1-10 !1 !4
```

Dat is spoor `2-3, 5-10`. Zet je `Record stems` aan op die instances en druk je op play, dan
schrijft elke track zijn eigen 24-bit WAV-stem weg. Of je laat de gate zijn werk doen en
exporteert met FL zelf.

## De editor

![SoloRender editor](docs/editor.png)

- **Inserts** — vink aan welke inserts meegaan; **Alle tonen / Alles / Niets** filtert de lijst.
  Dubbelklik op een naam om te hernoemen; **Groepeer gelijke namen** maakt van Lead 1 en Lead 2
  één stem (minder stems, sneller renderen).
- **Batch** — kies of bewaar een set inserts (`batches.txt`), zodat je volgende nummer één klik is.
- **In VST (auto)** — de plugin speelt zelf af en neemt elke stem op; **Turbo (export)** laat FL
  exporteren en schuift per pass door.
- **+ hele mix** — rendert de mix als referentie mee. **Optellen tot mix** controleert of de stems
  samen precies de mix zijn.
- **Delen** — **Zip maken**, **Stems map**, **WeTransfer** of **Mail**.
- **Modus** — Solo gate, Mute gate of Off; **Opnemen** zet de stemrecorder aan.
- **Geavanceerd** — de sheet-editor en de paden.

## Mix-stems: elk spoor zoals het in je mix klinkt

FL Studio's *Split mixer tracks* geeft elk spoor met alleen zijn eigen inserts. Alles wat
erna komt ontbreekt: de drumbus, de reverb-send, de glue-compressor op de master. Daardoor
klinken trackouts anders dan je mix. Met SoloRender krijg je elk spoor zoals het in je mix
klinkt, door alle bussen, sends en (als je wilt) de master heen.

Hoe het werkt: bij elke export klinkt maar één spoor, en een SoloRender op de Master neemt
op wat daar aankomt. Na de export schuift de sheet vanzelf door naar het volgende spoor.

1. Zet SoloRender **als laatste** in de insert-chain van elk spoor dat een stem moet worden,
   Mode **Solo gate**, **Mixer track** = het nummer van dat spoor.
   Niet op bussen of send-returns: die moeten altijd blijven klinken.
2. Zet één SoloRender op de **Master**, Mode **Capture (master)**, **Record stems** aan.
   - Als laatste op de master: stems mét je master-effecten (limiter inbegrepen).
   - Vóór je limiter: stems zonder de limiter, wel met bussen en sends. Dat willen de
     meeste mix-engineers.
3. Klik **Geavanceerd**, pas de regel `each:` aan (bijv. `each: 2-12 !7 +mix`) en druk op
   **Opslaan & toepassen**.
4. Doe **File → Export → WAV**. Na de export staat de plugin op het volgende spoor; doe de
   export opnieuw, tot de status "Klaar" zegt.

De stems komen in `~/Documents/SoloRender/stems/Mix stems/`, genummerd en met de naam van
het spoor uit FL (als FL die doorgeeft): `01 Kick.wav`, `02 Snare.wav`, … en met `+mix`
als laatste `.. Mix - referentie.wav`, zodat de ontvanger kan controleren of alles klopt.

De sheet daarvoor:

```
active: 1
auto: next          # na elke opname op de master door naar de volgende pass
take: Mix stems     # mapnaam
each: 2-12 !7 +mix  # één pass per spoor (2 t/m 12 behalve 7), plus de hele mix
```

Eerlijke grenzen:

- **Sidechain**: zwijgt de kick, dan duikt de 808 niet meer weg. De 808-stem klinkt dan
  zonder ducking. Wil je dat wel, neem de kick dan mee in de pass van de 808
  (gewone pass, bijv. `808: 3 5`) of render die zonder SoloRender op de kick.
- **Master-compressie** reageert op wat er klinkt. Een stem die alleen door de master-
  compressor gaat, wordt anders samengedrukt dan in de volle mix. Zet SoloRender daarom
  vóór je master-compressor en limiter als de stems straks opnieuw gemixt worden.
- Eén export per spoor: bij twaalf sporen twaalf keer exporteren. Het doorschuiven gaat
  vanzelf, het klikken op Export nog niet.

## Stems mét effecten in één export

De snelste manier om alle stems mét je effecten te krijgen:

1. Zet SoloRender **als laatste** in de insert-chain van elke track die je wilt (na Auto-Tune,
   EQ, reverb, …) en geef elke instance zijn eigen **Mixer track**-nummer.
2. Zet **Record stems** aan op die instances.
3. Doe in FL gewoon **File → Export → WAV** (de normale mix, geen *Split mixer tracks* nodig).

Tijdens die export rendert FL sneller dan realtime. SoloRender merkt dat (FL meldt de plugin
dat hij *offline* rendert), opent zijn wav meteen en **wacht** op de schrijver in plaats van
audio weg te gooien. Eén export levert zo je mix én alle stems in
`~/Documents/SoloRender/stems/<take>/track-005.wav`, mét effecten.

Ziet de plugin na een export toch "frames gemist", dan heeft FL hem niet als offline-render
aangesproken; neem dan op met gewoon afspelen (realtime) of gebruik de gate + *Split mixer
tracks*.

## Wat het wel en niet kan (belangrijk)

Een VST kan **niet**:

- de render/export van FL Studio starten, en
- andere mixer tracks solo of mute zetten — de host geeft een plugin geen toegang tot de mixer.

Daarom werkt SoloRender anders, en dat is precies wat het wel kan:

1. **Gate in de insert** — het kanaal waar de plugin op zit wordt digitaal stil (8 ms ramp,
   klikvrij) tenzij jouw spoilernummer in de actieve pass staat. FL's eigen export
   (`File > Export`, eventueel met *Split mixer tracks*) levert dan meteen de solo-stems.
2. **Eigen stem-recorder** — elke instance neemt tijdens het afspelen zijn eigen input op als
   WAV, in `~/Documents/SoloRender/stems/<take>/track-005.wav`. Eén playthrough = alle
   geselecteerde stems, zonder export-dialoog.

## Versie

De versie staat op één plek: de `project(...VERSION...)`-regel in `CMakeLists.txt`. Elke commit
hoogt de patch met 0.0.1 op; de pre-commit hook (`.githooks/pre-commit` → `scripts/version.sh --bump`)
zet de README, `QUICKSTART.txt` en `docs/index.html` meteen gelijk en staget ze. `scripts/make_release.sh`
leest de versie uit `CMakeLists.txt`, dus je hoeft nergens anders meer aan te komen.

Werk je alleen tekst in dezelfde release bij (zoals de site), dan sla je de bump over met
`SKIP_VERSION_BUMP=1 git commit ...`. De hook laat de versie dan staan.

Eenmalig aanzetten na een clone:

```bash
git config core.hooksPath .githooks
```

Zelf een versie zetten, of alleen controleren of alles gelijk staat:

```bash
./scripts/version.sh --set 1.1.0
./scripts/version.sh
```

Een commit zonder ophogen (bijvoorbeeld voor deze tooling zelf, of een merge):
`SKIP_VERSION_BUMP=1 git commit -m "..."`. De hook slaat ook vanzelf over als er alleen
versiebestanden in de commit zitten, zodat een handmatige bump niet dubbel telt.

`CHANGELOG.md` en `docs/release-notes-<versie>.md` horen bij een release en blijven staan zoals
ze zijn: dat is geschiedenis, geen versienummer.

## Bouwen (macOS)

Vereist: macOS, Xcode Command Line Tools en CMake.

```bash
xcode-select --install          # als je dit nog niet hebt
brew install cmake              # of https://cmake.org/download/

bash scripts/build_macos.sh
```

Het script configureert CMake, downloadt JUCE 8.0.15 (eenmalig, paar minuten), bouwt een
universele VST3 (arm64 + x86_64), draait de tests en zet de plugin in
`~/Library/Audio/Plug-Ins/VST3/SoloRender.vst3`.

Daarna in FL Studio: **Options → Manage plugins → Find more plugins**, VST3-map aanvinken /
rescan. De plugin heet **SoloRender** (categorie Tools).

## Gebruik in FL Studio

1. Zet SoloRender **onderaan** de insert-chain van elke track die je wilt meenemen (na je eigen
   effecten), of op een bus.
2. Zet **Mixer track** op het spoilernummer van die track (0 = uit / altijd doorlatend).
   Elk spoilernummer maar één keer gebruiken.
3. **Sheet** bewerken via **Geavanceerd** en op **Opslaan & toepassen** klikken. Alle instances lezen het
   bestand binnen ~50 ms opnieuw, dus je hoeft maar één editor open te hebben.
4. **Mode**:
   - `Solo gate` — alleen sporen uit de actieve pass klinken.
   - `Mute gate` — sporen uit de actieve pass zwijgen.
   - `Off` — altijd doorlaten (wel opnemen).
5. **Stems opnemen**: `Record stems` aan op de instances die je wilt hebben, play vanaf het
   begin, stoppen. De WAV's staan in de map van de `take` (knop **Stems folder** opent hem).
6. **Of exporteren met FL**: gate aan laten, `File > Export > WAV`, en voor losse bestanden per
   track *Split mixer tracks* aanzetten.

## De sheet

Bestand: `~/Documents/SoloRender/sheet.txt` (wordt bij de eerste start aangemaakt).

```
# commentaar
active: A            # welke pass nu geldt (naam of 1-based nummer)
take: drums-A        # mapnaam voor de stems (standaard: naam van de actieve pass)

A: 1-10 !1 !4        # 2, 3, 5 t/m 10
B: 2-3, 5-10         # komma's of spaties, beide goed
C: all !2 !7         # alles behalve 2 en 7
D: none              # leeg
```

- `5-10` = bereik, `!4` = uitsluiten, `all` = alle sporen, `none` = geen.
- Een regel zonder `naam:` heet automatisch `Pass 1`, `Pass 2`, …
- **Laatste match wint**: `1-5 !3 3` bevat 3 dus wél.
- Zit er een fout in de sheet (bijv. `5-x`), dan blijft de plugin **open** (geen onbedoelde
  stilte) en zie je de fout met regelnummer in de editor.

Passes zijn meteen je render-rondes: `active: A` → export, `active: B` → export. De mapnaam
volgt de `take`, dus een take opnieuw renderen overschrijft netjes de vorige.

## Beperkingen en aandachtspunten

- **Export (offline)**: sinds de offline-fix wacht de recorder tijdens FL's export in plaats van
  frames weg te gooien (getest met 5× de buffergrootte in één keer: 0 gemist). Bij gewoon
  afspelen (realtime) mag de audio-thread nooit wachten; als je schijf dan te traag is, toont
  de UI "frames gemist".
- **Sends/bussen**: `Split mixer tracks` rendert elke mixer track met zijn eigen inserts. Wil je
  ook een bus-stem, zet dan een instance op de bus met het bus-spoilernummer en neem dat
  nummer op in de sheet.
- **Staart/tail**: de opname stopt op het moment dat de transport stopt; FX-tails na de stop
  zitten er niet in.
- **Eén instance per spoilernummer** — twee instances met hetzelfde nummer schrijven naar
  hetzelfde WAV-bestand.
- 24-bit PCM, sample rate volgt de host. Bestanden worden pas geldig afgesloten als de
  transport stopt (tussentijds is de header nog leeg).
- JUCE toont een splash screen in de editor tenzij je een JUCE-licentie hebt; de define staat
  uitgecommentarieerd in `CMakeLists.txt`.

## Projectstructuur

```
CMakeLists.txt              build (VST3 + AU + Standalone) en de core-tests
Source/Core/SoloSheet.*     sheet-parser en track-resolver (geen JUCE)
Source/Core/SilenceGate.h   klikvrije 1.0/0.0 gain
Source/Core/WavRecorder.*   24-bit WAV-recorder met lock-free ringbuffer (geen JUCE)
Source/PluginProcessor.*    parameters, sheet-watching, gating, opname
Source/PluginEditor.*       UI: track, mode, record, sheet-editor, status
tests/core_tests.cpp        tests voor parser, gate en WAV-writer
scripts/build_macos.sh      bouwen op macOS + plugin installeren
scripts/test_core.sh        core-tests bouwen met alleen g++
```

De core is bewust JUCE-vrij, zodat parser/gate/recorder zonder DAW getest kunnen worden:

```bash
bash scripts/test_core.sh
```
