<div align="center">
  <h1>GBA DS for New Nintendo 3DS</h1>
  <p>Game Boy Advance on one screen, the game's own map on the other, on a <strong>New Nintendo 3DS</strong>.</p>
  <img src="https://img.shields.io/badge/device-New%203DS%20XL-blue" alt="Device">
  <img src="https://img.shields.io/badge/based%20on-GBA%20DS%20by%20kyannon-grey" alt="Based on GBA DS by kyannon">
  <img src="https://img.shields.io/badge/license-GPLv3-green" alt="License">
</div>

> **Unofficial fork** of [GBA DS by kyannon](https://github.com/kyannon/gba-ds), ported to the New Nintendo 3DS.
> The original supports many more devices and features; please don't report problems with this port to its author.

## About

GBA DS runs a Game Boy Advance game with [libmgba](https://mgba.io) and keeps the game's own map on a second screen, the way the DS Castlevania games do. This fork brings that idea to the 3DS: the game on the top screen, the map on the bottom one.

It is an early version. It has been tested on a New 3DS XL, mostly with Castlevania: Circle of the Moon. The menus are in Spanish.

## Features

| Feature | Description |
| --- | --- |
| **Second-screen map** | The game's own map on the bottom screen, kept current as you explore, for games GBA DS knows. |
| **Save states** | Three slots per game, from the pause menu. *New, still being tested.* |
| **Battery saves** | Uses the `.sav` next to the ROM, the same one mGBA uses, and keeps a copy of it the first time. |
| **Screen scaling** | Integer, fit, zoom or stretch, separately for each screen, with a smooth or sharp filter. |
| **3DS-style menu** | Touch the bottom screen to pause. Light and dark themes. |
| **Remembered settings** | Scaling, filter and save slot per game; the theme for all of them. |
| **Sound** | Time-stretched without changing pitch when a heavy scene drops below full speed. |

## Requirements

- A **New** Nintendo 3DS, 3DS XL or 2DS XL with [Luma3DS](https://github.com/LumaTeam/Luma3DS). The original 3DS is not supported.
- A DSP firmware dump (`sdmc:/3ds/dspfirm.cdc`) for sound.
- Your own game dumps. No games are included.

## Installation

There are no releases yet: [build it from source](#building), then:

1. Copy `gba-ds.cia` to your SD card and install it with [FBI](https://github.com/Steveice10/FBI) or another title manager.
2. Put your games in `/roms/gba-ds/` or `/roms/gba/`.
3. Open **GBA DS** from the HOME Menu.

## Usage

| Action | Control |
| --- | --- |
| Pick a game | D-Pad, then **A** |
| Switch ROM folder | **X** |
| Pause menu | Touch the bottom screen |
| Start the game from the beginning | **Reiniciar** in the pause menu |
| Leave the menu | **B**, or **Continuar** |
| Quit the app | **START** in the game list |

### Where files go

| File | Location |
| --- | --- |
| Battery save | `<rom name>.sav`, next to the ROM |
| Copy of the save from before first use | `<rom name>.sav.antes-gbads` |
| Save states | `/gba-ds/estados/` |
| Settings | `/gba-ds/ajustes/` |
| Performance log | `/gba-ds/perf.txt` |

A game opens from the state in its selected slot, if there is one. **Reiniciar** starts it from the beginning, with your battery save.

Save states are kept apart from mGBA's own `.ss` files, which are never touched. Loading a state doesn't replace your battery save.

## Known limitations

- Heavy games don't always hold full speed: Castlevania: Circle of the Moon averages about 58 fps in demanding areas.
- The map has only been checked on Castlevania: Circle of the Moon. Other games may show nothing or fail.
- Games that use the second screen for something other than a map (a moved HUD, split views, pinball tables) are not supported yet.
- No cheats, patches, rewind, fast forward or RetroAchievements.

## Building

The build scripts are written for **macOS**. You need:

- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the `3ds-dev` group
- CMake and Git
- `makerom` and `bannertool`

```bash
git clone -b 3ds https://github.com/Nivek-GP/gba-3ds.git
cd gba-3ds
./3ds/scripts/build-libmgba.sh          # once: fetches mGBA and builds libmgba
make -C 3ds TOOLS=/path/to/makerom-and-bannertool
```

The result is `build/3ds/gba-ds.cia`.

## Credits

- [GBA DS](https://github.com/kyannon/gba-ds) by **kyannon**: the idea, the map capture and the game profiles this port runs on.
- [mGBA](https://mgba.io) by **endrift**: the emulator core. The HOME Menu banner is mGBA's.
- [devkitPro](https://devkitpro.org): libctru, citro2d and citro3d.

## License

[GPLv3](LICENSE), the same as the original project. Third-party code keeps its own license.
