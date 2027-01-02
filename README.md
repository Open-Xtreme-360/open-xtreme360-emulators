# Xtreme360 Emulators

A plug-in that plays NES, SNES, Mega Drive, PS1, Game Boy and GBA games in [Xtreme360](https://github.com/Open-Xtreme-360/open-xtreme360), in Full HD.

*Um plug-in que roda jogos de NES, SNES, Mega Drive, PS1, Game Boy e GBA no Xtreme360, em Full HD.*

| | |
|---|---|
| **Your games / Seus jogos** | `Roms\`, on the hard drive or a USB drive. They show in **Games** / Aparecem em **Jogos** |
| **Menu** | Press both sticks in / Aperte os dois analógicos |
| **Speed up / Acelerar** | Hold / Segure **RT** |
| **Saves** | In `saves`, beside the game / Em `saves`, ao lado do jogo |

| System | Files | Core |
|---|---|---|
| NES | `.nes` `.unf` `.unif` | FCEUmm |
| SNES | `.sfc` `.smc` | Supafaust |
| Mega Drive | `.md` `.gen` | ClownMDEmu |
| PS1 | `.cue` `.chd` `.pbp` `.m3u` | SwanStation, with OpenBIOS |
| Game Boy, Game Boy Color | `.gb` `.gbc` `.dmg` | Gambatte |
| Game Boy Advance | `.gba` | mGBA |

No games are included, and we don't help to find them.

## Checking a download / Conferir um download

Xtreme360 checks each file by itself. By hand, with the release's files in one folder: / O Xtreme360 já confere cada arquivo. À mão, com
os arquivos da release em uma pasta:

```bash
sha256sum -c SHA256SUMS.txt
```

## Building

On Linux, with Git and Podman:

```bash
git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360-emulators.git
cd open-xtreme360-emulators
tools/test.sh       # tests, on the PC
tools/package.sh    # the plug-in, in dist/
```

To add a system, add its [libretro](https://docs.libretro.com) core to `CMakeLists.txt` and to `plugin.json`.

Only open source cores. The player is MIT; each program is under its core's license ([details](THIRD_PARTY_NOTICES.md)).

An independent project, not affiliated with the console's maker. Trademarks belong to their owners. / Projeto independente, sem vínculo com a fabricante do console. As marcas são dos seus donos. [Terms and privacy](https://open-xtreme-360.github.io/open-xtreme360/legal/) / [Termos e privacidade](https://open-xtreme-360.github.io/open-xtreme360/legal/)
