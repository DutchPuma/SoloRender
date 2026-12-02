#!/bin/bash
# Zet het SoloRender-script op de plek waar FL Studio het zoekt:
# <FL-gebruikersmap>/FL Studio/Settings/Hardware/SoloRender/device_SoloRender.py
#
# De FL-gebruikersmap staat in FL onder Options > File settings > User data folder.
# Staat die niet op de standaardplek, geef hem dan mee:
#   ./"Installeer FL-script.command" "/pad/naar/je/user data folder"
cd "$(dirname "$0")" || exit 1

roots=()
[ -n "$1" ] && roots+=("$1")
roots+=("$HOME/Documents/Image-Line" "/Volumes/ssd/fl opnames")

installed=0
for root in "${roots[@]}"; do
    [ -d "$root" ] || continue
    # Bestaande Settings/Hardware-map zoeken; anders de standaardindeling aanmaken.
    hw=$(find "$root" -maxdepth 4 -type d -path "*Settings/Hardware" 2>/dev/null | head -1)
    [ -z "$hw" ] && hw="$root/FL Studio/Settings/Hardware"
    mkdir -p "$hw/SoloRender" && cp "fl-script/device_SoloRender.py" "$hw/SoloRender/" || continue
    echo "Geinstalleerd in: $hw/SoloRender"
    installed=$((installed + 1))
done

if [ "$installed" -eq 0 ]; then
    echo "Geen FL-gebruikersmap gevonden. Geef hem mee als argument (zie bovenaan dit bestand)."
    echo "INSTALL-EINDE 1"
    exit 1
fi

echo
echo "Nu in FL Studio: Options > MIDI settings > klik 'Update MIDI scripts', kies een invoer"
echo "(bijv. IAC Driver Bus 1), zet Controller type op 'SoloRender Mix-stems (user)' en"
echo "vink Enable aan."
echo "INSTALL-EINDE 0"
