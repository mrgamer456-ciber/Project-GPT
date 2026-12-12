const fs = require("node:fs");
const html = fs.readFileSync("index.html", "utf8");
const scripts = html.split("<script").slice(1).map(part => {
  const start = part.indexOf(">") + 1;
  const end = part.indexOf("</script>");
  return start > 0 && end >= start ? part.slice(start, end).trim() : "";
}).filter(Boolean);
if (scripts.length < 2) throw new Error("Expected the converter's inline scripts.");
for (let i = 0; i < scripts.length; i++) {
  try { new Function(scripts[i]); }
  catch (error) { throw new Error("Inline script " + (i + 1) + " has invalid JavaScript: " + error.message); }
}
if (!html.includes("MUS → WAV")) throw new Error("MUS-to-WAV interface is missing.");
if (!html.includes("EAMus.extractSection")) throw new Error("Individual SCHl section extraction is missing.");
if (!html.includes("input.asf")) throw new Error("EA SCHl compatibility extension is missing.");
if (!html.includes("audio/wav")) throw new Error("WAV output is missing.");
if (!html.includes("function parseEABank")) throw new Error("EA BNKl bank detection is missing.");
if (!html.includes('id="bankSource"') || !html.includes('id="bankWavs"')) throw new Error("LOADING0 eight-WAV input UI is missing.");
if (!html.includes("EABank.replaceTracks")) throw new Error("LOADING0 BNKl rebuild action is missing.");
if (!html.includes("ea_bnk_browser.js")) throw new Error("EA BNKl encoder script is not loaded.");
if (!html.includes("['-S','0'")) throw new Error("All-subsong BNK extraction is missing.");
if (!html.includes("function makeZip")) throw new Error("Multi-track WAV ZIP export is missing.");
if (html.includes("wavToMp3")) throw new Error("Old MP3 conversion code should be removed.");
console.log("Converter HTML scripts passed syntax checks.");
