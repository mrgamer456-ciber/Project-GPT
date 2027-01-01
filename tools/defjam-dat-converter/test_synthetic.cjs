const assert=require('node:assert/strict');
const C=require('./ea_dat_converter.js');
const le32=n=>[n&255,(n>>>8)&255,(n>>>16)&255,(n>>>24)&255];
const chunk=(id,body)=>[...Buffer.from(id),...le32(body.length+8),...body];
function pcmFrame(x){const out=[0xEE],h1=x[27],h2=x[26];for(const v of [h1,h2,...x])out.push((v>>8)&255,v&255);return out;}
function makeDat(){
 const header=[...Buffer.from('SCHl'),...le32(36),...Buffer.from([0x50,0x54,5,0,6,1,0x65,0xFD,0x80,1,3,0x85,1,112,0x84,2,0x5D,0xC0,0xA0,1,10,0x8C,1,4,0xFF,0,0,0])];
 const frames=[];
 for(let f=0;f<4;f++)frames.push(Array.from({length:28},(_,i)=>Math.round(Math.sin((f*28+i)/5)*12000)));
 const payload=[...pcmFrame(frames[0]),...pcmFrame(frames[1]),...new Array(15).fill(0),...new Array(15).fill(0)];
 const data=chunk('SCDl',[...le32(112),...le32(0),...payload]);
 return new Uint8Array([...header,...chunk('SCCl',le32(1)),...data,...chunk('SCEl',[]),...new Array(12).fill(0),...Buffer.from('TAIL')]);
}
const src=makeDat(),before=C.parseDat(src);
assert.equal(before.clips.length,1);assert.equal(before.totalSamples,112);
const pcm=Int16Array.from({length:112},(_,i)=>Math.round(Math.sin(i/7)*15000));
const result=C.encodeDat(src,pcm),after=C.parseDat(result.data);
assert.equal(result.data.length,src.length);assert.equal(after.totalSamples,112);
assert.equal(after.clips[0].blocks[0].frames.map(f=>f.pcm?'P':'A').join(''),'PPAA');
for(let i=0;i<4;i++)assert.equal(result.data[result.data.length-4+i],src[src.length-4+i]);
console.log('SYNTHETIC DAT PASS',JSON.stringify({bytes:src.length,frames:'PPAA',samples:112}));
