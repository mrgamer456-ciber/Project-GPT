const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const C=require('./ea_dat_converter.js');
const root=path.resolve(__dirname,'../..');
const dat=fs.readFileSync(path.join(root,'def-jam-projeto/533.dat'));
const wav=fs.readFileSync(path.join(root,'def-jam-projeto/533.wav'));
const info=C.parseDat(new Uint8Array(dat));
assert.equal(info.clips.length,49);
assert.equal(info.totalBlocks,1212);
assert.equal(info.totalSamples,1901675);
assert.equal(info.pcmFrames,194);
assert.equal(info.adpcmFrames,67748);
assert.equal(info.trailingBytes,280);
const input=C.parseWav(wav.buffer.slice(wav.byteOffset,wav.byteOffset+wav.byteLength));
assert.equal(input.length,2851548);
const resampled=C.resampleLinear(input,Math.ceil(input.length*2/3));
assert.equal(resampled.length,1901032);
const fitted=C.fitSamples(resampled,info.totalSamples);
assert.equal(fitted.silence,643);
assert.equal(fitted.trimmed,0);
const start=Date.now();
const encoded=C.encodeDat(new Uint8Array(dat),fitted.samples);
const elapsed=Date.now()-start;
assert.equal(encoded.data.length,dat.length);
const after=C.parseDat(encoded.data);
assert.equal(after.clips.length,49);
assert.equal(after.totalBlocks,1212);
assert.equal(after.totalSamples,1901675);
assert.equal(after.pcmFrames,194);
assert.equal(after.adpcmFrames,67748);
assert.equal(after.trailingBytes,280);
// Frame markers and all non-audio bytes must remain exactly where they were.
const audioByte=new Uint8Array(dat.length);
for(let ci=0;ci<info.clips.length;ci++){
 const a=info.clips[ci],b=after.clips[ci];
 assert.equal(a.blocks.length,b.blocks.length);
 for(let bi=0;bi<a.blocks.length;bi++){
  const ab=a.blocks[bi],bb=b.blocks[bi];
  assert.equal(ab.size,bb.size);assert.equal(ab.samples,bb.samples);
  assert.equal(ab.frames.length,bb.frames.length);
  for(let fi=0;fi<ab.frames.length;fi++){
   const af=ab.frames[fi],bf=bb.frames[fi],size=af.pcm?61:15;
   assert.equal(af.pcm,bf.pcm);audioByte.fill(1,af.offset,af.offset+size);
  }
 }
}
for(let i=0;i<dat.length;i++)if(!audioByte[i])assert.equal(encoded.data[i],dat[i],'non-audio byte changed at '+i);
// Decode every generated ADPCM frame using vgmstream's integer EA-XA V2 equation.
const c1=[0,240,460,392],c2=[0,0,-208,-220],clamp=v=>Math.max(-32768,Math.min(32767,v));
for(const clip of after.clips){let h1=0,h2=0;
 for(const block of clip.blocks)for(const frame of block.frames){
  const p=frame.offset;
  if(frame.pcm){h1=(encoded.data[p+1]<<8)|encoded.data[p+2];if(h1&0x8000)h1-=65536;h2=(encoded.data[p+3]<<8)|encoded.data[p+4];if(h2&0x8000)h2-=65536;}
  else{
   const header=encoded.data[p],f=header>>>4,shift=header&15,step=2**(20-shift);
   for(let j=0;j<28;j++){let n=(encoded.data[p+1+(j>>1)]>>(j%2?0:4))&15;if(n&8)n-=16;
    const y=clamp((n*step+c1[f]*h1+c2[f]*h2)>>8);h2=h1;h1=y;}
  }
 }
}
console.log('REAL 533.DAT PASS',JSON.stringify({clips:after.clips.length,blocks:after.totalBlocks,samples:after.totalSamples,pcmFrames:after.pcmFrames,adpcmFrames:after.adpcmFrames,bytes:encoded.data.length,silencePadded:fitted.silence,encodeMs:elapsed}));
