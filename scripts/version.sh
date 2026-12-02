#!/usr/bin/env bash
# Eén bron voor de versie: de projectregel in CMakeLists.txt.
# Dit script zet de installer, de README en de landingspagina gelijk aan die versie.
#
#   ./scripts/version.sh              # alles gelijkzetten aan CMakeLists.txt
#   ./scripts/version.sh --bump       # patch + 0.0.1 en alles gelijkzetten
#   ./scripts/version.sh --set 0.2.0  # zelf een versie kiezen
#
# De pre-commit hook (.githooks/pre-commit) doet --bump bij elke commit.
# Een commit zonder bump: SKIP_VERSION_BUMP=1 git commit -m "..."
set -euo pipefail
cd "$(dirname "$0")/.."

CMAKE=CMakeLists.txt
# Alle plekken waar de versie in staat. De release-scripts lezen hem uit
# CMakeLists.txt; hier staan alleen de bestanden die hem zelf noemen.
# docs/release-notes-<versie>.md en CHANGELOG.md horen bij een release en
# worden met opzet niet meegenomen: dat is geschiedenis, geen versienummer.
FILES=(
    "$CMAKE"
    README.md
    QUICKSTART.txt
    docs/index.html
)

read_version() {
    sed -n 's/^project(SoloRender VERSION \([0-9][0-9.]*\).*/\1/p' "$CMAKE" | head -1
}

OLD="$(read_version)"
if [ -z "$OLD" ]; then
    echo "Geen versie gevonden in $CMAKE" >&2
    exit 1
fi

case "${1:-}" in
    "")
        NEW="$OLD"
        ;;
    --bump)
        IFS=. read -r MAJOR MINOR PATCH <<< "$OLD"
        NEW="$MAJOR.$MINOR.$((PATCH + 1))"
        ;;
    --set)
        NEW="${2:-}"
        if ! [[ "$NEW" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
            echo "Gebruik: $0 --set 1.2.3" >&2
            exit 1
        fi
        ;;
    *)
        echo "Gebruik: $0 [--bump | --set X.Y.Z]" >&2
        exit 1
        ;;
esac

if [ "$NEW" != "$OLD" ]; then
    for f in "${FILES[@]}"; do
        [ -f "$f" ] || continue
        OLD="$OLD" NEW="$NEW" perl -pi -e 's/\Q$ENV{OLD}\E/$ENV{NEW}/g' "$f"
    done
fi

# Controle: de nieuwe versie staat overal, de oude nergens meer.
MISSING=""
for f in "${FILES[@]}"; do
    [ -f "$f" ] || continue
    grep -qF "$NEW" "$f" || MISSING="$MISSING $f"
done
if [ -n "$MISSING" ]; then
    echo "Deze bestanden noemen versie $NEW niet:$MISSING" >&2
    exit 1
fi
if [ "$NEW" != "$OLD" ]; then
    LEFT="$(grep -lF "$OLD" "${FILES[@]}" 2>/dev/null || true)"
    if [ -n "$LEFT" ]; then
        echo "Oude versie $OLD staat nog in: $LEFT" >&2
        exit 1
    fi
    echo "Versie $OLD -> $NEW"
else
    echo "Versie $NEW - alles staat al gelijk."
fi
