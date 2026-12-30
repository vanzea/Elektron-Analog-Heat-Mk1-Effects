# Vinyl for the Elektron Analog Heat MKI

Unofficial add-on for the stock OS 1.22 of the first Elektron Analog Heat (MKI). It adds a character compressor in the style of the Roland SP-303's vinyl effect, with wow and flutter. Everything the Heat already did stays.

![The three new pages](docs/screens.png)

## What's in it

- **Vinyl compressor** with soft clipping and a slow swell, placed before or after the Heat circuit
- **Wow and flutter** in front of the compressor, so the squashed and the dry part stay in step
- **Three new pages** behind the LFO pages. Press [LFO] until you see VINYL PAGE 1/3
- **Saved with each preset.** Presets you already have load with Vinyl off
- **MIDI control** of every knob
- With Vinyl off, the Heat works as stock

## Controls

| Page | Knob | What it does | MIDI CC |
|---|---|---|---|
| 1 | VINYL | Off / on. Turn, or push the knob | 108 (64 and up is on) |
| 1 | SQUASH | How hard it compresses and clips | 102 |
| 1 | SWELL | How slowly the level comes back up | 103 |
| 1 | MIX | Dry to compressed | 105 |
| 2 | TONE | Mid bump and treble roll-off | 104 |
| 2 | ATTACK | How fast it reacts | 106 |
| 2 | LEVEL | Output level, about -12 to +12 dB | 107 |
| 2 | PLACE | PRE or POST the Heat circuit. Turn, or push | 109 (64 and up is POST) |
| 3 | WOW | Slow drift at the speed of a 33 1/3 record, up to about ±2.7% | 110 |
| 3 | FLUTTER | Faster shimmer, around 6 and 10 Hz, up to about ±1.7% | 111 |

The CCs use the MIDI channel that is set on the Heat.

For wobble without compression, switch VINYL on and set MIX to 0.

While Vinyl is on it chooses the analog routing itself and ignores ANALOG IN/OUT. When you switch it off, your own setting applies again.

## Before you start

- **Use it at your own risk.** It has run on one real Analog Heat MKI. It can't be promised to work on yours, and modified firmware may affect your warranty.
- **Only for the MKI with OS 1.22.** Not for the MKII or the +FX.
- **Know the way back.** Keep the stock OS file and a DIN MIDI interface at hand. If the OS doesn't start, the startup menu can install the stock file over MIDI IN. The bootstrap and the updater are not changed.
- **Back up your presets first.**
- **Stay out of TEST MODE.** The new code sits where the factory test used to be.
- SysEx backups of presets do not contain the Vinyl settings.

## Build it

There is no Elektron firmware in this repository, and no ready-made file to install. You make one from your own copy of the stock OS. You need:

- Python 3
- A ColdFire compiler: `m68k-linux-gnu-gcc` with its binutils (on Debian and Ubuntu: `apt install gcc-m68k-linux-gnu`)
- [elektron-firmware-tool](https://github.com/mischa85/elektron-firmware-tool), built with `make`
- `Analog-Heat_OS1.22.syx` from Elektron's support page. SHA-256: `4473055689e5982df49406a76e818c06dcf82d3831cfb86c587b97b88f33e109`

Then:

    python3 build.py --tool path/to/elektron-firmware-tool --stock Analog-Heat_OS1.22.syx --out Analog-Heat_OS1.22_vinyl.syx

The script refuses any other stock file, checks the instructions it replaces, and unpacks its own result to confirm that only the main OS changed. Please don't share the file it writes: it contains Elektron's code.

Add `--meter` to show the audio load (average/peak) in the AUDIO ROUTING menu, in place of the USB TO MAIN label.

## Install it

1. Turn your speakers down and connect USB.
2. On the Heat, open SETTINGS > SYSTEM > OS UPGRADE.
3. Send the file with Elektron Transfer or another SysEx program.
4. Leave the Heat powered until it has restarted by itself.

To go back, install the stock file the same way. Stock ignores the Vinyl settings in your presets.

## Load

Measured on one Heat, average/peak of the time available for each audio block:

| | |
|---|---|
| Vinyl off | 44% / 54% |
| Vinyl on | 58% / 68% |
| Vinyl on, with wow and flutter | 62% / 70% |

## In this repository

| File | What |
|---|---|
| `vinyl.c` | the effect, its pages and the preset storage |
| `vinyl.ld` | where the code goes in the OS |
| `tables.py` | makes the lookup tables |
| `build.py` | makes the firmware from your stock file |
| `docs/how-it-works.md` | how it hooks into the OS |

## Credits and licence

- Made by [Jeroen van Zutphen](https://github.com/vanzea): idea, sound choices and testing on the hardware. The code was written with [Claude](https://claude.ai)
- [Analog Meat](https://github.com/hillbillypolenta/analog-meat) by hillbillypolenta, for the Analog Heat +FX, was the example for this project
- [elektron-firmware-tool](https://github.com/mischa85/elektron-firmware-tool) by Marcel Bierling unpacks and packs the OS file

GPL-2.0-or-later, see [LICENSE](LICENSE).

Not made, endorsed or supported by Elektron or Roland. Their product names belong to them.
