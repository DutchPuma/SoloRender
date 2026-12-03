# SoloRender 1.0.4 — macOS

Stems die klinken zoals je mix. SoloRender neemt per spoor op wat er op de Master aankomt,
dus door je bussen, sends en master-effecten heen — wat FL's *Split mixer tracks* niet doet.

## Download

`SoloRender-1.0.4-macOS.zip` bevat:

- `SoloRender.vst3` — universeel (arm64 + x86_64), macOS 11+
- `SoloRender.component` — de AU-versie
- `install.sh` — zet beide in je pluginmappen en het FL-script klaar
- `QUICKSTART.txt` — de twee-minutenversie
- `fl-script/` — het FL-script, voor als je het handmatig wilt installeren
- `SHA256SUMS`

sha256 van de zip: `19a52c377c1a7de028cb9abcd69b0a9b6ec9b576965fc339981433cc79c3ba82`

Deze versie is gratis: geen account, geen sleutel, geen checkout. De abonnementen voor
SoloRender én Vocal Rack gaan later open; deze build heeft geen licentiecode.

## Nieuw in 1.0.4

- **Donker glas met oranje verloop**: kaarten met schaduw, glans en glow, en een rustiger
  achtergrond met korrel.
- **Avenir Next en Menlo** voor koppen, cijfers en labels; popupmenu's, tooltips en de
  status-pill in dezelfde stijl.
- **Achtergrond één keer tekenen** en daarna hergebruiken, zodat slepen soepel blijft.
- **Kop met routing en tracknummers** opnieuw getekend.

## In twee minuten in FL Studio

```bash
unzip SoloRender-1.0.4-macOS.zip && cd SoloRender-1.0.4-macOS && bash install.sh
```

1. **Options → Manage plugins → Find more plugins** (VST3-map aan).
2. SoloRender **als laatste** in de insert van elk spoor dat een stem wordt;
   één op de **Master** met *Capture (master)*.
3. Per instance **Mixer track** = spoilernummer, **Record stems** aan.
4. **Geavanceerd** → sheet: `each: 2-12 !7 +mix` → **Opslaan & toepassen**.
5. **File → Export → WAV**, door tot de status **Klaar** zegt.
6. De stems staan in `~/Documents/SoloRender/stems/Mix stems/`.

## Kwaliteit

- `ctest`: 169 checks, 0 failures — parser, gate, WAV-writer en een nagebootste FL-export.
- pluginval **strictness 10, GUI-tests aan**: **SUCCESS** voor VST3 én AU.
- Universele binary, gecontroleerd met `file`.

## Demo

`docs/demo/solorender-demo.mp4` — de editor en de belofte in beeld.
Zie `demo/README.md` voor hoe je dezelfde demo met je eigen project opneemt.

## Eerlijke grenzen

- **Niet genotariseerd**: de plugin is ad-hoc getekend. macOS kan bij de eerste start
  waarschuwen → *Systeeminstellingen → Privacy en beveiliging → Toch openen*.
  Notariseren kan pas met een Apple Developer ID; de scripts liggen klaar in de repo.
- **JUCE-splash**: zonder JUCE-licentie toont de editor het JUCE-splashscreen.
- **Sidechain**: met *Sidechain uit* zet de plugin de sidechain-routes tijdens een stem even
  uit, maar het ducken door die sidechain zit dan niet in de stem.
- **Master-compressie** reageert op wat er klinkt: zet SoloRender vóór je limiter als de
  stems opnieuw gemixt worden.
- **Eén export per spoor**; FX-tails alleen in de opname als je *Staart* aanzet.
