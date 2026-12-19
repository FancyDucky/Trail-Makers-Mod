#!/bin/bash
# Trailmakers mods: auto-update, then start the game. Steam runs this through the launch option
#     WINEDLLOVERRIDES="winhttp,version=n,b" /home/deck/TrailmakersMods/launch.sh %command%
# It checks GitHub for a newer release (8 seconds at most), installs it if the files check out,
# and then always starts the game, with or without an update. It never touches saves.
repo="FancyDucky/Trail-Makers-Mod"
home="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
log="$home/update.log"
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$log"; }

update() {
  [ -f "$home/no-update" ] && { say "no-update file present, skipped"; return; }
  local game="" a
  for a in "$@"; do case "$a" in *[Tt]railmakers.exe) game="$(dirname "$a")";; esac; done
  if [ -z "$game" ] || [ ! -f "$game/GameAssembly.dll" ]; then
    for lib in "$HOME/.local/share/Steam" "$HOME/.steam/steam" /run/media/*/* /run/media/*; do
      [ -f "$lib/steamapps/common/Trailmakers/GameAssembly.dll" ] && { game="$lib/steamapps/common/Trailmakers"; break; }
    done
  fi
  [ -n "$game" ] || { say "game folder not found, skipped"; return; }

  local api tag have
  api="$(curl -fsSL --max-time 8 "https://api.github.com/repos/$repo/releases/latest")" || { say "GitHub not reachable, starting with what is installed"; return; }
  tag="$(printf '%s' "$api" | grep -m1 '"tag_name"' | sed 's/.*"tag_name": *"\([^"]*\)".*/\1/')"
  [ -n "$tag" ] || { say "no release found"; return; }
  have="$(cat "$home/installed-release" 2>/dev/null)"
  [ "$tag" = "$have" ] && return

  local tmp; tmp="$(mktemp -d)" || return
  local base="https://github.com/$repo/releases/download/$tag" f
  for f in SHA256SUMS version.dll winhttp.dll launch.sh; do
    curl -fsSL --max-time 60 -o "$tmp/$f" "$base/$f" || { say "download of $f in $tag failed, kept $have"; rm -rf "$tmp"; return; }
  done
  (cd "$tmp" && sha256sum -c --quiet SHA256SUMS) >/dev/null 2>&1 || { say "$tag files did not match their checksums, kept $have"; rm -rf "$tmp"; return; }
  grep -aq 'ShareMod 1\.' "$tmp/version.dll" && grep -aq 'MiniMap 1\.' "$tmp/winhttp.dll" || { say "$tag files are not the mods, kept $have"; rm -rf "$tmp"; return; }
  for f in version.dll winhttp.dll; do   # never replace another mod's file
    if [ -e "$game/$f" ] && ! grep -aq -e 'ShareMod 1\.' -e 'MiniMap 1\.' "$game/$f"; then say "another mod's $f is in the game folder, skipped"; rm -rf "$tmp"; return; fi
  done

  mkdir -p "$home/previous"
  for f in version.dll winhttp.dll; do [ -e "$game/$f" ] && cp -f "$game/$f" "$home/previous/$f"; done
  if cp -f "$tmp/version.dll" "$game/version.dll" && cp -f "$tmp/winhttp.dll" "$game/winhttp.dll"; then
    echo "$tag" > "$home/installed-release"
    chmod +x "$tmp/launch.sh" && mv -f "$tmp/launch.sh" "$home/launch.sh"   # takes effect next start
    say "updated to $tag"
  else
    for f in version.dll winhttp.dll; do [ -e "$home/previous/$f" ] && cp -f "$home/previous/$f" "$game/$f"; done
    say "could not copy $tag into $game, put the previous files back"
  fi
  rm -rf "$tmp"
}

mkdir -p "$home"
update "$@" 2>>"$log"
[ -f "$log" ] && [ "$(wc -l < "$log")" -gt 500 ] && tail -n 200 "$log" > "$log.tmp" && mv -f "$log.tmp" "$log"
exec "$@"
