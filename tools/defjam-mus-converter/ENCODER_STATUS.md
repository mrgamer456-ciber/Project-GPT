# Def Jam MUS encoder research

## Current state

- The existing browser tool decodes `.MUS` sections to MP3 using the WebAssembly build of vgmstream.
- `ea_xa_encoder_prototype.py` is a new experimental encoder for EA-XA v1 frames and PS2-style `SCDl` chunks.
- **It does not yet create a complete, game-ready `.MUS` file.** The original multi-section `SCHl/SCCl/SCDl/SCEl` container, per-section metadata, block counts, and exact PS2 header values still need to be rebuilt and validated.

## Prototype usage

Requires Python 3 and a PCM16 WAV at 36,000 Hz, mono or stereo:

```sh
python ea_xa_encoder_prototype.py input.wav output.scdl
```

The output is a concatenation of experimental `SCDl` chunks, not a standalone music file. Keep the original game file backed up.

## Encoding assumptions to verify

- EA-XA v1 frames contain 28 samples in 15 bytes.
- The frame header stores predictor in the high nibble and shift in the low nibble.
- Sample nibbles are packed high-nibble first.
- Each channel starts with two 16-bit predictor-history values.
- The PS2 `SCDl` layout uses a 12-byte block header, one 32-bit relative channel offset per channel, then channel payloads.

The prototype uses decoder-identical integer feedback based on vgmstream's `decode_ea_xa`. This still requires round-trip tests against known game audio and validation against the PS2 game's parser before it can be considered compatible.