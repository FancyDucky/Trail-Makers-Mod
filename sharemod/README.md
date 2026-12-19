# Trailmakers ShareMod

When anyone in a co-op session collects a resource or opens a chest, everyone gets it, at any distance.

**Only the host needs the mod.** If the Windows PC hosts, the Steam Deck needs nothing installed.

## Use it
1. Close Trailmakers and run `install.bat`.
2. On the Deck, back up that save once: copy over `steamdeck-backup.sh`, then run `bash steamdeck-backup.sh` in Desktop Mode.
3. Start the game, host your Pioneers campaign, and have the Deck join.
4. Use a session password: the mod shares with everyone who joins.

## Shared
Harvested and looted resources, repair tokens and charge berries; parts from crates and nodes; vehicle/blueprint chests; power core crates; gold chests.

## Resource window
Press **F8** while hosting a world. Your resources are on the left, the other player's on the right. F8, Esc or X closes it; drag it by the header.

- **Give:** click one of yours, type an amount or use the buttons, then GIVE.
- **Take:** click one of theirs, then TAKE. They need no mod and get no prompt, so ask first.
- **Several at once:** Ctrl+click, then click the button twice. This moves everything of each selected resource.
- **BRING TO ME / GO TO THEM:** teleports into a free seat of the other player's vehicle. With no free seat or no vehicle, it lands next to them. The teleporting player's own vehicle stays where it was. It does not work while either player is respawning or in the builder.
- **RECENT:** what was just picked up, by whom, and whether it was shared.

Moving resources is a transfer: one side loses exactly what the other gains. The game caps each resource at 9999; anything that does not fit stays put.
Only the host has this window. It covers resources; crafted parts are shared automatically.
Use borderless window mode; in exclusive fullscreen the game may minimise when the window opens.
The icons and fonts in `ui` come from your own copy of the game. Do not publish that folder.

## Robot loot
Shared like everything else. If you are both near a robot when it dies, the game drops loot for each of you, and each drop is shared, so you both get double.

## Unlock sync
The game keeps chests and block unlocks separately for each player. About 10 seconds after someone joins and has loaded in, everyone gets the unlocks any other player already has: blocks, power core crates, vehicles/blueprints and gold chests. RECENT shows what each player got.

It only adds and is saved permanently for **everyone in the session, including guests and you**, so be choosy about who joins. It runs once per join; chests opened together after that are shared as usual. It can also unlock blocks earlier than normal progression would.
Not synced: DLC the player does not own, account-wide special blocks, levels, missions, and power cores that did not come from a crate. To turn it off set `SyncUnlocks=0`.

## Shared crafted parts
Everyone in the session has the same parts. When somebody crafts, finds or loses a part, the count changes for all of you within about a quarter of a second. The host's parts are the start of the pool:
- The first time a player joins, their parts and the pool are **added together**. This is permanent.
- When they come back, they take the pool as it is now. If their parts changed in between (older save, or a session without the mod), the higher count of each part is kept.
- Parts in a vehicle are **not** used up, because the game only counts what you own. With 10 engines in the pool, each of you can have 10 engines in use at the same time.
- Crafting costs only the player who crafts.

This applies to everyone who joins, guests included. Set `ShareParts=0` to turn it off; everyone then keeps the parts they have. Which players were in the pool is remembered in `Documents\TrailMakersShareMod\shared-parts_*.ini`. Do not delete that file, or parts are added together again.

## Not shared
Mission rewards (parts do go into the pool), resources you spend, and buildings. Resources collected before installing, or while the other player was offline (use the resource window for those).

## Backups
Every launch copies and verifies your saves to `Documents\TrailMakersShareMod\backups` before the game can touch them. If the backup fails, sharing stays off. The newest 40 are kept. Run `restore-save.bat` to go back.

The mod can only back up the computer it runs on.

## If something seems wrong
Logs are in `Documents\TrailMakersShareMod\logs`. Look for `SHARING IS ON` and `Shared ...`, `Got ...` (solo), `... gave ...` , `Teleport: ...`, `Unlock sync: ...` and `Shared parts: ...` lines.
After a game update the mod may say `SHARING IS OFF`; the game then runs unmodified until the mod is updated.
Run `uninstall.bat` to remove it.

Optional `Documents\TrailMakersShareMod\settings.ini`:

    [ShareMod]
    Enabled=1
    BackupsToKeep=40
    SyncUnlocks=1
    ShareParts=1
    HotKey=119

`HotKey` is a Windows virtual-key number: F6=117, F7=118, F8=119, F9=120, F10=121.

## If the Deck hosts instead (untested)
Copy `version.dll` into the Deck's Trailmakers folder and set the Steam launch options to
`WINEDLLOVERRIDES="version=n,b" %command%`
