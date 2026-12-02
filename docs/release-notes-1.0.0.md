# SoloRender 1.0.0 — macOS

Stems die klinken zoals je mix. SoloRender neemt per spoor op wat er op de Master aankomt,
dus door je bussen, sends en master-effecten heen — wat FL's *Split mixer tracks* niet doet.

## Download

`SoloRender-1.0.0-macOS.zip` bevat:

- `SoloRender.vst3` — universeel (arm64 + x86_64), macOS 11+
- `SoloRender.component` — de AU-versie
- `install.sh` — zet beide in je pluginmappen en het FL-script klaar
- `QUICKSTART.txt` — de twee-minutenversie
- `fl-script/` — het FL-script, voor als je het handmatig wilt installeren
- `SHA256SUMS`

## In twee minuten in FL Studio

```bash
unzip SoloRender-1.0.0-macOS.zip && cd SoloRender-1.0.0-macOS && bash install.sh
```

1. **Options → Manage plugins → Find more plugins** (VST3-map aan).
2. SoloRender **als laatste** in de insert van elk spoor dat een stem wordt;
   één op de **Master** met *Capture (master)*.
3. Per instance **Mixer track** = spoilernummer, **Record stems** aan.
4. **Geavanceerd** → sheet: `each: 2-12 !7 +mix` → **Opslaan & toepassen**.
5. **File → Export → WAV**, door tot de status **Klaar** zegt.
6. De stems staan in `~/Documents/SoloRender/stems/Mix stems/`.

## Kwaliteit

- pluginval **1.0.4, strictness 10, GUI-tests aan**: **SUCCESS** voor VST3 én AU.
- `ctest`: core-tests (parser, gate, WAV-writer) en een nagebootste FL-export
  (drie sporen, bus met verzadiging, master-capture, vier passes) slagen.
- Universele binary, gecontroleerd met `file`.

## Demo

`demo/solorender-1.0.0-demo.mp4` — 45 seconden, de editor en de belofte in beeld.
Zie `demo/README.md` voor hoe je dezelfde demo met je eigen project opneemt.

## Eerlijke grenzen

- **Niet genotariseerd**: de plugin is ad-hoc getekend. macOS kan bij de eerste start
  waarschuwen → *Systeeminstellingen → Privacy en beveiliging → Toch openen*.
  Notariseren kan pas met een Apple Developer ID; de scripts liggen klaar in de repo.
- **JUCE-splash**: zonder JUCE-licentie toont de editor het JUCE-splashscreen.
- **Sidechain**: een 808 die door de kick wordt weggeduwd, klinkt in zijn eigen stem
  zonder die ducking.
- **Master-compressie** reageert op wat er klinkt: zet SoloRender vóór je limiter als de
  stems opnieuw gemixt worden.
- **Eén instance per spoilernummer**; FX-tails na de stop zitten niet in de opname.
