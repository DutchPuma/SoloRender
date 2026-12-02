# Het FL-script installeren (eenmalig, 2 minuten)

1. Dubbelklik **Installeer FL-script.command** in de map van SoloRender.
2. Heb je geen MIDI-keyboard aangesloten? Zet dan de virtuele MIDI-poort van je Mac aan:
   open **Audio MIDI-configuratie** → menu **Venster → Toon MIDI-studio** → dubbelklik
   **IAC-driver** → vink **Apparaat is online** aan.
3. In FL Studio: **Options → MIDI settings**. Kies in de lijst **Input** een poort
   (bijv. *IAC-driver Bus 1*), zet **Controller type** op **SoloRender Mix-stems (user)**
   en zet **Enable** aan.

In **View → Script output** zie je daarna "SoloRender Mix-stems: gevonden op de Master".

## Gebruik

1. Zet SoloRender op de **Master**, vóór je limiter (dan krijgen de stems wel je bussen en
   sends, maar niet de limiter) of als laatste (dan alles).
2. Typ bij **Stems van inserts** welke inserts je wilt, bijv. `2-9`, en klik
   **Start mix-stems**.
3. Doe **File → Export → WAV**. Na elke export zet het script de volgende insert op solo.
   Herhaal tot de status **Klaar** zegt.

De stems staan in `~/Documents/SoloRender/stems/Mix stems/`, met de namen van je inserts.
