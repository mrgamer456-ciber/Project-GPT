/* Rebuild the Def Jam PS2 LOADING0 BNKl bank from its eight PCM WAV tracks. */
(function (root) {
  "use strict";
  const FRAME_SAMPLES = 28;
  const FRAME_BYTES = 15;
  const TRACK_COUNT = 8;
  const EXPECTED_RATE = 24000;
  const EXPECTED_SAMPLES = 61276;

  function fail(message) { throw new Error(message); }
  function sig(bytes, offset) {
    return String.fromCharCode(bytes[offset], bytes[offset + 1], bytes[offset + 2], bytes[offset + 3]);
  }
  function u32(view, offset) { return view.getUint32(offset, true); }
  function readPatch(bytes, cursor) {
    if (cursor.pos >= bytes.length) fail("Cabeçalho PT truncado.");
    const length = bytes[cursor.pos++];
    if (length === 0xff) {
      if (cursor.pos + 4 > bytes.length) fail("Campo estendido PT truncado.");
      const extra = new DataView(bytes.buffer, bytes.byteOffset + cursor.pos, 4).getUint32(0, false);
      cursor.pos += 4 + extra;
      if (cursor.pos > bytes.length) fail("Campo estendido PT ultrapassa o banco.");
      return 0;
    }
    if (length > 4 || cursor.pos + length > bytes.length) fail("Campo PT inválido.");
    let value = 0;
    for (let i = 0; i < length; i++) value = (value << 8) | bytes[cursor.pos++];
    return value >>> 0;
  }
  function parseBank(input) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (bytes.length < 0x34) fail("LOADING0.MUS está curto demais.");
    const magic = sig(bytes, 0);
    if (magic !== "BNKl") fail("O banco precisa começar com BNKl (little-endian).");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const version = bytes[4], count = view.getUint16(6, true);
    if (version !== 5) fail("Versão BNKl não suportada: " + version + ".");
    if (count !== TRACK_COUNT) fail("Este molde precisa ter exatamente 8 entradas; encontrei " + count + ".");
    if (u32(view, 8) !== bytes.length) fail("O tamanho gravado no cabeçalho BNKl não corresponde ao arquivo.");
    const tracks = [];
    for (let i = 0; i < count; i++) {
      const entry = 0x14 + i * 4;
      const relative = u32(view, entry);
      if (!relative) fail("A entrada " + (i + 1) + " está vazia.");
      const header = entry + relative;
      if (header + 4 > bytes.length || sig(bytes, header).slice(0, 2) !== "PT")
        fail("Cabeçalho PT inválido na faixa " + (i + 1) + ".");
      const cursor = { pos: header + 4 }, fields = {};
      let ended = false;
      while (cursor.pos < bytes.length) {
        const tag = bytes[cursor.pos++];
        if (tag === 0xff) { ended = true; break; }
        if (tag === 0xfc || tag === 0xfd) continue;
        if (tag === 0xfe) fail("Subseções PT não são esperadas neste banco.");
        fields[tag] = readPatch(bytes, cursor);
      }
      if (!ended) fail("Cabeçalho PT sem marcador final na faixa " + (i + 1) + ".");
      const channels = fields[0x82] || 1;
      const sampleRate = fields[0x84] || 0;
      const samples = fields[0x85] || 0;
      const codec = fields[0xa0] || 0;
      const offsets = [fields[0x88], fields[0x89]];
      if (channels !== 2 || sampleRate !== EXPECTED_RATE || samples !== EXPECTED_SAMPLES || codec !== 0x0a)
        fail("A faixa " + (i + 1) + " não corresponde ao perfil EA-XA estéreo esperado (2 canais, 24 kHz, 61.276 amostras, codec 0x0A).");
      if (!offsets[0] || !offsets[1]) fail("Offsets dos canais ausentes na faixa " + (i + 1) + ".");
      const payloadBytes = Math.ceil(samples / FRAME_SAMPLES) * FRAME_BYTES;
      for (const offset of offsets) {
        if (offset + payloadBytes > bytes.length) fail("Dados da faixa " + (i + 1) + " ultrapassam o fim do banco.");
      }
      tracks.push({ index: i, header, fields, offsets, samples, sampleRate, payloadBytes });
    }
    const ranges = tracks.flatMap(t => t.offsets.map(offset => [offset, offset + t.payloadBytes, t.index]));
    ranges.sort((a, b) => a[0] - b[0]);
    for (let i = 1; i < ranges.length; i++) {
      if (ranges[i][0] < ranges[i - 1][1]) fail("As áreas de áudio das faixas se sobrepõem; não é seguro reconstruir este banco.");
    }
    return { bytes, magic, version, tracks, payloadBytes: tracks[0].payloadBytes };
  }
  function readWav(input, trackIndex) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (bytes.length < 44 || sig(bytes, 0) !== "RIFF" || sig(bytes, 8) !== "WAVE")
      fail("O WAV da faixa " + (trackIndex + 1) + " não é RIFF/WAVE.");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    let pos = 12, format = 0, channels = 0, rate = 0, bits = 0, dataStart = -1, dataSize = 0;
    while (pos + 8 <= bytes.length) {
      const id = sig(bytes, pos), size = u32(view, pos + 4), body = pos + 8;
      if (body + size > bytes.length) fail("Chunk WAV truncado na faixa " + (trackIndex + 1) + ".");
      if (id === "fmt ") {
        if (size < 16) fail("Cabeçalho fmt incompleto na faixa " + (trackIndex + 1) + ".");
        format = view.getUint16(body, true);
        channels = view.getUint16(body + 2, true);
        rate = u32(view, body + 4);
        bits = view.getUint16(body + 14, true);
      } else if (id === "data") {
        dataStart = body; dataSize = size; break;
      }
      pos = body + size + (size & 1);
    }
    if (format !== 1 || channels !== 2 || bits !== 16)
      fail("A faixa " + (trackIndex + 1) + " precisa ser WAV PCM16 estéreo.");
    if (rate !== EXPECTED_RATE)
      fail("A faixa " + (trackIndex + 1) + " precisa estar em 24.000 Hz; encontrei " + rate + " Hz.");
    if (dataStart < 0 || dataSize % 4 !== 0)
      fail("Dados PCM inválidos na faixa " + (trackIndex + 1) + ".");
    const samples = dataSize / 4;
    if (samples !== EXPECTED_SAMPLES)
      fail("A faixa " + (trackIndex + 1) + " precisa ter exatamente " + EXPECTED_SAMPLES +
        " amostras por canal (" + (EXPECTED_SAMPLES / EXPECTED_RATE).toFixed(3) +
        " s); o WAV tem " + samples + ".");
    const left = new Int16Array(samples), right = new Int16Array(samples);
    const pcm = new DataView(bytes.buffer, bytes.byteOffset + dataStart, dataSize);
    for (let i = 0; i < samples; i++) {
      left[i] = pcm.getInt16(i * 4, true);
      right[i] = pcm.getInt16(i * 4 + 2, true);
    }
    return [left, right];
  }
  async function encodeRawChannel(samples, onFrame) {
    const frames = new Uint8Array(Math.ceil(samples.length / FRAME_SAMPLES) * FRAME_BYTES);
    let h1 = 0, h2 = 0, out = 0;
    for (let pos = 0; pos < samples.length; pos += FRAME_SAMPLES) {
      const part = samples.subarray(pos, Math.min(pos + FRAME_SAMPLES, samples.length));
      const encoded = root.EAMus.encodeFrame(part, h1, h2);
      frames.set(encoded.frame, out);
      out += FRAME_BYTES; h1 = encoded.h1; h2 = encoded.h2;
      if (onFrame) onFrame();
      if ((out / FRAME_BYTES) % 96 === 0) await new Promise(resolve => setTimeout(resolve, 0));
    }
    return frames;
  }
  async function replaceTracks(bankInput, wavInputs, onProgress) {
    if (!root.EAMus || typeof root.EAMus.encodeFrame !== "function")
      fail("O codificador EA-XA ainda não foi carregado.");
    const bank = parseBank(bankInput);
    if (!Array.isArray(wavInputs) || wavInputs.length !== TRACK_COUNT)
      fail("Selecione exatamente 8 arquivos WAV, um para cada faixa.");
    const decoded = wavInputs.map((wav, i) => readWav(wav, i));
    const output = new Uint8Array(bank.bytes);
    const totalFrames = TRACK_COUNT * 2 * Math.ceil(EXPECTED_SAMPLES / FRAME_SAMPLES);
    let done = 0;
    for (let i = 0; i < TRACK_COUNT; i++) {
      for (let channel = 0; channel < 2; channel++) {
        const encoded = await encodeRawChannel(decoded[i][channel], () => {
          done++;
          if (onProgress && (done % 96 === 0 || done === totalFrames))
            onProgress(done, totalFrames, i + 1, channel + 1);
        });
        if (encoded.length !== bank.tracks[i].payloadBytes)
          fail("O tamanho EA-XA da faixa " + (i + 1) + " não corresponde ao espaço original.");
        output.set(encoded, bank.tracks[i].offsets[channel]);
      }
    }
    const verified = parseBank(output);
    if (output.length !== bank.bytes.length || verified.tracks.length !== TRACK_COUNT)
      fail("A verificação final do banco reconstruído falhou.");
    for (let i = 0; i < TRACK_COUNT; i++) {
      if (verified.tracks[i].offsets[0] !== bank.tracks[i].offsets[0] ||
          verified.tracks[i].offsets[1] !== bank.tracks[i].offsets[1])
        fail("Os offsets da faixa " + (i + 1) + " foram alterados inesperadamente.");
    }
    return { bytes: output, tracks: TRACK_COUNT, samples: EXPECTED_SAMPLES,
      sampleRate: EXPECTED_RATE, duration: EXPECTED_SAMPLES / EXPECTED_RATE,
      payloadBytesPerChannel: bank.payloadBytes };
  }
  const api = { parseBank, readWav, replaceTracks };
  root.EABank = api;
  if (typeof module !== "undefined" && module.exports) module.exports = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
