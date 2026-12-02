#!/bin/bash
# Bouwt SoloRender (VST3/AU), draait de tests en installeert de plugin.
# Het log komt in build.log naast dit bestand.
cd "$(dirname "$0")" || exit 1
bash scripts/build_macos.sh 2>&1 | tee build.log
code=${PIPESTATUS[0]}
echo "BUILD-EINDE $code" | tee -a build.log
