const assert = require("node:assert/strict");
const EAMus = require("./ea_mus_browser.js");

function makeWav(samples) {
  const dataBytes = samples * 4;
  const buffer = new ArrayBuffer(44 + dataBytes);
  const bytes = new Uint8Array(buffer);
  const view = new DataView(buffer);
  const put = (off, text) => bytes.set([...text].map(c => c.charCodeAt(0)), off);
  put(0, "RIFF"); view.setUint32(4, 36 + dataBytes, true); put(8, "WAVE");
  put(12, "fmt "); view.setUint32(16, 16, true); view.setUint16(20, 1, true);
  view.setUint16(22, 2, true); view.setUint32(24, 36000, true);
  view.setUint32(28, 144000, true); view.setUint16(32, 4, true);
  view.setUint16(34, 16, true); put(36, "data"); view.setUint32(40, dataBytes, true);
  for (let i = 0; i < samples; i++) {
    const l = Math.round(7000 * Math.sin(2 * Math.PI * 440 * i / 36000));
    const r = Math.round(6000 * Math.sin(2 * Math.PI * 660 * i / 36000));
    view.setInt16(44 + i * 4, l, true);
    view.setInt16(46 + i * 4, r, true);
  }
  return bytes;
}

function makeFixture(sampleCounts) {
  const pieces = [];
  const header = new Uint8Array(56);
  header.set([83, 67, 72, 108]);
  new DataView(header.buffer).setUint32(4, 56, true);
  pieces.push(header);
  const control = new Uint8Array(12);
  control.set([83, 67, 67, 108]);
  new DataView(control.buffer).setUint32(4, 12, true);
  pieces.push(control);
  let histories = [[0, 0], [0, 0]];
  for (const count of sampleCounts) {
    const silence = new Int16Array(count);
    const result = EAMus.makeScdlBlock(silence, silence, histories);
    pieces.push(result.block);
    histories = result.histories;
  }
  const end = new Uint8Array(8);
  end.set([83, 67, 69, 108]);
  new DataView(end.buffer).setUint32(4, 8, true);
  pieces.push(end);
  const total = pieces.reduce((n, p) => n + p.length, 0);
  const out = new Uint8Array(total);
  let pos = 0;
  for (const part of pieces) { out.set(part, pos); pos += part.length; }
  return out;
}

(async () => {
  const counts = [2408, 2380, 690];
  const mus = makeFixture(counts);
  const before = EAMus.parseMus(mus);
  assert.equal(before.sections.length, 1);
  assert.equal(before.sections[0].samples, counts.reduce((a, b) => a + b, 0));
  const wav = makeWav(before.sections[0].samples);
  const replaced = await EAMus.replaceSection(mus, wav, 0);
  assert.equal(replaced.bytes.length, mus.length);
  assert.equal(replaced.blocks, 3);
  const after = EAMus.parseMus(replaced.bytes);
  assert.equal(after.sections[0].samples, before.sections[0].samples);
  const sizes = after.sections[0].chunks.filter(c => c.id === "SCDl").map(c => c.size);
  assert.deepEqual(sizes, [2608, 2580, 780]);
  assert.notDeepEqual([...replaced.bytes], [...mus]);
  // A complete MUS can contain multiple SCHl sections; -1 replaces all of them.
  const sectionA = makeFixture([2408, 2380]);
  const sectionB = makeFixture([690, 2408]);
  const multiMus = new Uint8Array(sectionA.length + sectionB.length);
  multiMus.set(sectionA, 0); multiMus.set(sectionB, sectionA.length);
  const firstExtracted = EAMus.extractSection(multiMus, 0);
  assert.equal(String.fromCharCode(...firstExtracted.slice(0, 4)), "SCHl");
  assert.equal(String.fromCharCode(...firstExtracted.slice(-8, -4)), "SCEl");
  const multiParsed = EAMus.parseMus(multiMus);
  assert.equal(multiParsed.sections.length, 2);
  const allSamples = multiParsed.sections.reduce((sum, section) => sum + section.samples, 0);
  const allWav = makeWav(allSamples);
  const allResult = await EAMus.replaceSection(multiMus, allWav, -1);
  assert.equal(allResult.sections, 2);
  assert.equal(allResult.samples, allSamples);
  assert.equal(EAMus.parseMus(allResult.bytes).sections.length, 2);
  assert.equal(allResult.bytes.length, multiMus.length);
  console.log("Browser EA MUS encoder test passed: section replacement and full soundtrack replacement.");
})().catch(error => { console.error(error); process.exit(1); });
