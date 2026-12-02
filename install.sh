#!/usr/bin/env bash
# SoloRender installeren: zet de plugin in de macOS-pluginmappen en het FL-script klaar.
# Gebruik: bash install.sh
set -euo pipefail
cd "$(dirname "$0")"

VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
FL_DIR="$HOME/Documents/Image-Line/FL Studio/Settings/Hardware/SoloRender"

install_bundle() {
    local src="$1" destdir="$2"
    [[ -d "$src" ]] || return 0
    local name
    name="$(basename "$src")"
    mkdir -p "$destdir"
    rm -rf "$destdir/$name"
    cp -R "$src" "$destdir/$name"
    # De zip is niet genotariseerd; haal de quarantine-vlag weg en teken ad-hoc,
    # zodat macOS de plugin niet blokkeert.
    xattr -dr com.apple.quarantine "$destdir/$name" >/dev/null 2>&1 || true
    codesign --force --deep --sign - "$destdir/$name" >/dev/null 2>&1 || true
    echo "  geinstalleerd: $destdir/$name"
}

echo "SoloRender installeren..."
install_bundle "SoloRender.vst3" "$VST3_DIR"
install_bundle "SoloRender.component" "$AU_DIR"

if [[ -f "fl-script/device_SoloRender.py" ]]; then
    mkdir -p "$FL_DIR"
    cp "fl-script/device_SoloRender.py" "$FL_DIR/device_SoloRender.py"
    echo "  FL-script:     $FL_DIR/device_SoloRender.py"
fi

cat <<'TXT'

Klaar. Nu in FL Studio:
  1. Options > Manage plugins > Find more plugins (VST3-map aanzetten).
  2. Zet SoloRender als laatste in de insert van elk spoor dat een stem wordt.
  3. Mixer track = spoilernummer, Mode = Solo gate, Record stems aan.
  4. File > Export > WAV.

Zie QUICKSTART.txt voor de twee-minutenversie.
TXT
