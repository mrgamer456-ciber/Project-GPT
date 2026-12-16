/* MPC container reader + EA SCHl/SCDl decoder for Project-GPT. */
(()=>{"use strict";
const $=id=>document.getElementById(id);
let source=null,video=null,audioWav=null,base="cutscene",fps=29.97,ffmpeg=null,ffmpegScriptPromise=null;
const known=new Set(["MPCh","SCHl","SCCl","SCDl","SCEl","SCEl","SCCn","SHdr","SEND","SBlk"]);
const sig=(b,o)=>String.fromCharCode(b[o],b[o+1],b[o+2],b[o+3]);
const u32=(v,o)=>v.getUint32(o,true);
const fmt=n=>n.toLocaleString("pt-BR");
function reset(){video=audioWav=null;["chunks","audioChunks","skipped","streamSize","resolution","fps"].forEach(k=>$(k).textContent="—");if($("diagnostic"))$("diagnostic").textContent="Nenhum diagnóstico ainda.";["downloadM2v","downloadMpg","downloadWav","downloadMp4"].forEach(k=>$(k).disabled=true);}
$("file").addEventListener("change",()=>{source=$("file").files[0]||null;base=source?source.name.replace(/\.mpc$/i,""):"cutscene";reset();$("fileName").textContent=source?source.name:"—";$("fileSize").textContent=source?(source.size/1048576).toFixed(2)+" MB":"—";$("analyze").disabled=!source;$("status").className="status";$("status").textContent=source?"Arquivo carregado. Toque em Analisar MPC.":"Aguardando arquivo MPC…";});
function sequenceInfo(b){for(let i=0;i+8<b.length;i++)if(b[i]===0&&b[i+1]===0&&b[i+2]===1&&b[i+3]===0xb3){let w=(b[i+4]<<4)|(b[i+5]>>4),h=((b[i+5]&15)<<8)|b[i+6],r=b[i+7]&15;const rates={1:24000/1001,2:24,3:25,4:30000/1001,5:30,6:50,7:60000/1001,8:60};return{w,h,fps:rates[r]||29.97};}return null;}
function readContainer(b){
 const view=new DataView(b.buffer,b.byteOffset,b.byteLength),videos=[],audioSections=[],other={};let p=0,guard=0;
 while(p+8<=b.length&&guard++<200000){
  const id=sig(b,p),size=u32(view,p+4);
  if(size<8||p+size>b.length)throw Error("Tamanho inválido no bloco "+id+" no offset 0x"+p.toString(16)+".");
  if(id==="MPCh"){
   const payload=b.subarray(p+8,p+size);if(!payload.length)throw Error("Bloco MPCh vazio.");videos.push(payload);p+=size;continue;
  }
  if(["SCHl","SCCl","SCDl","SCEl"].includes(id)){
   // Alguns MPC armazenam os blocos EA como chunks irmãos no nível principal,
   // não como subchunks encapsulados dentro de SCHl. Agrupamos a sequência contígua.
   const sectionStart=p;
   while(p+8<=b.length&&["SCHl","SCCl","SCDl","SCEl"].includes(sig(b,p))){
    const sub=sig(b,p),subSize=u32(view,p+4);
    if(subSize<8||p+subSize>b.length)throw Error("Chunk de áudio "+sub+" inválido no offset 0x"+p.toString(16)+".");
    p+=subSize;
    if(sub==="SCEl")break;
   }
   audioSections.push(b.slice(sectionStart,p));continue;
  }
  other[id]=(other[id]||0)+1;p+=size;
 }
 if(!videos.length)throw Error("Nenhum bloco MPCh encontrado.");
 if(p<b.length){for(let i=p;i<b.length;i++)if(b[i]!==0)throw Error("Dados finais não reconhecidos no offset 0x"+i.toString(16)+".");}
 return{videos,audioSections,other};
}
function decodeNibble(bytes,offset,samples,history){
 const out=new Float32Array(samples);let h1=history[0],h2=history[1],pos=0;
 const c1=[0,240,460,392],c2=[0,0,-208,-220],frames=Math.ceil(samples/28);
 for(let f=0;f<frames;f++){if(offset+15>bytes.length)throw Error("Dados EA ADPCM incompletos.");const head=bytes[offset++],pred=head>>4,shift=head&15;if(pred>3||shift>12)throw Error("Parâmetro EA ADPCM inválido.");for(let j=0;j<28&&pos<samples;j++){const v=bytes[offset+(j>>1)],n=(j&1)?v&15:v>>4,s=n<8?n:n-16,expanded=(s<<28)>>(shift+8),decoded=Math.max(-32768,Math.min(32767,(expanded+c1[pred]*h1+c2[pred]*h2+128)>>8));out[pos++]=decoded/32768;h2=h1;h1=decoded;}offset+=14;}
 return out;
}
function audioDiagnostics(sections){
 return sections.slice(0,3).map((s,index)=>{
  const v=new DataView(s.buffer,s.byteOffset,s.byteLength),size=s.length>=8?u32(v,4):0;
  const sigs=["PATl","TMpl","PT","GSTR","SCCl","SCDl","SCEl"];
  const found=[];
  for(let i=0;i+4<=Math.min(s.length,512);i++){const id=sig(s,i);if(sigs.includes(id))found.push(id+"@0x"+i.toString(16));}
  const bytes=Array.from(s.subarray(0,Math.min(160,s.length)),x=>x.toString(16).padStart(2,"0")).join(" ");
  return "Seção "+(index+1)+" | bytes="+s.length+" | SCHl.size="+size+" | marcadores: "+(found.join(", ")||"nenhum")+"\\nHEX inicial: "+bytes;
 }).join("\\n\\n");
}
function readSCHlRate(section){
 const v=new DataView(section.buffer,section.byteOffset,section.byteLength);
 if(section.length<12||sig(section,0)!=="SCHl")return null;
 const size=u32(v,4),end=Math.min(section.length,size);
 if(end<12)return null;
 // Alguns arquivos EA antigos usam PATl + TMpl em vez do patch PT/GSTR.
 // TMpl guarda a frequência como uint16 little-endian no offset +0x0A.
 for(let i=8;i+14<=end;i++){
  if(sig(section,i)==="TMpl"){
   const rate=v.getUint16(i+10,true);
   if(rate>=8000&&rate<=96000)return rate;
  }
 }
 // Cabeçalho PT: PT\x01\x00 ou PT\x00\x00. Em streams PS1 pode haver
 // uma palavra de stream de 4 bytes antes do marcador PT.
 let p=-1;
 if(sig(section,8)==="GSTR")p=16;
 else if(section[8]===0x50&&section[9]===0x54&&section[10]===0x01&&section[11]===0x00)p=12;
 else if(section[8]===0x50&&section[9]===0x54&&section[10]===0x00&&section[11]===0x00)p=12;
 else if(end>=16&&section[12]===0x50&&section[13]===0x54&&
         ((section[14]===0x01&&section[15]===0x00)||(section[14]===0x00&&section[15]===0x00)))p=16;
 // Fallback antes de desistir: alguns cabeçalhos usam PT 05 00 e
 // escapes EA que o parser TLV genérico não interpreta como tags comuns.
 // No arquivo de teste, 84 03 00 AC 44 representa 44.100 Hz.
 if(p<0){
  for(let i=12;i+5<=end;i++){
   if(section[i]===0x84&&section[i+1]===0x03){
    const rate=(section[i+2]<<16)|(section[i+3]<<8)|section[i+4];
    if(rate>=8000&&rate<=96000)return rate;
   }
  }
  return null;
 }
 while(p<end){
  const tag=section[p++];
  if(tag===0xFF||tag===0x8A)break;
  if(tag===0xFC||tag===0xFD||tag===0xFE)continue;
  if(p>=end)break;
  let len=section[p++];
  if(len===0xFF){
   if(p+4>end)break;
   len=v.getUint32(p,false);p+=4;
  }
  if(p+len>end)break;
  if(tag===0x84&&len>=1&&len<=4){
   let rate=0;for(let i=0;i<len;i++)rate=rate*256+section[p+i];
   if(rate>=8000&&rate<=96000)return rate;
  }
  p+=len;
 }
 // Fallback for EA PT headers with escaped marker bytes (for example FD 80).
 // The SCHl diagnostic can contain a valid 0x84, length 3, big-endian rate
 // even when the generic TLV walk loses alignment on an escape sequence.
 for(let i=12;i+5<=end;i++){
  if(section[i]===0x84&&section[i+1]===0x03){
   const rate=(section[i+2]<<16)|(section[i+3]<<8)|section[i+4];
   if(rate>=8000&&rate<=96000)return rate;
  }
 }
 return null;
}
function decodeSection(section,inheritedRate=null){
 const v=new DataView(section.buffer,section.byteOffset,section.byteLength);let left=[],right=[],total=0,rate=readSCHlRate(section)||inheritedRate;
 let p=0,found=false;
 while(p+8<=section.length){const id=sig(section,p),size=u32(v,p+4);if(size<8||p+size>section.length)throw Error("Chunk EA com tamanho inválido.");if(id==="SCDl"){if(size<28)throw Error("SCDl curto demais.");const samples=u32(v,p+8),rightOffset=u32(v,p+16);if(rightOffset<4||20+rightOffset>size)throw Error("Offsets de canal EA inválidos.");const rStart=p+20+rightOffset,lHist=[v.getInt16(p+20,true),v.getInt16(p+22,true)],rHist=[v.getInt16(rStart,true),v.getInt16(rStart+2,true)];left.push(decodeNibble(section,p+24,samples,lHist));right.push(decodeNibble(section,rStart+4,samples,rHist));total+=samples;found=true;}p+=size;if(id==="SCEl")break;}
 if(!found)return null;
 if(!rate)throw Error("O cabeçalho SCHl não informou a frequência original (tag 0x84). Não vou exportar WAV com tom incorreto.");
 const L=new Float32Array(total),R=new Float32Array(total);let at=0;for(let i=0;i<left.length;i++){L.set(left[i],at);R.set(right[i],at);at+=left[i].length;}return{L,R,samples:total,rate};
}
function wavBlob(L,R,rate){
 const ch=2,frames=L.length,ab=new ArrayBuffer(44+frames*4),v=new DataView(ab),put=(o,s)=>{for(let i=0;i<s.length;i++)v.setUint8(o+i,s.charCodeAt(i));};
 put(0,"RIFF");v.setUint32(4,ab.byteLength-8,true);put(8,"WAVE");put(12,"fmt ");v.setUint32(16,16,true);v.setUint16(20,1,true);v.setUint16(22,ch,true);v.setUint32(24,rate,true);v.setUint32(28,rate*4,true);v.setUint16(32,4,true);v.setUint16(34,16,true);put(36,"data");v.setUint32(40,frames*4,true);
 for(let i=0;i<frames;i++){for(let c=0;c<2;c++){let x=Math.max(-1,Math.min(1,c?R[i]:L[i]));v.setInt16(44+(i*2+c)*2,x<0?x*32768:x*32767,true);}}
 return new Blob([ab],{type:"audio/wav"});
}
function save(blob,name){const url=URL.createObjectURL(blob),a=document.createElement("a");a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),30000);}
$("analyze").addEventListener("click",async()=>{
 if(!source)return;reset();$("analyze").disabled=true;$("status").className="status";$("status").textContent="Analisando contêiner MPC, vídeo e áudio EA…";
 let parsed=null;
 try{
  const b=new Uint8Array(await source.arrayBuffer());parsed=readContainer(b);const vparts=parsed.videos;
  const total=vparts.reduce((n,x)=>n+x.length,0);video=new Uint8Array(total);let at=0;for(const x of vparts){video.set(x,at);at+=x.length;}
  const info=sequenceInfo(video);if(!info)throw Error("MPCh localizado, mas não encontrei cabeçalho de sequência MPEG-2.");fps=info.fps;
  let audioCount=0;
  if(parsed.audioSections.length){
   let decoded=[],currentRate=null;
   for(const section of parsed.audioSections){
    // Chunks EA podem ser separados por MPCh; conserva a taxa do SCHl até o SCDl.
    if(sig(section,0)==="SCHl"){
     const foundRate=readSCHlRate(section);
     if(foundRate)currentRate=foundRate;
    }
    const d=decodeSection(section,currentRate);
    if(d){decoded.push(d);audioCount++;}
   }
   if(decoded.length){const samples=decoded.reduce((n,d)=>n+d.samples,0),L=new Float32Array(samples),R=new Float32Array(samples);at=0;for(const d of decoded){L.set(d.L,at);R.set(d.R,at);at+=d.samples;}const rate=decoded[0].rate;if(decoded.some(d=>d.rate!==rate))throw Error("As seções de áudio têm frequências diferentes; exportação única interrompida para evitar mudança de tom.");audioWav=wavBlob(L,R,rate);}
  }
  $("audioChunks").textContent=fmt(audioCount);
  $("downloadM2v").disabled=false;$("downloadMpg").disabled=false;$("downloadWav").disabled=!audioWav;$("downloadMp4").disabled=!(audioWav&&video);
  $("status").className="status good";$("status").textContent="Análise concluída: "+vparts.length+" blocos de vídeo e "+audioCount+" seções de áudio EA-XA decodificadas. "+(audioWav?"Áudio original pronto em WAV.":"Não foi encontrado áudio EA-XA compatível neste MPC.")+" Vídeo: "+info.w+"×"+info.h+" a "+info.fps.toFixed(3)+" fps.";
 }catch(e){audioWav=null;if(video&&video.length){$("downloadM2v").disabled=false;$("downloadMpg").disabled=false;const info=sequenceInfo(video);$("status").className="status bad";$("status").textContent="O vídeo foi lido, mas o áudio falhou: "+e.message+"\\nVocê já pode baixar o M2V/MPG. O diagnóstico abaixo mostra os bytes reais do SCHl para corrigirmos o leitor.";}else{$("status").className="status bad";$("status").textContent="Falha na leitura: "+e.message;}if($("diagnostic"))$("diagnostic").textContent=parsed&&parsed.audioSections.length?audioDiagnostics(parsed.audioSections):"Nenhuma seção SCHl foi encontrada. Verifique se o arquivo tem blocos de áudio SCHl.";
 }finally{$("analyze").disabled=!source;}
});
$("downloadM2v").onclick=()=>video&&save(new Blob([video],{type:"video/mpeg"}),base+"_video.m2v");
$("downloadMpg").onclick=()=>video&&save(new Blob([video],{type:"video/mpeg"}),base+"_video.mpg");
$("downloadWav").onclick=()=>audioWav&&save(audioWav,base+"_audio_original.wav");
$("downloadMp4").onclick=async()=>{
 if(!video||!audioWav)return;const btn=$("downloadMp4");btn.disabled=true;
 try{
  $("status").textContent="Carregando o motor MP4 (requer internet e memória livre)…";
  if(!ffmpeg){
   if(!ffmpegScriptPromise)ffmpegScriptPromise=new Promise((ok,no)=>{const script=document.createElement("script");script.src="https://cdn.jsdelivr.net/npm/@ffmpeg/ffmpeg@0.12.10/dist/umd/ffmpeg.js";script.onload=ok;script.onerror=()=>no(Error("Não foi possível carregar a biblioteca FFmpeg."));document.head.append(script);});
   await ffmpegScriptPromise;
   const baseURL="https://cdn.jsdelivr.net/npm/@ffmpeg/core@0.12.10/dist/umd";
   const toBlobURL=async(url,type)=>{const response=await fetch(url);if(!response.ok)throw Error("Falha ao baixar componente FFmpeg: "+response.status);return URL.createObjectURL(new Blob([await response.arrayBuffer()],{type}));};
   const coreURL=await toBlobURL(baseURL+"/ffmpeg-core.js","text/javascript");
   const wasmURL=await toBlobURL(baseURL+"/ffmpeg-core.wasm","application/wasm");
   const F=window.FFmpegWASM&&window.FFmpegWASM.FFmpeg;
   if(!F)throw Error("A versão compatível do FFmpeg não foi inicializada.");
   ffmpeg=new F();
   ffmpeg.on("progress",({progress})=>{$("status").textContent="Gerando MP4… "+Math.max(0,Math.min(100,Math.round(progress*100)))+"%";});
   await ffmpeg.load({coreURL,wasmURL});
  }
  const v=new Uint8Array(video),w=new Uint8Array(await audioWav.arrayBuffer());
  await ffmpeg.writeFile("input.m2v",v);await ffmpeg.writeFile("audio.wav",w);
  $("status").textContent="Muxando vídeo e áudio original…";
  await ffmpeg.exec(["-y","-r",String(fps),"-i","input.m2v","-i","audio.wav","-c:v","copy","-c:a","aac","-b:a","192k","-shortest","-movflags","+faststart","output.mp4"]);
  const out=await ffmpeg.readFile("output.mp4");save(new Blob([out],{type:"video/mp4"}),base+"_com_audio.mp4");$("status").className="status good";$("status").textContent="MP4 gerado com o vídeo e o áudio original extraídos do MPC.";
  for(const f of ["input.m2v","audio.wav","output.mp4"])try{await ffmpeg.deleteFile(f);}catch(_){}
 }catch(e){$("status").className="status bad";$("status").textContent="Não foi possível gerar MP4: "+(e.message||e)+". Use os downloads M2V e WAV separados como alternativa.";}
 finally{btn.disabled=!(video&&audioWav);}
};
})();