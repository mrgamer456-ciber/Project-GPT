# Def Jam MUS converter

## Current implementation

This repository now contains both a Python writer and a browser-side WAV-to-MUS section replacement tool.

- `ea_mus_container.py` parses the original `SCHl/SCCl/SCDl/SCEl` sections, reports section sample counts/durations, and can perform a byte-identical container round trip.
- `ea_xa_encoder_prototype.py` encodes EA-XA v1 frames and stereo PS2 `SCDl` chunks.
- `ea_mus_writer.py` replaces one section from a PCM16 WAV while preserving all other bytes and original section metadata.
- `ea_mus_browser.js` provides the same-duration encoder for browser use.
- `index.html` now has both WAV → MUS and MUS → MP3 panels.
- The browser encoder requires PCM16 WAV at exactly 36,000 Hz, mono or stereo. Mono is duplicated to stereo.
- The selected WAV must have exactly the same sample count as the target section. This version does not change track duration or rewrite timing metadata.

## Browser use

Open the bundled `index.html` from a web server (the page uses local browser processing):

1. Load the original `MAIN.MUS`.
2. Select the section to replace. The list shows its duration, sample count, and number of audio blocks.
3. Load a PCM16 WAV at 36,000 Hz with exactly that duration.
4. Generate the converted MUS and keep the original as a backup.

The downloadable bundle is `DefJam-Converter.zip`; it contains the page, browser encoder, and vgmstream WebAssembly decoder runtime. The page processes the selected files locally in the browser.

## Python use

From this directory:

```sh
python ea_mus_container.py inspect original.MUS
python ea_mus_writer.py original.MUS replacement.wav output.MUS --section 0
```

Python section indices are zero-based. The WAV must match the selected section's exact sample count.

## Tests completed

- Original `main.mus`: 18,535,040 bytes, 173 sections, 7,241 `SCDl` blocks, and 173 each of `SCHl`, `SCCl`, and `SCEl`.
- The container round-trip reproduced the original file byte-for-byte.
- EA-XA round-trip tests passed against a separate test decoder; test-tone RMSE was reported as 13.0/16.0.
- Observed SCDl block shapes were matched: 2,408 samples → 2,608 bytes; 2,380 samples → 2,580 bytes; 690 samples → 780 bytes.
- Python synthetic end-to-end test passed: three blocks replaced, metadata preserved, and total file size unchanged.
- Browser encoder regression test passed under Node: three blocks replaced, section duration unchanged, and expected SCDl sizes preserved.
- A real first-section replacement was run against the uploaded MAIN.MUS: 68 blocks, 161,494 samples/channel (4.485944 seconds), 175,104-byte section including its alignment padding. All 68 blocks were replaced; output size and SCDl block sizes remained unchanged and the resulting container parsed structurally.
- GitHub Actions test workflow passed, including Python syntax, EA-XA round-trip, Python writer end-to-end, browser encoder regression, and SCDl smoke tests.
- vgmstream WebAssembly CLI build completed successfully. A separate decode test of the newly encoded real section and playback test on a physical PS2 are still pending.

## Important limitations

This is a working first version of a same-duration section replacer, not yet a fully validated game-ready converter. The browser and Python tools verify the container structure and block sizes, but the new audio still needs to be decoded with vgmstream and tested in Def Jam on a PS2.

Changing track duration, resizing/reordering SCDl blocks, and rebuilding all affected EA timing/sample metadata are not implemented. Do not describe the output as PS2-tested until it has been played in the game.

## Format notes

- EA-XA v1 frames contain 28 samples in 15 bytes.
- The frame header stores the predictor in the high nibble and shift in the low nibble; sample nibbles are high-nibble first.
- Original stereo SCDl chunks have a 12-byte base header, two relative channel offsets, and a 4-byte prefix before each channel's coded frames.
- Odd-sized per-channel payloads are padded to an even byte length to match the observed PS2 SCDl block sizes.
- vgmstream's blocked EA SCHl layout skips the 4-byte per-channel prefix when the ADPCM flag is active. Its history reads are commented out, so the encoder carries decoder state across consecutive SCDl chunks.
