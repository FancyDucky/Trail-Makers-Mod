#!/bin/bash
# Backs up Trailmakers saves on a Steam Deck. Run in Desktop Mode with the game closed: bash steamdeck-backup.sh
found=0; stamp=$(date +%Y-%m-%d_%H-%M-%S)
for lib in "$HOME/.local/share/Steam" /run/media/*/* /run/media/*; do
  user="$lib/steamapps/compatdata/585420/pfx/drive_c/users/steamuser"
  [ -d "$user/Documents/TrailMakers/SaveGames" ] || continue
  out="$HOME/Documents/TrailmakersBackups/$stamp"; [ $found -gt 0 ] && out="$out-$found"
  mkdir -p "$out" && cp -a "$user/Documents/TrailMakers" "$out/" && diff -r "$user/Documents/TrailMakers" "$out/TrailMakers" >/dev/null || { echo "BACKUP FAILED for $user"; exit 1; }
  p="$user/AppData/LocalLow/Flashbulb/Trailmakers/BackendProfile"; [ -d "$p" ] && cp -a "$p" "$out/"
  echo "Backed up and checked: $out"; found=$((found+1))
done
[ $found -gt 0 ] || { echo "No Trailmakers saves found on this Deck."; exit 1; }
