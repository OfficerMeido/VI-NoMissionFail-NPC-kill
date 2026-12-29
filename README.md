# VI No Mission Fail 1.3 for Vodka Continued and Tequila

A native mod (`.asi`) for VODKA, for the Xbox Series build of GTA VI (`game_scarlett_master.exe`, version **1.0.2.1**).

Shoot or kill a friendly or neutral mission character and the mission does not fail. The character really dies, but the mission is not told.

It also covers your **partner**: killing them does not get you wasted, in a mission or in free roam.

## Please read first

**A mission can get stuck.** If the story needs the character you killed to talk, walk or drive, the mission keeps running but can't be finished. Restart the checkpoint or load a save to go on. Save first.

## Install

1. In the VODKA launcher, open **Mods** and select **Open folder**.
2. Copy `VI-NoMissionFail.asi` into that `mods` folder.
3. Start the game.

It works next to killanyone. killanyone lets you hurt characters the game protects, and this mod stops the mission failing when they die. To remove it, delete the `.asi`.

## Good to know

- Enemies still count as dead, so "kill everyone" steps should finish as normal.
- If a mission tells you to kill someone who is not hostile, the mod may hide that death too, and the step won't finish. Take the mod out for that mission.
- Only deaths and hits caused by the player character are hidden. Missions still fail for other reasons, for example if the player character dies.
- Tested in a few situations so far, not in every mission. Reports are welcome: include `VI-NoMissionFail.log` from the `mods` folder. It is overwritten each time the game starts.

## Settings

You don't need a settings file. To change something, copy `optional/VI-NoMissionFail.ini` next to the mod.

| Setting | Default | What it does |
|---|---|---|
| `enabled` | `1` | Turns the mod on or off |
| `hide_hits` | `1` | Also hides it when the player character only hurts a friendly mission character |
| `any_killer` | `0` | Also hides deaths the player character did not cause. Untested, can break story deaths |

## Changes

- **1.2**: fixed missions still failing a few seconds after a kill, when the mission lets go of the character who died. The mod now also covers questions like who killed him, with what and when.
- **1.1**: killing your partner no longer gets you wasted.

## How it works

The game's scripts learn about a death in two ways: they ask the game ("is he dead?", "is he active?"), and the game sends them a message. The mod answers those questions as if the character were fine and keeps the message from the scripts. It changes the game's code in memory only, and only when that code is still the original, so another game build is left alone. It has no network code, starts no programs and reads no keys.

## Build from source

Needs `clang`, `lld-link` and `llvm-dlltool`. Run `src/build.sh`.

## Credits

- **[Vodka Continued](https://codefloe.com/ClemEsBot1/vodka-continued)** by ClemEsBot1 and its contributors: the maintained version of VODKA that loads the mod
- **VODKA** by skuza and its contributors: the original Xbox Series compatibility layer, now shut down
- **[Tequila](https://github.com/recompdev/tequila)** and its contributors: the NVIDIA RTX layer with a native mode. Its source showed how native mode loads mods
- **VISE** and its contributors: the list of the game's script function names, used while making this mod
