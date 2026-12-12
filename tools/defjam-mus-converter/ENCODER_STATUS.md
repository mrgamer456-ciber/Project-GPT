# Def Jam MUS encoder research

## Current state

The project now has a constrained WAV-to-MUS section replacement writer:

- `ea_mus_container.py` parses the original `SCHl/SCCl/SCDl/SCEl` sections and preserves inter-section padding.
- `ea_xa_encoder_prototype.py` encodes EA-XA v1 frames and PS2-style stereo `SCDl` chunks.
- `ea_mus_writer.py` replaces the audio in one existing section while preserving the original section metadata and file size.
- The writer requires the WAV to be PCM16, 36,000 Hz, mono or stereo, and to have exactly the same number of samples per channel as the selected section. It does not resize tracks or rewrite duration metadata.

## Usage

From this directory, with Python 3:

```sh
python ea_mus_writer.py original.MUS replacement.wav output.MUS --section 0
```

Section indices are zero-based. The selected section's exact sample count can be read with:

```sh
python ea_mus_container.py inspect original.MUS
```

The input WAV must match that section's duration exactly. Keep an untouched backup of the original game file.

## Tests completed

- The uploaded `main.mus` was parsed: 173 sections, 7,241 `SCDl` blocks, 173 each of `SCHl`, `SCCl`, and `SCEl`.
- Lossless container round-trip reproduced the original 18,535,040-byte file byte-for-byte.
- Encoder round-trip tests passed with the separate test decoder: RMSE 13.0/16.0 on the test tone.
- SCDl sizes were matched for real block shapes: 2,408 samples -> 2,608 bytes; 2,380 samples -> 2,580 bytes; 690 samples -> 780 bytes.
- A synthetic end-to-end test replaced three SCDl blocks while preserving section metadata and total file size.
- A local test replaced all 68 audio blocks in section 0 of the uploaded MAIN.MUS with a generated stereo tone; the resulting container passed structural parsing and retained the original file size.

## Important limitations

This is not yet confirmed playable in Def Jam or on a PS2. The round-trip decoder test checks the same EA-XA v1 math independently in a test script; it is not a substitute for decoding the result with vgmstream or testing it in-game.

The writer only supports same-duration replacement of an existing section. Changing a track's duration, rebuilding all section timing metadata, and validating the generated file with the game's own parser remain future work.

## Format notes

- EA-XA v1 frames contain 28 samples in 15 bytes.
- The frame header stores the predictor in the high nibble and shift in the low nibble; sample nibbles are high-nibble first.
- Original stereo SCDl chunks have a 12-byte base header, two relative channel offsets, and a 4-byte prefix before each channel's coded frames.
- Odd-sized per-channel payloads are padded to an even byte length to match the observed PS2 SCDl block sizes.
- The vgmstream blocked EA SCHl layout reader skips the 4-byte per-channel prefix when its ADPCM flag is active; its history reads are commented out. The encoder therefore carries its own EA-XA decoder state across consecutive SCDl chunks rather than resetting the predictor at every chunk.
