/* Def Jam: Fight for NY PS2 - SCHl / EA-XA V2 DAT replacement.
 * Preserves original clip layout, SCDl sizes, frame types, headers and trailing bytes.
 */
(function (root) {
  'use strict';
  const FRAME=28, PCM=0xEE, C1=[0,240,460,392], C2=[0,0,-208,-220];
  const u32=(b,p)=>(b[p]|b[p+1]<<8|b[p+2]<<16|b[p+3]<<24)>>>0;
  const s16=v=>Math.max(-32768,Math.min(32767,v|0));
  const sig=(b,p)=>String.fromCharCode(b[p],b[p+1],b[p+2],b[p+3]);
  const findSig=(b,name,from)=>{for(let i=from;i<=b.length-4;i++)if(sig(b,i)===name)return i;return -1;};
  function readTags(b,p,end){
    const tags={};
    while(p<end){const t=b[p++];if(t===255)break;if(t===252||t===253||t===254)continue;
      if(p>=end)throw Error('Cabeçalho SCHl incompleto.');
      const n=b[p++];if(n>4||p+n>end)throw Error('Tag SCHl inválida.');
      let v=0;for(let i=0;i<n;i++)v=v*256+b[p++];tags[t]=v;
    }return tags;
  }
  function parseDat(input){
    const b=input instanceof Uint8Array?input:new Uint8Array(input),clips=[];let cursor=0,trailingOffset=b.length;
    while(true){
      while(cursor<b.length&&b[cursor]===0)cursor++;
      const start=findSig(b,'SCHl',cursor);if(start<0){trailingOffset=cursor;break;}
      if(start!==cursor)throw Error('Dados inesperados entre trechos de áudio.');
      if(start+8>b.length)throw Error('SCHl truncado.');
      const hs=u32(b,start+4),he=start+hs;
      if(hs<16||he>b.length||String.fromCharCode(b[start+8],b[start+9])!=='PT')throw Error('Cabeçalho SCHl inválido.');
      const platform=b[start+10],tags=readTags(b,start+12,he);
      const version=tags[0x80],codec=tags[0xA0],rate=tags[0x84]||22050;
      const channels=tags[0x82]||1,samplesDeclared=tags[0x85];
      if(platform!==5||version!==3||codec!==10||channels!==1||rate!==24000||!samplesDeclared)
        throw Error('Formato não reconhecido: esperado PS2 / EA-XA V2 / mono / 24 kHz.');
      let p=he;if(sig(b,p)!=='SCCl')throw Error('SCCl ausente no trecho '+clips.length+'.');
      const scclSize=u32(b,p+4);if(scclSize<12||p+scclSize>b.length)throw Error('SCCl inválido.');
      const expectedBlocks=u32(b,p+8);p+=scclSize;
      const blocks=[];let total=0,pcmFrames=0,adpcmFrames=0;
      while(p+8<=b.length&&sig(b,p)!=='SCEl'){
        if(sig(b,p)!=='SCDl')throw Error('Bloco inesperado em 0x'+p.toString(16)+'.');
        const size=u32(b,p+4),samples=u32(b,p+8);if(size<16||p+size>b.length)throw Error('SCDl inválido.');
        const payload=p+16+u32(b,p+12);if(payload>p+size)throw Error('Offset de canal inválido.');
        let fp=payload;const frames=[],count=Math.ceil(samples/FRAME);
        for(let f=0;f<count;f++){
          if(fp>=p+size)throw Error('Quadro de áudio incompleto.');
          const raw=b[fp]===PCM,fs=raw?61:15;
          if(fp+fs>p+size)throw Error('Quadro EA-XA ultrapassa o bloco.');
          if(!raw&&((b[fp]>>>4)>3||(b[fp]&15)>12))throw Error('Quadro EA-XA inválido.');
          frames.push({offset:fp,pcm:raw});if(raw)pcmFrames++;else adpcmFrames++;fp+=fs;
        }
        blocks.push({offset:p,size,samples,frames});total+=samples;p+=size;
      }
      if(sig(b,p)!=='SCEl')throw Error('SCEl ausente no trecho '+clips.length+'.');
      const es=u32(b,p+4);if(es<8||p+es>b.length)throw Error('SCEl inválido.');p+=es;
      if(total!==samplesDeclared)throw Error('Amostras do trecho '+clips.length+' não conferem.');
      if(blocks.length!==expectedBlocks)throw Error('Quantidade de blocos não confere com SCCl.');
      clips.push({start,end:p,samples:samplesDeclared,blocks,pcmFrames,adpcmFrames});
      cursor=p;while(cursor<b.length&&b[cursor]===0)cursor++;
      if(cursor>=b.length){trailingOffset=b.length;break;}
      if(sig(b,cursor)!=='SCHl'){trailingOffset=cursor;break;}
    }
    if(!clips.length)throw Error('Nenhum trecho SCHl foi encontrado.');
    const totalSamples=clips.reduce((n,c)=>n+c.samples,0);
    return {bytes:b.length,clips,totalSamples,totalBlocks:clips.reduce((n,c)=>n+c.blocks.length,0),
      pcmFrames:clips.reduce((n,c)=>n+c.pcmFrames,0),adpcmFrames:clips.reduce((n,c)=>n+c.adpcmFrames,0),
      trailingBytes:b.length-trailingOffset,trailingPaddingBytes:trailingOffset-clips[clips.length-1].end};
  }
  function roundEven(x){const f=Math.floor(x),r=x-f;return r<.5?f:r>.5?f+1:(f%2===0?f:f+1);}
  function encodeFrame(x,h1,h2){
    let best=Infinity,bf=0,bs=0,bn=null;const work=new Int8Array(FRAME);
    for(let f=0;f<4;f++)for(let sh=0;sh<=12;sh++){
      const step=2**(20-sh);let a=h1,b=h2,err=0;
      for(let i=0;i<FRAME;i++){
        let q=roundEven((x[i]*256-C1[f]*a-C2[f]*b)/step);q=Math.max(-8,Math.min(7,q));
        const y=s16((q*step+C1[f]*a+C2[f]*b)>>8),d=y-x[i];err+=d*d;work[i]=q;b=a;a=y;
      }
      if(err<best){best=err;bf=f;bs=sh;bn=work.slice();}
    }
    const bytes=new Uint8Array(15);bytes[0]=(bf<<4)|bs;
    for(let i=0;i<14;i++)bytes[i+1]=((bn[2*i]&15)<<4)|(bn[2*i+1]&15);
    let a=h1,b=h2,step=2**(20-bs);
    for(let i=0;i<FRAME;i++){const y=s16((bn[i]*step+C1[bf]*a+C2[bf]*b)>>8);b=a;a=y;}
    return {bytes,h1:a,h2:b};
  }
  function writePcm(out,p,x){
    out[p]=PCM;const h1=x[27],h2=x[26];
    out[p+1]=(h1>>8)&255;out[p+2]=h1&255;out[p+3]=(h2>>8)&255;out[p+4]=h2&255;
    for(let i=0;i<FRAME;i++){const v=x[i]&65535;out[p+5+2*i]=v>>8;out[p+6+2*i]=v&255;}
    return {h1,h2};
  }
  function encodeDat(original,samples){
    const src=original instanceof Uint8Array?original:new Uint8Array(original),info=parseDat(src);
    if(samples.length<info.totalSamples)throw Error('Áudio interno menor que a duração necessária.');
    const out=src.slice();let cursor=0;
    for(const clip of info.clips){let h1=0,h2=0;
      for(const block of clip.blocks){let local=0;
        for(const frame of block.frames){const x=new Int16Array(FRAME);
          for(let i=0;i<FRAME;i++)x[i]=local+i<block.samples?(samples[cursor+local+i]||0):0;
          if(frame.pcm){const h=writePcm(out,frame.offset,x);h1=h.h1;h2=h.h2;}
          else{const e=encodeFrame(x,h1,h2);out.set(e.bytes,frame.offset);h1=e.h1;h2=e.h2;}
          local+=FRAME;
        }cursor+=block.samples;
      }
    }
    if(cursor!==info.totalSamples||out.length!==src.length)throw Error('Falha ao reconstruir o DAT.');
    return {data:out,info};
  }
  function parseWav(buffer){
    const v=new DataView(buffer),ascii=(p)=>String.fromCharCode(v.getUint8(p),v.getUint8(p+1),v.getUint8(p+2),v.getUint8(p+3));
    if(ascii(0)!=='RIFF'||ascii(8)!=='WAVE')throw Error('O arquivo não é WAV válido.');
    let p=12,fmt=null,data=null;
    while(p+8<=buffer.byteLength){const id=ascii(p),size=v.getUint32(p+4,true),s=p+8;if(s+size>buffer.byteLength)throw Error('Chunk WAV incompleto.');
      if(id==='fmt ')fmt={format:v.getUint16(s,true),channels:v.getUint16(s+2,true),rate:v.getUint32(s+4,true),bits:v.getUint16(s+14,true)};
      if(id==='data'){data={start:s,size};break;}p=s+size+(size&1);
    }
    if(!fmt||!data||fmt.format!==1||fmt.channels!==1||fmt.bits!==16||fmt.rate!==36000||data.size%2)
      throw Error('Use WAV PCM 16-bit, mono, 36.000 Hz.');
    const out=new Int16Array(data.size/2);for(let i=0;i<out.length;i++)out[i]=v.getInt16(data.start+2*i,true);return out;
  }
  function resampleLinear(input,length){
    const out=new Int16Array(length),ratio=input.length/length;
    for(let i=0;i<length;i++){const p=i*ratio,l=Math.floor(p),f=p-l,a=input[Math.min(l,input.length-1)],b=input[Math.min(l+1,input.length-1)];out[i]=s16(Math.round(a+(b-a)*f));}
    return out;
  }
  function fitSamples(input,required){const out=new Int16Array(required);out.set(input.subarray(0,Math.min(input.length,required)));
    return {samples:out,trimmed:Math.max(0,input.length-required),silence:Math.max(0,required-input.length)};}
  const api={parseDat,encodeDat,parseWav,resampleLinear,fitSamples};
  if(typeof module!=='undefined'&&module.exports)module.exports=api;root.EADatConverter=api;
})(typeof globalThis!=='undefined'?globalThis:this);
