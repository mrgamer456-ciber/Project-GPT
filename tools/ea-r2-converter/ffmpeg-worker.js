import { CORE_URL, FFMessageType } from "./ffmpeg-const.js";
import { ERROR_UNKNOWN_MESSAGE_TYPE, ERROR_NOT_LOADED, ERROR_IMPORT_FAILURE } from "./ffmpeg-errors.js";

let ffmpeg;

async function load(config = {}) {
  let coreURL = config.coreURL || CORE_URL;
  const wasmURL = config.wasmURL || coreURL.replace(/ffmpeg-core\.js(?:#.*)?$/g, "ffmpeg-core.wasm");
  const workerURL = config.workerURL || coreURL.replace(/ffmpeg-core\.js(?:#.*)?$/g, "ffmpeg-core.worker.js");

  try {
    importScripts(coreURL);
  } catch {
    // Module workers must load the ESM build of ffmpeg-core.
    if (coreURL.includes("/umd/")) coreURL = coreURL.replace("/umd/", "/esm/");
    self.createFFmpegCore = (await import(/* webpackIgnore: true */ coreURL)).default;
    if (!self.createFFmpegCore) throw ERROR_IMPORT_FAILURE;
  }

  ffmpeg = await self.createFFmpegCore({
    mainScriptUrlOrBlob: `${coreURL}#${btoa(JSON.stringify({ wasmURL, workerURL }))}`
  });
  ffmpeg.setLogger(data => self.postMessage({ type: FFMessageType.LOG, data }));
  ffmpeg.setProgress(data => self.postMessage({ type: FFMessageType.PROGRESS, data }));
  return true;
}

self.onmessage = async ({ data: { id, type, data } }) => {
  try {
    let result;
    if (type !== FFMessageType.LOAD && !ffmpeg) throw ERROR_NOT_LOADED;
    switch (type) {
      case FFMessageType.LOAD:
        result = await load(data);
        break;
      case FFMessageType.EXEC:
        ffmpeg.setTimeout(data.timeout ?? -1);
        ffmpeg.exec(...data.args);
        result = ffmpeg.ret;
        ffmpeg.reset();
        break;
      case FFMessageType.WRITE_FILE:
        ffmpeg.FS.writeFile(data.path, data.data);
        result = true;
        break;
      case FFMessageType.READ_FILE:
        result = ffmpeg.FS.readFile(data.path, { encoding: data.encoding });
        break;
      default:
        throw ERROR_UNKNOWN_MESSAGE_TYPE;
    }
    const transfer = result instanceof Uint8Array ? [result.buffer] : [];
    self.postMessage({ id, type, data: result }, transfer);
  } catch (e) {
    self.postMessage({ id, type: FFMessageType.ERROR, data: String(e?.message || e) });
  }
};
