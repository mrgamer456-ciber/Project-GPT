/* Browser-side same-duration EA-XA v1 replacement for Def Jam PS2 MUS. */
(function (root) {
  "use strict";

  const FRAME_SAMPLES = 28;
  const FRAME_BYTES = 15;
  const COEF1 = [0, 240, 460, 392];
  const COEF2 = [0, 0, -208, -220];
  const CHUNKS = new Set(["SCHl", "SCCl", "SCDl", "SCEl"]);

  function fail(message) { throw new Error(message); }
  function clamp16(value) { return Math.max(-32768, Math.min(32767, value)); }
  function readU32(view, offset) { return view.getUint32(offset, true); }
  function sig(bytes, offset) {
    return String.fromCharCode(bytes[offset], bytes[offset + 1], bytes[offset + 2], bytes[offset + 3]);
  }

  function parseMus(input) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const sections = [];
    let sectionStart = 0;

    while (sectionStart < bytes.length) {
      if (sig(bytes, sectionStart) !== "SCHl")
        fail("Esperava SCHl no offset 0x" + sectionStart.toString(16) + ".");
      let offset = sectionStart;
      const chunks = [];
      let ended = false;

      while (offset + 8 <= bytes.length) {
        const id = sig(bytes, offset);
        if (!CHUNKS.has(id)) fail("Chunk desconhecido " + id + " no offset 0x" + offset.toString(16) + ".");
        const size = readU32(view, offset + 4);
        if (size < 8 || offset + size > bytes.length)
          fail("Tamanho inválido no chunk " + id + " no offset 0x" + offset.toString(16) + ".");

        const chunk = { id, offset, size };
        if (id === "SCDl") {
          if (size < 28) fail("Bloco SCDl curto demais.");
          chunk.samples = readU32(view, offset + 8);
          chunk.leftOffset = readU32(view, offset + 12);
          chunk.rightOffset = readU32(view, offset + 16);
          if (chunk.leftOffset !== 0 || chunk.rightOffset < 4 || 20 + chunk.rightOffset > size)
            fail("Offsets de canal SCDl inválidos.");
          const frames = Math.ceil(chunk.samples / FRAME_SAMPLES);
          const payloadSize = 4 + frames * FRAME_BYTES;
          if ((payloadSize + (payloadSize & 1)) !== chunk.rightOffset)
            fail("Layout de canais SCDl não corresponde ao formato EA-XA PS2 esperado.");
        }
        chunks.push(chunk);
        offset += size;
        if (id === "SCEl") { ended = true; break; }
      }
      if (!ended) fail("Seção SCHl sem chunk SCEl.");

      let next = bytes.length;
      for (let i = offset; i + 4 <= bytes.length; i++) {
        if (sig(bytes, i) === "SCHl") { next = i; break; }
      }
      for (let i = offset; i < next; i++) {
        if (bytes[i] !== 0) fail("Dados inesperados entre seções no offset 0x" + i.toString(16) + ".");
      }
      const audio = chunks.filter(c => c.id === "SCDl");
      const samples = audio.reduce((sum, c) => sum + c.samples, 0);
      sections.push({
        index: sections.length,
        start: sectionStart,
        end: next,
        chunks,
        audioBlocks: audio.length,
        samples,
        duration: samples / 36000
      });
      sectionStart = next;
    }
    if (!sections.length) fail("Nenhuma seção SCHl encontrada.");
    return { bytes, sections };
  }

  function extractSection(input, sectionIndex) {
    const parsed = parseMus(input);
    const section = parsed.sections[sectionIndex];
    if (!section) fail("Número de seção fora do intervalo.");
    const lastChunk = section.chunks[section.chunks.length - 1];
    if (!lastChunk || lastChunk.id !== "SCEl")
      fail("A seção selecionada não terminou corretamente em SCEl.");
    return parsed.bytes.slice(section.start, lastChunk.offset + lastChunk.size);
  }

  function readPcmWav(input) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (bytes.length < 44 || sig(bytes, 0) !== "RIFF" || sig(bytes, 8) !== "WAVE")
      fail("O arquivo de áudio precisa ser WAV PCM.");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    let offset = 12, channels = 0, rate = 0, bits = 0, format = 0, dataStart = -1, dataSize = 0;
    while (offset + 8 <= bytes.length) {
      const id = sig(bytes, offset);
      const size = readU32(view, offset + 4);
      const body = offset + 8;
      if (body + size > bytes.length) fail("Chunk WAV truncado.");
      if (id === "fmt ") {
        if (size < 16) fail("Cabeçalho fmt WAV incompleto.");
        format = view.getUint16(body, true);
        channels = view.getUint16(body + 2, true);
        rate = view.getUint32(body + 4, true);
        bits = view.getUint16(body + 14, true);
      } else if (id === "data") {
        dataStart = body; dataSize = size; break;
      }
      offset = body + size + (size & 1);
    }
    if (format !== 1 || (channels !== 1 && channels !== 2) || bits !== 16)
      fail("Use WAV PCM16 mono ou estéreo.");
    if (rate !== 36000) fail("A taxa do WAV precisa ser exatamente 36.000 Hz.");
    if (dataStart < 0 || dataSize % (channels * 2) !== 0) fail("Dados PCM WAV inválidos.");
    const samples = dataSize / (channels * 2);
    const left = new Int16Array(samples), right = channels === 2 ? new Int16Array(samples) : left;
    const pcm = new DataView(bytes.buffer, bytes.byteOffset + dataStart, dataSize);
    for (let i = 0; i < samples; i++) {
      left[i] = pcm.getInt16(i * channels * 2, true);
      if (channels === 2) right[i] = pcm.getInt16((i * channels + 1) * 2, true);
    }
    return { channels: [left, right], samples, sourceChannels: channels };
  }

  function decodeValue(nibble, shift, c1, c2, h1, h2) {
    const signed = nibble < 8 ? nibble : nibble - 16;
    const expanded = (signed << 28) >> (shift + 8);
    return clamp16((expanded + c1 * h1 + c2 * h2 + 128) >> 8);
  }

  function encodeFrame(samples, h1, h2) {
    const padded = new Int16Array(FRAME_SAMPLES);
    padded.set(samples);
    let best = null;
    for (let predictor = 0; predictor < 4; predictor++) {
      const c1 = COEF1[predictor], c2 = COEF2[predictor];
      for (let shift = 0; shift < 16; shift++) {
        let a = h1, b = h2, error = 0;
        const nibbles = new Uint8Array(FRAME_SAMPLES);
        const step = Math.pow(2, 12 - shift);
        for (let i = 0; i < FRAME_SAMPLES; i++) {
          const predicted = (c1 * a + c2 * b + 128) >> 8;
          let q = Math.round((padded[i] - predicted) / step);
          q = Math.max(-8, Math.min(7, q));
          const nibble = q & 15;
          const decoded = decodeValue(nibble, shift, c1, c2, a, b);
          error += (padded[i] - decoded) * (padded[i] - decoded);
          nibbles[i] = nibble;
          b = a; a = decoded;
        }
        if (!best || error < best.error)
          best = { error, predictor, shift, nibbles, h1: a, h2: b };
      }
    }
    const frame = new Uint8Array(FRAME_BYTES);
    frame[0] = (best.predictor << 4) | best.shift;
    for (let i = 0; i < 14; i++)
      frame[i + 1] = (best.nibbles[i * 2] << 4) | best.nibbles[i * 2 + 1];
    return { frame, h1: best.h1, h2: best.h2 };
  }

  function encodeChannel(samples, startHistory) {
    let h1 = startHistory[0], h2 = startHistory[1];
    const frames = new Uint8Array(Math.ceil(samples.length / FRAME_SAMPLES) * FRAME_BYTES);
    let out = 0;
    for (let pos = 0; pos < samples.length; pos += FRAME_SAMPLES) {
      const result = encodeFrame(samples.subarray(pos, Math.min(pos + FRAME_SAMPLES, samples.length)), h1, h2);
      frames.set(result.frame, out); out += FRAME_BYTES;
      h1 = result.h1; h2 = result.h2;
    }
    const payloadLength = 4 + frames.length;
    const paddedLength = payloadLength + (payloadLength & 1);
    const payload = new Uint8Array(paddedLength);
    const view = new DataView(payload.buffer);
    view.setInt16(0, startHistory[0], true);
    view.setInt16(2, startHistory[1], true);
    payload.set(frames, 4);
    return { payload, history: [h1, h2] };
  }

  function makeScdlBlock(left, right, startHistories) {
    const count = left.length;
    if (!count || right.length !== count) fail("Os canais precisam ter o mesmo número de amostras.");
    const l = encodeChannel(left, startHistories[0]);
    const r = encodeChannel(right, startHistories[1]);
    const headerSize = 20;
    const blockSize = headerSize + l.payload.length + r.payload.length;
    const block = new Uint8Array(blockSize);
    const view = new DataView(block.buffer);
    block.set([83, 67, 68, 108], 0); // SCDl
    view.setUint32(4, blockSize, true);
    view.setUint32(8, count, true);
    view.setUint32(12, 0, true);
    view.setUint32(16, l.payload.length, true);
    block.set(l.payload, 20);
    block.set(r.payload, 20 + l.payload.length);
    return { block, histories: [l.history, r.history] };
  }

  async function replaceSection(musInput, wavInput, sectionIndex, onProgress) {
    const parsed = parseMus(musInput);
    const wav = readPcmWav(wavInput);
    const replaceAll = sectionIndex === -1;
    const selectedSections = replaceAll ? parsed.sections : [parsed.sections[sectionIndex]];
    if (!selectedSections.length || selectedSections.some(section => !section))
      fail("Número de seção fora do intervalo.");
    const totalNeeded = selectedSections.reduce((sum, section) => sum + section.samples, 0);
    // vgmstream pode arredondar alguns samples ao exportar muitas seções em um WAV único.
    // Corrige somente diferenças minúsculas (até 10 ms); diferenças maiores continuam sendo erro.
    const SAMPLE_TOLERANCE = 360;
    const sampleDifference = totalNeeded - wav.samples;
    let adjustedSamples = 0;
    if (sampleDifference !== 0 && Math.abs(sampleDifference) <= SAMPLE_TOLERANCE) {
      const adjustedChannels = wav.channels.map(channel => {
        const adjusted = new Int16Array(totalNeeded);
        adjusted.set(channel.subarray(0, totalNeeded));
        if (sampleDifference > 0 && channel.length > 0) {
          // Repete o último valor por poucos samples para evitar um corte brusco no fim.
          adjusted.fill(channel[channel.length - 1], channel.length);
        }
        return adjusted;
      });
      wav.channels = adjustedChannels;
      wav.samples = totalNeeded;
      adjustedSamples = sampleDifference;
    } else if (sampleDifference !== 0) {
      const expectedDuration = totalNeeded / 36000, actualDuration = wav.samples / 36000;
      fail((replaceAll ? "A trilha completa precisa" : "A seção precisa") + " de " +
        totalNeeded.toLocaleString("pt-BR") + " amostras (" + expectedDuration.toFixed(3) +
        " s), mas o WAV tem " + wav.samples.toLocaleString("pt-BR") + " (" +
        actualDuration.toFixed(3) + " s). " +
        (replaceAll ? "Confira se o WAV corresponde à trilha completa." :
          "Se esse WAV contém a trilha inteira, selecione 'Todas as seções (trilha completa)'."));
    }
    const allBlocks = selectedSections.map(section => section.chunks.filter(c => c.id === "SCDl"));
    if (allBlocks.some(blocks => !blocks.length)) fail("Uma das seções selecionadas não possui áudio SCDl.");
    const totalBlocks = allBlocks.reduce((sum, blocks) => sum + blocks.length, 0);
    const channels = wav.channels, output = new Uint8Array(parsed.bytes);
    let cursor = 0, completed = 0;
    for (let s = 0; s < selectedSections.length; s++) {
      const histories = [[0, 0], [0, 0]], blocks = allBlocks[s];
      for (let i = 0; i < blocks.length; i++) {
        const chunk = blocks[i], count = chunk.samples;
        const left = channels[0].subarray(cursor, cursor + count);
        const right = channels[1].subarray(cursor, cursor + count);
        const result = makeScdlBlock(left, right, histories);
        if (result.block.length !== chunk.size)
          fail("O bloco da seção " + (selectedSections[s].index + 1) + ", número " + (i + 1) +
            " mudou de tamanho (" + chunk.size + " → " + result.block.length +
            "). Não gravei o arquivo para evitar corromper o MUS.");
        output.set(result.block, chunk.offset);
        histories[0][0] = result.histories[0][0]; histories[0][1] = result.histories[0][1];
        histories[1][0] = result.histories[1][0]; histories[1][1] = result.histories[1][1];
        cursor += count; completed++;
        if (onProgress) onProgress(completed, totalBlocks);
        if ((completed & 3) === 0) await new Promise(resolve => setTimeout(resolve, 0));
      }
    }
    const check = parseMus(output);
    if (check.sections.length !== parsed.sections.length || output.length !== parsed.bytes.length)
      fail("A verificação final da estrutura MUS falhou.");
    return { bytes: output, blocks: totalBlocks, samples: totalNeeded, duration: totalNeeded / 36000,
      sections: selectedSections.length, adjustedSamples };
  }

  const api = { parseMus, extractSection, readPcmWav, encodeFrame, makeScdlBlock, replaceSection };
  root.EAMus = api;
  if (typeof module !== "undefined" && module.exports) module.exports = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
