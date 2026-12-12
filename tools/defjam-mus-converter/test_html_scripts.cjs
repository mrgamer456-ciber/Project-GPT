const fs = require("node:fs");
const html = fs.readFileSync("index.html", "utf8");
const scripts = [...html.matchAll(/<script(?:\\s[^>]*)?>([\\s\\S]*?)<\\/script>/gi)]
  .map(match => match[1].trim()).filter(Boolean);
if (scripts.length < 2) throw new Error("Expected the converter's inline scripts.");
for (let i = 0; i < scripts.length; i++) {
  try { new Function(scripts[i]); }
  catch (error) { throw new Error("Inline script " + (i + 1) + " has invalid JavaScript: " + error.message); }
}
if (!html.includes('./lame.min.js')) throw new Error("Local LAME encoder is not included.");
if (!html.includes('outRate=44100')) throw new Error("MP3 resampling for unsupported game sample rates is missing.");
console.log("Converter HTML scripts passed syntax checks.");
