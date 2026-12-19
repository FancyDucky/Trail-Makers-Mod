#!/bin/bash
# One-time setup of auto-updates for the Trailmakers mods on a Steam Deck. In Desktop Mode, open Konsole and paste:
#     curl -fsSL https://raw.githubusercontent.com/FancyDucky/Trail-Makers-Mod/main/deck/setup.sh | bash
# It installs the newest mods now, and a small launcher that checks for newer ones every time the game starts.
set -u
repo="FancyDucky/Trail-Makers-Mod"
home="$HOME/TrailmakersMods"
if pgrep -fi 'trailmakers\.exe' >/dev/null; then echo "Close Trailmakers first, then run this again."; exit 1; fi

mkdir -p "$home"
curl -fsSL --max-time 60 -o "$home/launch.sh.new" "https://github.com/$repo/releases/latest/download/launch.sh" \
  || { echo "Could not download from GitHub. Check the internet connection and try again."; exit 1; }
chmod +x "$home/launch.sh.new" && mv -f "$home/launch.sh.new" "$home/launch.sh"
rm -f "$home/installed-release"   # install the newest release now, whatever was there before
"$home/launch.sh"
if [ ! -f "$home/installed-release" ]; then
  echo "The mods could not be installed. What went wrong:"; tail -n 3 "$home/update.log" 2>/dev/null; exit 1
fi
echo "Installed release $(cat "$home/installed-release")."

pics=""
for lib in "$HOME/.local/share/Steam" "$HOME/.steam/steam" /run/media/*/* /run/media/*; do
  d="$lib/steamapps/compatdata/585420/pfx/drive_c/users/steamuser/Documents"
  [ -d "$d/TrailMakersMiniMap/maps" ] && [ -d "$d/TrailMakersShareMod/ui" ] && pics=yes
done
[ -n "$pics" ] || echo "NOTE: the map pictures and item icons are not on this Deck yet. Run install.sh from the zip once for those."

echo
echo "Last step, once: in Steam, Trailmakers > gear icon > Properties > General > Launch Options. Replace what is there with:"
echo
echo "    WINEDLLOVERRIDES=\"winhttp,version=n,b\" $home/launch.sh %command%"
echo
echo "From then on the game updates the mods by itself when it starts. Log: $home/update.log"
