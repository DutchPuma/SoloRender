# Demo

`solorender-1.0.0-demo.mp4` — 42 seconden, 1280×720, laat de editor en de belofte zien:
elke stem apart, en samen tellen ze op tot de mix.

De audio in deze demo is **synthetisch** (drie gegenereerde lagen), niet je eigen muziek:
de demo is reproduceerbaar en bevat geen materiaal van derden. De beelden zijn een echte
screenshot van de plugin-editor.

## Zelf opnemen met je eigen project (aanrader voor de release)

Deze versie is een startpunt; een demo met FL Studio erin overtuigt meer. Opname-recept:

1. Open je project, zet de stems zoals in `QUICKSTART.txt`.
2. Start een schermopname van alleen het FL-venster
   (`Cmd+Shift+5` → *Venster vastleggen*), 90 seconden is genoeg.
3. Doe in beeld: plugin op de master zetten → *Mix-stems sjabloon* → `each:` aanpassen →
   *File → Export → WAV* → status **Klaar** → de stems-map openen.
4. Monteer en comprimeer naar de release:

```bash
ffmpeg -i opname.mov -vf "scale=1280:-2,fps=30" -c:v libx264 -crf 20 \
       -pix_fmt yuv420p -c:a aac -b:a 160k demo/solorender-1.0.0-demo.mp4
```

Zet daarna dezelfde bestandsnaam in `docs/release-notes-1.0.0.md`, of hang het bestand
aan de GitHub-release.
