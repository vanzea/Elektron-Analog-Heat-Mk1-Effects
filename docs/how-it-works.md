# How it works

Notes for anyone who wants to change this. All addresses are for the Analog Heat MKI, OS 1.22. They were found by reading and emulating the OS, so treat them as observations, not documentation.

## The hardware, as seen from the OS

- ColdFire MCF5441x family, about 250 MHz, no floating point. The DSP uses the multiply-accumulate unit in fractional mode.
- 48 kHz, blocks of 32 frames, one interrupt per block (`0x4006FF7E`).
- Converters: input in, Heat circuit in, main out, and a feed into the Heat circuit.

## Where it hooks in

| Address | Stock | Now |
|---|---|---|
| `0x40070032` | first call in the audio interrupt | `begin`: first-time setup |
| `0x40070372` | call after the input is read | `before`: Vinyl in PRE, sent into the Heat circuit |
| `0x4007051C` | call after the Heat circuit's output is read | `after`: Vinyl in POST, sent to the main out |
| `0x400701CA` | reads ANALOG IN/OUT | `pick`: while Vinyl is on, PRE counts as OUT and POST as IN |
| `0x400BB7CC` | MIDI handler for control changes | `control`: takes CC 102 to 111, then calls the stock handler |
| `0x4005CCCC` | adds LFO PAGE 2/2 to its list | `add`: adds three pages after it |
| `0x40057C06`, `0x40057D0C`, `0x4005BC9A` | a preset is read, written, made new | `fetch`, `store`, `plain` |

## The pages

They are the OS's own parameter pages with an empty parameter list. Each one gets a copy of the class's function table in which drawing, turning and pushing are replaced.

## The presets

A preset's record is 142 bytes in a 256-byte slot. The Vinyl settings go behind it, starting with a tag that is combined with the record's checksum. If something else replaces the record, the tag no longer matches and Vinyl loads switched off. Stock firmware never reads that part.

## Where the code lives

`build.py` lists the rooms (`ROOM`), and `vinyl.ld` places the code in them. They belonged to the factory test: its console, its helpers, its messages and its own audio interrupt. A search of the OS found no other code that refers to them. The test console is stopped from starting its work, which is why TEST MODE must not be used.

The wow and flutter delay sits in the chip's internal memory at `0x80004000`. The OS clears that part when it starts and was not seen to use it.

## The compressor

Per 8 samples: peak level, soft-knee gain in octaves, a fast and a slow release mixed by SWELL, back to a gain. Per sample: gain, two low-cut stages, a mid bump, a soft clipper, a low-pass, then the mix. Levels are octaves with 16 fraction bits.

## Testing

The builds were tested in an emulator, [digiemu](https://github.com/elekloader/digiemu): start-up, pages, MIDI, routing in all five ANALOG IN/OUT settings, presets through a power cycle, and random input. The emulator scripts are not part of this repository.
