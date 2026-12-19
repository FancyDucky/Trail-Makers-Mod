#!/bin/bash
# Publishes the currently built mods as a new GitHub release; Steam Decks with deck/launch.sh pick it up
# the next time the game starts. Run from Git Bash:  bash release.sh "what changed"
set -eu
cd "$(dirname "$0")"
notes="${1:?say what changed, e.g. bash release.sh \"ShareMod 1.4.2: fixes the crash when a player joins\"}"
share="../ShareMod/version.dll"; map="../MiniMap/winhttp.dll"
for f in "$share" "$map"; do [ -f "$f" ] || { echo "missing $f"; exit 1; }; done
sv="$(grep -aoE 'ShareMod 1\.[0-9]+(\.[0-9]+)?' "$share" | head -1)"; mv_="$(grep -aoE 'MiniMap 1\.[0-9]+(\.[0-9]+)?' "$map" | head -1)"
[ -n "$sv" ] && [ -n "$mv_" ] || { echo "could not read the mod versions"; exit 1; }
tag="r$(date +%Y%m%d-%H%M)"
out="$(mktemp -d)"
cp "$share" "$out/version.dll"; cp "$map" "$out/winhttp.dll"; cp deck/launch.sh "$out/launch.sh"
(cd "$out" && sha256sum version.dll winhttp.dll launch.sh > SHA256SUMS)
gh release create "$tag" --repo FancyDucky/Trail-Makers-Mod --title "$sv, $mv_" \
  --notes "$notes" "$out/version.dll" "$out/winhttp.dll" "$out/launch.sh" "$out/SHA256SUMS"
rm -rf "$out"
echo "Released $tag: $sv, $mv_"
