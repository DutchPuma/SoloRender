# Changelog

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
