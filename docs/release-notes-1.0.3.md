# SoloRender 1.0.3 — macOS

Stems die klinken zoals je mix. SoloRender neemt per spoor op wat er op de Master aankomt,
dus door je bussen, sends en master-effecten heen — wat FL's *Split mixer tracks* niet doet.

## Download

`SoloRender-1.0.3-macOS.zip` bevat:

- `SoloRender.vst3` — universeel (arm64 + x86_64), macOS 11+
- `SoloRender.component` — de AU-versie
- `install.sh` — zet beide in je pluginmappen en het FL-script klaar
- `QUICKSTART.txt` — de twee-minutenversie
- `fl-script/` — het FL-script, voor als je het handmatig wilt installeren
- `SHA256SUMS`

sha256 van de zip: `c16f16f380eb3933bfd19fe7a5a7c9acf54b7fb3afd67fb8c68a31c7ff59148a`

## Nieuw in 1.0.3

- **Optellen tot mix**: het verschil tussen de mix-referentie en de som van de stems wordt per
  sample over de stems verdeeld, zodat ze samen weer precies de mix zijn.
- **WAV-formaat**: 24-bit of 32-bit float zoals FL, 24-bit op 44,1 / 48 / 96 kHz, of 16-bit
  44,1 kHz voor cd. Omzetten met windowed-sinc en dither.
- **Naklinktijd**: 0, 2, 5 of 10 seconden FX-staart na de stop.
- **Tijdselectie**: alleen de selectie in de playlist renderen (FL 20.7+).
- **Stille stems** worden na de render gemeld, met de naam erbij.
- **Sidechain-detectie** in de insertlijst (oranje) en **Sidechain uit** tijdens een stem.
- **Routing per insert** onder de naam: audio en sidechain, beide richtingen op.
- **Batches** houden per artiest dezelfde vaste namen.

## In twee minuten in FL Studio

```bash
unzip SoloRender-1.0.3-macOS.zip && cd SoloRender-1.0.3-macOS && bash install.sh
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
- pluginval **1.0.4, strictness 10, GUI-tests aan**: **SUCCESS** voor VST3 én AU.
- Universele binary, gecontroleerd met `file`.

## Demo

`demo/solorender-1.0.0-demo.mp4` — 45 seconden, de editor en de belofte in beeld.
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
