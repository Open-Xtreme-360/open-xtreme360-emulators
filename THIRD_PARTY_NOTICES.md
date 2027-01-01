# What this is made of

The player in `src/` is under the MIT license (`LICENSE`). Each program links it with one core, so each program as a
whole is under its core's license, and its source is this repository at the version's tag.

| Part | License | Used for |
|---|---|---|
| [FCEUmm](https://github.com/libretro/libretro-fceumm) | GPL-2.0-or-later | `nes.xex` |
| [Gambatte](https://github.com/libretro/gambatte-libretro) | GPL-2.0 | `gameboy.xex` |
| [mGBA](https://github.com/libretro/mgba) | MPL-2.0 | `gba.xex` |
| [Supafaust](https://github.com/libretro/supafaust), from Mednafen | GPL-2.0-or-later | `snes.xex` |
| [ClownMDEmu](https://github.com/Clownacy/clownmdemu-libretro) | AGPL-3.0-or-later | `megadrive.xex` |
| [SwanStation](https://github.com/xenosworks/swanstation-xenon), with OpenBIOS (MIT) | GPL-3.0 | `ps1.xex` |
| [libretro API and libretro-common](https://github.com/libretro/libretro-common) | MIT | How cores and the player talk |
| [xsdk](https://github.com/xenosworks/xsdk) | MIT | Everything that talks to the console |
| [Dear ImGui](https://github.com/xenosworks/imgui-xenon) | MIT | The pause menu |
| [Red Hat fonts](https://github.com/RedHatOfficial/RedHatFont) | OFL-1.1 | The pause menu's letters |
| [newlib](https://sourceware.org/newlib/) | BSD and similar | C library |

No game, BIOS or any other file of a console's maker is included.
