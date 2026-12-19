# Trailmakers co-op mods

Two small mods for playing Trailmakers' Pioneers campaign together.

- **ShareMod** (`version.dll`): in a world you host, whatever either player collects or loots, both get. It also adds a
  resource window (F8) for giving and taking resources, teleporting to each other, unlock sync on join, and
  shared crafted parts. It backs up your saves every time the game starts. Source in `sharemod/`.
- **MiniMap** (`winhttp.dll`): a minimap in the top left, and marks on the world map for every node you have mined.

Both mods only read and change things inside the game while it runs. Use them at your own risk, and keep the backups.

## Steam Deck: auto-updates

In Desktop Mode, open Konsole and paste:

    curl -fsSL https://raw.githubusercontent.com/FancyDucky/Trail-Makers-Mod/main/deck/setup.sh | bash

Then set the Launch Options it prints. From then on the game checks this repo's newest release each time it starts,
installs it if the files match their checksums, and starts the game either way (with no internet, it just starts).
Log: `~/TrailmakersMods/update.log`. To stop updates, create an empty file `~/TrailmakersMods/no-update`.

The map pictures and item icons are not in this repo, because they come from the game itself. They are installed
once from the zip shared privately between players.

## Windows

Build and install with `sharemod/install.bat` (needs Visual Studio 2022 for building).

## Releasing

    bash release.sh "what changed"

uploads the built `version.dll`, `winhttp.dll`, `deck/launch.sh` and their checksums as a new release.
