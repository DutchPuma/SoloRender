#!/usr/bin/env bash
# pluginval op de gebouwde plugin: VST3 en AU, standaard strictness 10 met GUI-tests.
# Gebruik: bash scripts/pluginval.sh [strictness]
set -euo pipefail
cd "$(dirname "$0")/.."

LEVEL="${1:-10}"
PV_VERSION="v1.0.4"
DIR="${TMPDIR:-/tmp}/solorender-pluginval-${PV_VERSION}"
PV="$DIR/pluginval.app/Contents/MacOS/pluginval"

if [[ ! -x "$PV" ]]; then
    echo "==> pluginval ${PV_VERSION} ophalen..."
    mkdir -p "$DIR"
    curl -sSL "https://github.com/Tracktion/pluginval/releases/download/${PV_VERSION}/pluginval_macOS.zip" \
        -o "$DIR/pluginval.zip"
    unzip -oq "$DIR/pluginval.zip" -d "$DIR"
fi

find_artefact() { find build/SoloRender_artefacts -maxdepth 4 -name "$1" -print -quit; }

VST3="$(find_artefact SoloRender.vst3)"
AU="$(find_artefact SoloRender.component)"

if [[ -z "${VST3}" ]]; then
    echo "Geen VST3 gevonden in build/. Bouw eerst: bash scripts/build_macos.sh" >&2
    exit 1
fi

status=0
echo "==> pluginval strictness ${LEVEL}: VST3"
"$PV" --strictness-level "$LEVEL" --validate "$VST3" || status=1

if [[ -n "${AU}" ]]; then
    echo "==> pluginval strictness ${LEVEL}: AU"
    "$PV" --strictness-level "$LEVEL" --validate "$AU" || status=1
fi

exit "$status"
