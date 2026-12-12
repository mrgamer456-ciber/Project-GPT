const assert = require("node:assert/strict");
const fs = require("node:fs");
require("./ea_mus_browser.js");
const EABank = require("./ea_bnk_browser.js");

function makeWav(samples, track) {
  const dataBytes = samples * 4;
  const out = new Uint8Array(44 + dataBytes);
  const v = new DataView(out.buffer);
  const put = (p, s) => out.set([...s].map(c => c.charCodeAt(0)), p);
  put(0, "RIFF"); v.setUint32(4, 36 + dataBytes, true); put(8, "WAVE");
  put(12, "fmt "); v.setUint32(16, 16, true); v.setUint16(20, 1, true);
  v.setUint16(22, 2, true); v.setUint32(24, 24000, true);
  v.setUint32(28, 96000, true); v.setUint16(32, 4, true); v.setUint16(34, 16, true);
  put(36, "data"); v.setUint32(40, dataBytes, true);
  for (let i = 0; i < samples; i++) {
    const left = Math.round(5000 * Math.sin(2 * Math.PI * (220 + track * 13) * i / 24000));
    const right = Math.round(4000 * Math.sin(2 * Math.PI * (330 + track * 17) * i / 24000));
    v.setInt16(44 + i * 4, left, true);
    v.setInt16(46 + i * 4, right, true);
  }
  return out;
}

(async () => {
  const original = new Uint8Array(fs.readFileSync("../../samples/defjam-mus/loading0.mus"));
  const parsed = EABank.parseBank(original);
  assert.equal(parsed.tracks.length, 8);
  assert.equal(parsed.tracks[0].samples, 61276);
  assert.equal(parsed.tracks[0].sampleRate, 24000);
  assert.equal(parsed.tracks[0].payloadBytes, 32835);

  const wavs = Array.from({ length: 8 }, (_, i) => makeWav(61276, i));
  const result = await EABank.replaceTracks(original, wavs);
  assert.equal(result.bytes.length, original.length);
  assert.equal(result.tracks, 8);
  const rebuilt = EABank.parseBank(result.bytes);
  assert.equal(rebuilt.tracks.length, 8);

  const protectedRanges = [];
  for (const track of parsed.tracks) {
    protectedRanges.push([track.offsets[0], track.offsets[0] + track.payloadBytes]);
    protectedRanges.push([track.offsets[1], track.offsets[1] + track.payloadBytes]);
  }
  protectedRanges.sort((a, b) => a[0] - b[0]);
  let cursor = 0;
  for (const [start, end] of protectedRanges) {
    assert.deepEqual(result.bytes.slice(cursor, start), original.slice(cursor, start),
      "Container metadata/padding changed before audio payload.");
    cursor = end;
  }
  assert.deepEqual(result.bytes.slice(cursor), original.slice(cursor),
    "Container metadata/padding changed after audio payload.");
  assert.notDeepEqual(result.bytes, original, "Encoded audio should differ from original.");
  for (let i = 0; i < 8; i++) {
    assert.deepEqual(rebuilt.tracks[i].offsets, parsed.tracks[i].offsets);
    assert.equal(rebuilt.tracks[i].samples, parsed.tracks[i].samples);
  }
  console.log("EA BNKl reconstruction passed: eight 24 kHz stereo WAVs rebuilt into the original LOADING0.MUS layout.");
})().catch(error => { console.error(error); process.exit(1); });
