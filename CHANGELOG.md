# Changelog

## 1.0.4 — nieuwe look

- **Donker glas met oranje verloop**: kaarten met schaduw, glans en glow, en een rustiger
  achtergrond met korrel.
- **Avenir Next en Menlo** voor koppen, cijfers en labels; popupmenu's, tooltips en de
  status-pill in dezelfde stijl.
- **Achtergrond één keer tekenen** en daarna hergebruiken, zodat slepen soepel blijft.
- **Kop met routing en tracknummers** opnieuw getekend.

## 1.0.3 — optellen tot mix, WAV-formaat en tijdselectie

- **Optellen tot mix**: het verschil tussen de mix-referentie en de som van de stems wordt per
  sample over de stems verdeeld, zodat ze samen weer precies de mix zijn.
- **WAV-formaat kiezen**: 24-bit of 32-bit float zoals FL, 24-bit op 44,1 / 48 / 96 kHz, of
  16-bit 44,1 kHz voor cd. Omzetten met windowed-sinc en dither voor 16-bit.
- **Naklinktijd**: 0, 2, 5 of 10 seconden FX-staart na de stop.
- **Tijdselectie**: alleen de selectie in de playlist renderen (FL 20.7+).
- **Stille stems** worden na de render gemeld, met de naam erbij.
- **Sidechain-detectie** (oranje in de insertlijst) en **Sidechain uit** tijdens een stem:
  de routes gaan even uit en daarna precies terug.
- **Routing per insert** onder de naam: audio en sidechain, beide richtingen op.
- **Batches** houden per artiest dezelfde vaste namen.
- Tests uitgebreid naar 169 checks.

## 1.0.0 — eerste release

Eerste publieke versie van SoloRender: een VST3/AU voor FL Studio dat per spoor een
stem opneemt zoals die in de mix klinkt — door bussen, sends en (desgewenst) de master heen.

- **Mix stems**: één SoloRender per spoor (Solo gate) plus één op de Master (Capture).
  De sheet schuift na elke export door naar het volgende spoor, tot de status "Klaar" zegt.
- **Stems mét effecten in één export**: bij FL's offline render wacht de recorder op de
  schrijver in plaats van frames weg te gooien.
- **Sheet-taal**: `1-10 !1 !4`, `all`, `none`, `+mix`, passes A/B/C met `active:` en `take:`.
  Fouten in de sheet houden de plugin open (geen onbedoelde stilte) en tonen het regelnummer.
- **FL-script zit in de plugin** en wordt bij installatie/update zelf vernieuwd.
- **Sum-to-master-controle**: de stems tellen op tot de mix-referentie.
- Universele build (arm64 + x86_64), macOS 11+.
- Kwaliteitspoort: pluginval **strictness 10** slaagt voor VST3 én AU, GUI-tests inbegrepen.
