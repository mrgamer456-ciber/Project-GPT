# PS2GMOD

A Garry's Mod–style sandbox for the PlayStation 2, by Retcon. Current version: **1.3.0** (shown in the main
menu's corner, set in `engine/version.h`).

It is the PS2 port of [PSP Sandbox](https://github.com/retcon26/psp-sandbox): the same engine running on the PS2,
with its own renderer, sound, input, networking and disc filesystem. Everything the PSP version has is here too:
228 maps (GMod, the HL2 and Half-Life campaigns, HL2DM, HLDM:S, CS:S and DoD:S), about 3,200 props, 29 NPCs and 79
ragdolls, 9 weapons, 17 tool gun tools including the Camera, blood, the HEV suit, Lua addons and 4-player LAN
multiplayer. See the PSP repo's README for the full feature list.

**No game content is in this repository.** GMod's and Valve's maps, models, textures and sounds belong to their
owners. The game data is made from your own Steam installs by the PSP project's converter (`tools/bspconv`), and
the disc images you build contain it, so keep them to yourself.

## PS2 differences

- **Controls:** the right stick looks around, X jumps, Circle reloads, Triangle is Use and Square is the
  flashlight. With the gravity gun, L1 picks up and R1 punts. The full list is in [CONTROLS.txt](CONTROLS.txt).
- **Memory:** 32 MB. Props, sounds and the animated first-person weapons use the low-detail packs, and NPCs use
  `npcs.ps2.pnpc`: low detail, but with all the ragdoll-only characters. Maps load at full detail when they fit,
  otherwise their `.low` version.
- **Rendering:** a PSP-GU-style layer on gsKit. The VU1 coprocessor transforms the map (`vu1_map.vsm`) and lights
  and transforms props, NPCs, ragdolls and the weapon in your hands (`vu1_lit.vsm`), which about doubles the frame
  rate with lots of them in view. Turn off Options > VU1 renderer if something looks wrong. Anything that needs
  clipping (it crosses the near plane or the screen's guard band) still goes through the main CPU.
- **Multiplayer:** over the network adapter on your local network (fat PS2 with the adapter, slim PS2, or PCSX2
  with the adapter on, using your real network card). It gets an address by DHCP and finds hosts automatically.
  It can't play with the PSP version.

## Layout

| Folder | What's in it |
|---|---|
| `engine/` | The engine shared with the PSP version (game, physics, NPCs, ragdolls, collision, UI, menus...) |
| `ps2/` | PS2-only code: the renderer (`gu.c`), the VU1 microprograms for the map (`vu1_map.vsm`) and for lit models (`vu1_lit.vsm`), sound, DualShock 2 input, network adapter, disc filesystem (`pakfs.c`) |
| `ps2/compat/` | Stand-ins for the PSP SDK headers the shared engine includes |
| `tools/` | `mkpak.py` packs the converted data into `DATA.PAK`; `mkiso.py` writes a bootable ISO; `make_bootlogo.py` draws the BIOS boot logo |
| `old/boxworld/` | The first prototype, kept for reference |

Most files in `engine/` are identical to the PSP project's `psp/src/`. Some (`settings.c`, `menu.c`, `map.c`,
`pak.c`, `proplib.c`, `main.c`, `audio.c`, `mem.c`) differ per platform and must not be copied across.

## Building

Needs WSL/Linux with the PS2 SDK in `~/ps2dev` (ps2sdk, gsKit, dvp-as), Python 3 with Pillow, and the converted
data from the PSP project (build it there first: `bash tools/rebuild_all.sh`).

```
bash build.sh          # ELF + DATA.PAK + build/ps2mod.iso
bash build.sh elf      # just compile
bash build.sh clean
```

`DATA_DIR` points at the converted data (default: the PSP project's `psp/data`; change it in `build.sh` or set it
in the environment). `MAPS=a,b,c` puts only those maps on the disc. Data over 1.9 GB is split into `DATA.PAK`,
`DATA1.PAK`... because the PS2's file offsets are 32-bit. The full disc is about 2.3 GB, a DVD image.

## Running

- **Real PS2:** put `build/ps2mod.iso` in OPL's `DVD` folder.
- **PCSX2:** full-size DVD images don't boot with every BIOS. Make a small CD image holding just the ELF,
  `python3 tools/mkiso.py build/ps2mod_pcsx2.iso build/ps2mod.elf`, turn on **Enable Host Filesystem**, and put
  `DATA.PAK` (and any `DATA1.PAK`...) next to the ISO. The game reads them from there.

## Versions

| Version | Changes |
|---|---|
| 1.3.0 | Animated first-person weapons; guns and the crowbar hurt other players in multiplayer; everyone sees the same ragdolls; PS2: props, NPCs and ragdolls on VU1 (about twice the frame rate) |
| 1.2.0 | NPC guns held properly; sawblades cut zombies in half; the Zombine and Zombie Torso as NPCs |
| 1.1.0 | Camera tool |
| 1.0.1 | Ragdoll safety fixes |
| 1.0.0 | Version label; unlimited ammo and HEV suit options; ragdoll-only characters on the PS2 |
