'use strict';
const $=(t,a={},...k)=>{const e=document.createElement(t);for(const[n,v]of Object.entries(a)){if(n==='class')e.className=v;else if(n==='html')e.innerHTML=v;else if(n.startsWith('on'))e[n]=v;else if(v!==false&&v!=null)e.setAttribute(n,v)}for(const c of k.flat())if(c!=null&&c!==false)e.append(c);return e};
const app=document.getElementById('app'),clamp=(v,a,b)=>Math.min(b,Math.max(a,v)),it=(v,d=1)=>v.toFixed(d).replace('.',',');
const I={play:'<svg viewBox="0 0 24 24"><path fill="currentColor" d="M7 4.500v15l12-7.500z"/></svg>',pause:'<svg viewBox="0 0 24 24"><path stroke-width="4" d="M8.500 5v14M15.500 5v14"/></svg>',start:'<svg viewBox="0 0 24 24"><path d="M6 5v14"/><path fill="currentColor" d="M18 5v14l-9-7z"/></svg>',back:'<svg viewBox="0 0 24 24"><path d="M15 5l-7 7 7 7"/></svg>',loop:'<svg viewBox="0 0 24 24"><path d="M17 3l3 3-3 3M4 11V9a3 3 0 013-3h13M7 21l-3-3 3-3M20 13v2a3 3 0 01-3 3H4"/></svg>',flag:'<svg viewBox="0 0 24 24"><path d="M5 21V4h12l-2.500 4L17 12H5"/></svg>',undo:'<svg viewBox="0 0 24 24"><path d="M8 5L4 9l4 4M4 9h10a5 5 0 010 10h-3"/></svg>',more:'<svg viewBox="0 0 24 24"><path stroke-width="4" d="M5 12h.01M12 12h.01M19 12h.01"/></svg>',x:'<svg viewBox="0 0 24 24"><path d="M6 6l12 12M18 6L6 18"/></svg>'};
const ico=(n,a={})=>$('button',{html:I[n],...a});
const db=v=>v<=-60?'−∞':(v>0?'+':v<0?'−':'')+it(Math.abs(v));
const mmss=s=>{s=Math.max(0,s);return Math.floor(s/60)+':'+String(Math.floor(s%60)).padStart(2,'0')};
// corsa dei fader: 0 dB a tre quarti, giu fino al silenzio
const toPos=v=>v<=-60?0:v<-30?(v+60)/30*.2:v<-10?.2+(v+30)/20*.25:.45+(v+10)/22*.55, toDb=p=>p<=.004?-60:p<.2?-60+p/.2*30:p<.45?-30+(p-.2)/.25*20:-10+(p-.45)/.55*22;
let S=null,song=null,sel=null,tab='eq',tabAt=0,expert=JSON.parse(A.loadPref('esperto')||'{}'),open_={},undo=[],view='mix',timer=0,meters={},playing=false,pos=0,peaks=null,phone=false;
const user=k=>JSON.parse(A.loadPref('preset_'+k)||'{}'),saveUser=(k,o)=>A.savePref('preset_'+k,JSON.stringify(o));
function toast(t,ms=3500){const e=document.getElementById('toast');e.textContent=t;e.style.display='block';clearTimeout(toast.t);toast.t=setTimeout(()=>e.style.display='none',ms)}
function dialog(title,...kids){closeDialog();const d=$('div',{class:'dlg',id:'dlg'},$('div',{},$('h2',{},title),kids));d.onclick=e=>{if(e.target===d&&!d.dataset.stay)closeDialog()};document.body.append(d);return d}
function closeDialog(){document.getElementById('dlg')?.remove()}
const buttons=(...b)=>$('div',{class:'row'},b.map(([t,f,big])=>$('button',{class:big?'big':'',onclick:()=>{closeDialog();f&&f()}},t)));

/* ---------- comandi al motore ---------- */
function quanto(d){                                             // "Quanto" muove insieme tutta la Dinamica: 50 = il preset
 const q=d.q/50,p=d.level??-22,g=d.floor!=null?Math.min(p-14,Math.max(d.floor+8,p-30)):p-30;
 return{gate:d.gate,gthr:g+(d.gofs||0),grange:d.grange,grel:d.grel,ghold:d.ghold,lev:d.lev,ltarget:p+3,ldown:d.ldown*q,lup:d.lup*Math.min(1,q),comp:d.comp,thr:p+d.thr-(q-1)*4,ratio:1+(d.ratio-1)*Math.min(q,2),atk:d.atk,rel:d.rel,lim:d.lim,ceil:d.ceil,out:d.out||0,mix:d.mix/100}}
const secs=(e,k)=>clamp(e.sync?60000/S.bpm*e.sync:e.ms,1,2500);
function node(n){switch(n.k){
 case'eq':return{lo:n.lo,mi:n.mi,hi:n.hi,mf:n.mf};case'dyn':return quanto(n);
 case'hum':return{q:n.q/100,only:n===humOnly,base:n.base||0,fondo:n.fondo??-120,...Object.fromEntries((n.forza||[]).map((v,i)=>['h'+i,v]))};
case'amp':return{gain:n.gain,bass:n.bass,middle:n.middle,treble:n.treble,volume:n.volume,cab:n.cab};
 case'wide':return{width:n.width/100,apri:n.apri??-1,mono:n.mono,bass:n.bass,freq:n.freq};
 case'rev':return{mix:n.mix/100,time:n.time,size:n.size,pre:n.pre,low:n.low,high:n.high,damp:n.damp,width:n.width??1};
 case'echo':return{mix:n.mix/100,ms:secs(n),fb:n.fb,low:n.low,high:n.high,ping:n.ping,duck:n.duck,throw:n.throw||0}}}
let humOnly=null;
function chain(o,k,ch){for(let j=0;j<MAXFX;j++){const n=ch[j];o[k+'c'+j]=n?FXK[n.k]:0;if(n){const p=k+'p'+j+'.';o[p+'on']=n.on;for(const[a,v]of Object.entries(node(n)))o[p+a]=v}}}
function cmd(){
 const o={};
 S.tr.forEach((t,i)=>{const k='t'+i+'.';Object.assign(o,{[k+'vol']:t.vol<=-60?-120:t.vol,[k+'pan']:t.pan,[k+'mute']:t.mute,[k+'solo']:t.solo,[k+'rev']:t.rev,[k+'echo']:t.echo});
  chain(o,k,t.ch);for(const[f,v]of Object.entries(t.w))o[k+'w'+f]=v});
 S.fx.forEach((f,i)=>{Object.assign(o,{['f'+i+'.vol']:f.vol<=-60?-120:f.vol,['f'+i+'.pan']:f.pan,['f'+i+'.mute']:f.mute});chain(o,'f'+i+'.',f.ch)});
 const r=S.rev,e=S.echo;Object.assign(o,{'rev.vol':r.vol<=-60?-120:r.vol,'rev.mute':r.mute,'rev.time':r.time,'rev.size':r.size,'rev.pre':r.pre,'rev.low':r.low,'rev.high':r.high,'rev.damp':r.damp,
  'echo.vol':e.vol<=-60?-120:e.vol,'echo.mute':e.mute,'echo.ms':secs(e),'echo.fb':e.fb,'echo.low':e.low,'echo.high':e.high,'echo.ping':e.ping,'echo.duck':e.duck,'master.vol':S.master.vol<=-60?-120:S.master.vol,'master.lim':S.master.lim,'master.ceil':S.master.ceil,'master.mono':S.master.mono});
 return o}
let sent={},sentAmp={},ampSay={};
// il file del suono si carica dopo che l'effetto e al suo posto
function amps(){const go=(w,ch)=>ch.forEach((n,j)=>{if(n.k!=='amp')return;const p=w+'.p'+j+'.',v=[n.nam,n.ir,n.full].join('|');if((sentAmp[p]??'||0')===v)return;if(sentAmp[p]==null&&!n.nam&&!n.ir){sentAmp[p]=v;return}sentAmp[p]=v;ampSay[p]='Carico...';A.amp(w,j,n.nam,n.ir,!!n.full)});S.tr.forEach((t,i)=>go('t'+i,t.ch));S.fx.forEach((f,i)=>go('f'+i,f.ch))}
function push(){const o=cmd(),d=[];for(const k in o){const v=+(+o[k]).toFixed(4);if(sent[k]!==v){if(/\.c\d+$/.test(k)){const p=k.replace(/\.c(\d+)$/,'.p$1.');for(const x in sent)if(x.startsWith(p))delete sent[x];delete sentAmp[p]}sent[k]=v;d.push(k+'='+v)}}if(d.length)A.set(d.join(';'));amps();TL.send();clearTimeout(timer);timer=setTimeout(keep,600)}
function keep(){if(song&&S)A.saveMix(song.id,JSON.stringify(S))}
let before=null;const grab=()=>{before=JSON.stringify(S)},drop=()=>{const n=JSON.stringify(S);if(before&&before!==n){undo.push(before);if(undo.length>60)undo.shift();const u=document.getElementById('undo');if(u)u.disabled=false}before=null};
const edit=(f,re=true)=>{grab();f();drop();push();if(re)draw()};
function doUndo(){if(!undo.length)return;S=JSON.parse(undo.pop());TL.pick=null;TL.shut();push();applyLoop();draw()}

// catena di partenza: quella del computer, con un EQ e una Dinamica pronti (fermi) se non ci sono
function startChain(c,name){const ch=(c||[]).map(fromPc);if(!ch.some(n=>n.k==='eq')&&ch.length<MAXFX)ch.unshift(newFx('eq'));if(!ch.some(n=>n.k==='dyn')&&ch.length<MAXFX)ch.push({...newFx('dyn',name),on:0});return ch}
// mix salvati con la V1
function older(m){if(!(m.v>=2)){for(const t of m.tr){t.ch=[{k:'eq',...t.eq},{k:'dyn',...t.dyn}];delete t.eq;delete t.dyn}for(const f of m.fx)f.ch=[];m.v=2}return m}
function fresh(j){return{v:2,bpm:j.bpm||120,loop:null,mk:j.marker.map(m=>({n:m.nome,s:m.pos/j.frequenza})),
 tr:j.tracce.map(t=>({vol:t.volume,pan:t.pan,mute:t.mute?1:0,solo:t.solo?1:0,ch:startChain(t.catena||(t.eq?[{k:'eq',on:1,lo:t.eq.bassi,mi:t.eq.medi,hi:t.eq.alti,mf:t.eq.freq}]:null),t.nome),w:Object.fromEntries(t.mandate.map(m=>[j.effetti.findIndex(f=>f.id===m.fx),m.db])),rev:-100,echo:-100})),
 fx:j.effetti.map(f=>({vol:f.volume,pan:f.pan,mute:f.mute?1:0,ch:(f.catena||[]).map(fromPc)})),rev:{vol:0,mute:0,preset:'Voce',...REV.Voce},echo:{vol:0,mute:0,preset:'Voce',...ECHO.Voce},master:{vol:j.master||0,lim:1,ceil:-1,mono:0}}}

/* ---------- cursori: si trascinano da dove li prendi, doppio tocco = valore di partenza ---------- */
function slider(o){const v=o.v&&!phone,e=$('div',{class:v?'fader':'hs'}),b=$('b'),f=$('em');e.append($('i'));if(v)for(const d of[12,6,0,-6,-12,-20,-30,-45]){const u=$('u');u.style.top=(1-toPos(d))*100+'%';e.append(u)}else e.append(f);e.append(b);
 const to=o.pos||(x=>(o.log?Math.log(x/o.min)/Math.log(o.max/o.min):(x-o.min)/(o.max-o.min))),from=o.from||(p=>o.log?o.min*Math.pow(o.max/o.min,p):o.min+p*(o.max-o.min));
 const show=()=>{const p=clamp(to(o.get()),0,1);if(v)b.style.top=(1-p)*100+'%';else{b.style.left=p*100+'%';const z=o.centre!=null?to(o.centre):0;f.style.left=Math.min(z,p)*100+'%';f.style.width=Math.abs(p-z)*100+'%'}o.label&&o.label(o.get())};
 let id=null,p0,at,last=0,moved;const c=ev=>v?ev.clientY:ev.clientX;
 e.onpointerdown=ev=>{if(id!=null)return;const now=Date.now();if(now-last<320&&!moved){last=0;grab();o.set(o.def);drop();push();show();return}last=now;id=ev.pointerId;moved=false;at=[ev.clientX,ev.clientY];p0=clamp(to(o.get()),0,1);if(v||o.lock!==false)e.setPointerCapture(id);grab()};
 e.onpointermove=ev=>{if(ev.pointerId!==id)return;const d=c(ev)-(v?at[1]:at[0]);if(!moved&&Math.abs(d)<6)return;if(!moved){moved=true;at=[ev.clientX,ev.clientY];return}const len=(v?e.clientHeight:e.clientWidth)*(o.slow||1);let x=from(clamp(p0+(v?-d:d)/len,0,1));if(o.snap!=null&&Math.abs(to(x)-to(o.snap))<.018)x=o.snap;if(o.step)x=Math.round(x/o.step)*o.step;o.set(x);show();push()};
 e.onpointerup=e.onpointercancel=ev=>{if(ev.pointerId!==id)return;id=null;drop();o.end&&o.end()};e.show=show;show();return e}
const fader=(o)=>slider({v:true,pos:toPos,from:toDb,min:-60,max:12,snap:0,...o});
function ctl(name,o){const v=$('span',{class:'val'}),s=slider({...o,label:x=>v.textContent=o.fmt?o.fmt(x):it(x)});return $('div',{class:'ctl'},$('div',{class:'row'},$('span',{},name),v),s)}

/* ---------- elenco dei brani ---------- */
function library(){
 keep();A.stop();A.close();song=S=sel=null;app.innerHTML='';
 const list=JSON.parse(A.songs()).sort((a,b)=>b.data-a.data);
 const box=$('div',{},$('div',{class:'row'},$('div',{class:'grow'},$('h1',{},'PalcoDaw Mix'),$('div',{class:'dim small'},'V'+A.version()+'  © 2026 Giuseppe Madonia')),ico('more',{class:'plain',onclick:appMenu,'aria-label':'Menu'})),
  $('div',{class:'row',style:'margin:16px 0 6px'},$('button',{class:'big grow',onclick:()=>A.pick()},'Apri un brano...')));
 if(!list.length)box.append($('p',{class:'dim',style:'margin-top:18px;white-space:pre-line'},'Come si comincia:\n1. In PalcoDaw, sul computer: File, Esporta per Android.\n2. Manda il file qui, per esempio con Telegram nei Messaggi salvati.\n3. Scaricalo e premi "Apri un brano", oppure condividilo con questa app.'));
 for(const s of list)box.append($('div',{class:'song row'},$('div',{class:'grow',onclick:()=>s.mancano?toast('Mancano ancora delle parti di questo brano: apri anche gli altri file.'):load(s.id)},$('h2',{class:'cut'},s.titolo),$('div',{class:'dim small'},mmss(s.sec)+'  '+(s.byte/1e6).toFixed(0)+' MB'+(s.mancano?'  da completare':s.toccato?'  mix iniziato':''))),
  ico('more',{class:'plain','aria-label':'Opzioni',onclick:()=>dialog(s.titolo,$('p',{class:'dim'},'Progetto: '+s.progetto),$('div',{class:'menu'},$('button',{onclick:()=>dialog('Elimino il brano?',$('p',{},'Si cancellano da qui le tracce e il mix. Il progetto sul computer non si tocca.'),buttons(['Annulla'],['Elimina',()=>{A.delete(s.id);library()}]))},'Elimina...')),buttons(['Chiudi']))})));
 app.append($('div',{id:'lib'},box))}
function appMenu(){const g=document.body.classList.contains('grigio');dialog('PalcoDaw Mix',$('div',{class:'menu'},$('button',{onclick:()=>{closeDialog();toast('Controllo...');A.check(true)}},'Controlla aggiornamenti'),$('button',{onclick:()=>{closeDialog();theme(!g)}},g?'Aspetto scuro':'Aspetto grigio, per quando c\'è luce')),buttons(['Chiudi']))}
function theme(g){document.body.classList.toggle('grigio',g);A.savePref('grigio',g?'1':'');A.bars(g);if(song)drawWave()}

function load(id){const t=A.open(id);if(!t){toast('Il brano non si apre: riscaricalo dal computer.');return}
 song=JSON.parse(t);undo=[];sent={};sentAmp={};ampSay={};TL.open();sel=null;humOnly=null;tempo.e=null;open_={};peaks=null;S=fresh(song);
 try{const m=JSON.parse(A.loadMix(id)||'null');if(m&&m.tr.length===S.tr.length)S=older(m)}catch(e){}
 push();applyLoop();pos=0;playing=false;screen_()}
const dur=()=>song.durata/song.frequenza;

/* ---------- schermata del mix ---------- */
function screen_(){app.innerHTML='';const inner=$('div',{style:'flex:1;display:flex;min-height:0'},$('div',{id:'strips'}),$('div',{id:'tl'}));
 app.append($('div',{id:'top',class:'row'},ico('back',{class:'plain','aria-label':'Elenco',onclick:library}),$('div',{class:'grow cut',style:'min-width:90px'},$('h2',{class:'cut'},song.titolo)),
  ico('start',{'aria-label':'Dall\'inizio',onclick:()=>{pos=S.loop?S.loop[0]:0;A.seek(pos);clock()}}),$('button',{id:'play',html:I.play,'aria-label':'Play',onclick:()=>{playing?A.stop():A.play();setTimeout(tick,30)}}),ico('loop',{id:'loop','aria-label':'Loop',onclick:loopDialog}),$('div',{id:'time'}),
  ico('flag',{'aria-label':'Marker',onclick:markers}),ico('undo',{id:'undo','aria-label':'Annulla',disabled:undo.length?false:'',onclick:doUndo}),$('button',{id:'view',onclick:()=>{view=view==='mix'?'time':'mix';A.savePref('vista',view);draw()}}),$('button',{onclick:exportDialog},'Esporta'),ico('more',{id:'menu','aria-label':'Menu',onclick:songMenu})),
  $('div',{id:'wave'},$('canvas')),inner);
 const w=document.getElementById('wave'),go=(e,end)=>{pos=clamp(e.offsetX/w.clientWidth,0,1)*dur();clock();if(view==='time')TL.centre();drawWave();if(end)A.seek(pos)};let d=false;
 w.onpointerdown=e=>{d=true;w.setPointerCapture(e.pointerId);go(e)};w.onpointermove=e=>d&&go(e);w.onpointerup=e=>{if(d)go(e,true);d=false};w.onpointercancel=()=>d=false;w.busy=()=>d;
 draw()}
function draw(){if(!song)return;const box=document.getElementById('strips');if(!box)return;document.getElementById('view').textContent=view==='mix'?'Timeline':'Mixer';const time=view==='time';box.style.display=time?'none':'';document.getElementById('tl').style.display=time?'':'none';if(time){meters={};document.getElementById('loop').classList.toggle('on',!!S.loop);panel();TL.build();clock();drawWave();return}const sx=box.scrollLeft,sy=box.scrollTop;box.innerHTML='';meters={};document.getElementById('loop').classList.toggle('on',!!S.loop);
 S.tr.forEach((t,i)=>box.append(strip(song.tracce[i],t,'t'+i,i)));
 song.effetti.forEach((f,i)=>folder(box,'f'+i,f.nome,S.fx[i],"",S.tr.map((t,k)=>t.w[i]!=null?[song.tracce[k],()=>t.w[i],v=>t.w[i]=v,-10]:null)));
 folder(box,'rev','Riverbero (app)',S.rev,'',S.tr.map((t,k)=>[song.tracce[k],()=>t.rev,v=>t.rev=v,-10]));
 folder(box,'echo','Echo / Delay (app)',S.echo,'',S.tr.map((t,k)=>[song.tracce[k],()=>t.echo,v=>t.echo=v,-14]));
 box.append(master());box.scrollLeft=sx;box.scrollTop=sy;panel();clock();drawWave()}
function meterBar(k){const s=$('s');meters[k]=s;return $('div',{class:'mt'},s)}
function lane(o,key){const v=$('div',{class:'val'}),f=fader({...o,label:x=>v.textContent=db(x)});if(key&&!phone)f.append(meterBar(key));return[f,v]}
const busy=ch=>ch.filter(n=>n.on&&(n.k!=='eq'||n.lo||n.mi||n.hi)).length;
function strip(info,t,key,i){const[f,v]=lane({get:()=>t.vol,set:x=>t.vol=x,def:song.tracce[i].volume},key);const n=busy(t.ch);
 const nm=$('button',{class:'nm',onclick:()=>choose(key)},$('span',{},info.nome)),ms=$('div',{class:'ms'},$('button',{class:'m'+(t.mute?' on':''),onclick:()=>edit(()=>{t.mute=t.mute?0:1;if(t.mute)t.solo=0})},'M'),$('button',{class:'s'+(t.solo?' on':''),onclick:()=>edit(()=>{t.solo=t.solo?0:1;if(t.solo)t.mute=0})},'S')),fx=$('button',{class:'fxb'+(n?' on':''),onclick:()=>choose(key)},n?'FX '+n:'FX');
 const pan=$('div',{class:'pan'},slider({get:()=>t.pan,set:x=>t.pan=x,min:-1,max:1,def:0,centre:0,snap:0,slow:1.6}));
 return $('div',{class:'st'+(sel===key?' sel':''),style:'--c:'+(info.colore||'var(--accent)')},phone?[$('div',{class:'hd'},nm,fx,ms),$('div',{class:'row'},$('div',{class:'grow'},f),$('div',{style:'width:52px'},v))]:[nm,fx,pan,f,v,ms])}
function folder(box,key,name,f,sub,kids){kids=kids.filter(Boolean);const op=open_[key],own=key==='rev'||key==='echo',[fa,v]=lane({get:()=>f.vol,set:x=>f.vol=x,def:0});const live=kids.some(k=>k[1]()>-60);
 const nm=$('button',{class:'nm',onclick:()=>choose(key)},$('span',{},name));function toggle(){open_[key]=!op;draw()}
 const o=$('button',{class:'fxb'+(live?' on':''),onclick:toggle},(op?'▾ ':'▸ ')+'Mandate'),m=$('div',{class:'ms'},$('button',{class:'m'+(f.mute?' on':''),onclick:()=>edit(()=>f.mute=f.mute?0:1)},'M'));
 box.append($('div',{class:'st fx'+(sel===key?' sel':'')},phone?[$('div',{class:'hd'},nm,o,m),$('div',{class:'row'},$('div',{class:'grow'},fa),$('div',{style:'width:52px'},v))]:[nm,own?$('button',{class:'fxb',onclick:()=>choose(key)},'Regola'):$('button',{class:'fxb'+(busy(f.ch)?' on':''),onclick:()=>choose(key)},busy(f.ch)?'FX '+busy(f.ch):'FX'),o,fa,v,m]));
 if(op)for(const[info,get,set,def]of kids){const[c,cv]=lane({get:()=>Math.max(-60,get()),set:x=>set(x<=-59.9?-100:x),def,snap:null});box.append($('div',{class:'st child'},$('div',{class:'nm',style:'font-size:13px'},$('span',{},info.nome)),c,cv))}}
function master(){const m=S.master,[f,v]=lane({get:()=>m.vol,set:x=>m.vol=x,def:0},'master');return $('div',{class:'st master'+(sel==='master'?' sel':'')},phone?[$('div',{class:'hd'},$('button',{class:'nm',onclick:()=>choose('master')},$('span',{},'Master')),$('button',{class:'fxb'+(m.lim?' on':''),onclick:()=>choose('master')},'Limiter')),$('div',{class:'row'},$('div',{class:'grow'},f),$('div',{style:'width:52px'},v))]:[$('button',{class:'nm',onclick:()=>choose('master')},$('span',{},'Master')),$('button',{class:'fxb'+(m.lim?' on':''),onclick:()=>choose('master')},'Limiter'),$('button',{class:'fxb'+(m.mono?' on':''),onclick:()=>edit(()=>m.mono=m.mono?0:1)},m.mono?'Senti in mono':'Stereo'),f,v])}

/* ---------- pannello a lato ---------- */
function choose(k){sel=sel===k?null:k;draw()}
function sw(on,f,a='Acceso',b='Spento'){return $('button',{class:'sw'+(on?' on':''),onclick:()=>edit(f)},on?a:b)}
function presets(kind,base,o,apply){const u=user(kind),s=$('select',{onchange:()=>{const n=s.value;if(!n)return;edit(()=>{Object.assign(o,n.startsWith('*')?u[n.slice(1)]:base[n]);o.preset=n;apply&&apply()})}});
 const same=p=>p&&Object.keys(p).every(k=>k==='preset'||o[k]===p[k]),cur=o.preset?.startsWith('*')?u[o.preset.slice(1)]:base[o.preset];
 s.append($('optgroup',{label:'Preset'},Object.keys(base).map(n=>$('option',{value:n},n))));if(Object.keys(u).length)s.append($('optgroup',{label:'I miei preset'},Object.keys(u).map(n=>$('option',{value:'*'+n},n))));s.value=o.preset;if(!cur)s.prepend($('option',{value:'',selected:''},o.preset||'Preset'));if(cur&&!same(cur)){const x=s.options[s.selectedIndex];x.textContent+=' *'}
 return $('div',{class:'row',style:'margin-top:12px'},$('div',{class:'grow'},s),$('button',{onclick:()=>{const i=$('input',{type:'text',value:o.preset?.startsWith('*')?o.preset.slice(1):'',maxlength:40,placeholder:'Nome del preset'});dialog('Salva preset',$('p',{class:'dim'},'Lo ritrovi in ogni brano, sotto "I miei preset".'),i,buttons(['Annulla'],...(o.preset?.startsWith('*')?[['Elimina',()=>{delete u[o.preset.slice(1)];saveUser(kind,u);o.preset=Object.keys(base)[0];draw()}]]:[]),['Salva',()=>{const n=i.value.trim();if(!n)return;const c={};for(const k of Object.keys(base[Object.keys(base)[0]]).concat(kind==='dyn'?['q','mix','out','gofs']:kind==='wide'?[]:kind==='amp'?['nam','ir','full','cab']:o.mix!=null?['mix']:[]))if(o[k]!=null)c[k]=o[k];u[n]=c;saveUser(kind,u);o.preset='*'+n;push();draw();toast('Preset salvato')},1]))}},'Salva'))}
function expertBox(key,kids){const e=!!expert[key];return[$('div',{class:'sec row'},$('span',{class:'grow dim'},'Regolazioni fini'),$('button',{class:'sw'+(e?' on':''),onclick:()=>{expert[key]=!e;A.savePref('esperto',JSON.stringify(expert));draw()}},'Esperto')),e?kids():null]}
const pc=v=>Math.round(v*100)+'%',Hz=v=>v<1000?Math.round(v)+' Hz':it(v/1000)+' kHz',Ms=v=>Math.round(v)+' ms',dB=v=>db(v)+' dB';
const kn=(n,o,k,min,max,def,fmt,x={})=>ctl(n,{get:()=>o[k]??def,set:v=>o[k]=v,min,max,def,fmt,...x}),yes=(n,o,k)=>$('div',{class:'ctl row'},$('span',{class:'grow'},n),sw(o[k],()=>o[k]=o[k]?0:1));
const mixOf=o=>kn('Mix',o,'mix',0,100,o.k==='dyn'?100:20,v=>Math.round(v)+'%',{step:1});
const UIFX={
 eq:e=>{const o=(n,k)=>kn(n,e,k,-18,18,0,dB,{centre:0,snap:0,end:draw});return[o('Bassi','lo'),o('Medi','mi'),o('Alti','hi'),kn('Frequenza dei medi',e,'mf',200,5000,1000,Hz,{log:1})]},
 dyn:(d,w)=>{const red=$('div'),led=$('span',{class:'led'});meters.red=red;meters.led=led;meters.redOf=w.m;A.set(w.key+'.see='+w.at);const base=(DYN[d.preset]||DYN.Voce);
  return[presets('dyn',DYN,d),kn('Quanto',d,'q',0,100,50,v=>Math.round(v),{step:1}),$('div',{class:'row small dim',style:'margin-top:4px'},$('span',{class:'grow'},'Sta abbassando'),'Gate ',led),$('div',{class:'bar',style:'margin-top:6px'},red),
   w.t!=null?$('button',{style:'width:100%;margin-top:14px',onclick:()=>{edit(()=>fit(w.t,d));toast('Soglie regolate su questa traccia')}},'Adatta al segnale'):null,mixOf(d),kn('Volume d\'uscita',d,'out',-18,18,0,dB,{centre:0,snap:0}),
   ...expertBox('dyn',()=>{const c=(n,k,min,max,f,x)=>kn(n,d,k,min,max,base[k]??0,f,x),h=(n,k)=>$('div',{class:'sec row'},$('span',{class:'grow'},n),sw(d[k],()=>d[k]=d[k]?0:1));
    return[h('1. Gate','gate'),c('Soglia: più sensibile o meno','gofs',-15,15,dB,{centre:0,snap:0}),c('Quanto abbassa','grange',-40,0,dB),c('Tenuta','ghold',10,600,Ms),c('Chiusura','grel',30,1500,Ms,{log:1}),h('2. Livellatore','lev'),c('Abbassa fino a','ldown',0,15,v=>dB(-v)),c('Alza fino a','lup',0,6,dB),h('3. Compressore','comp'),c('Soglia, rispetto al livello suonato','thr',-12,15,dB,{centre:0}),c('Rapporto','ratio',1,10,v=>it(v)+':1'),c('Attacco','atk',1,80,Ms,{log:1}),c('Rilascio','rel',30,600,Ms,{log:1}),h('4. Limiter','lim'),c('Tetto','ceil',-20,0,dB)]})]},
 hum:(h,w)=>[w.t!=null?$('button',{class:h.base?'':'big',style:'width:100%;margin-top:14px',onclick:()=>{const v=A.hum(w.t).split(',').map(Number);if(v.length<3)return toast('Nessun ronzio di corrente in questa traccia.');edit(()=>{h.base=v[0];h.fondo=v[1];h.forza=v.slice(2)})}},h.base?'Ascolta di nuovo':'Ascolta il ronzio'):null,
  $('p',{class:'dim small',style:'margin-top:10px'},h.base?'Ronzio trovato: '+it(h.base,2)+' Hz, '+(h.forza||[]).filter(x=>x>0).length+' frequenze':w.t!=null?'Cerca da solo la pausa più silenziosa della traccia e impara il ronzio.':'Il ronzio si impara sulle tracce, non sugli effetti condivisi.'),
  h.base?[kn('Quanto',h,'q',0,100,100,v=>Math.round(v)+'%',{step:1}),$('button',{class:humOnly===h?'on':'',style:'width:100%;margin-top:14px',onclick:()=>{humOnly=humOnly===h?null:h;push();draw()}},'Senti solo il ronzio')]:null],
 amp:(n,w)=>{const p=w.key+'.p'+w.at+'.',say=ampSay[p]||'',L=ir=>JSON.parse(A.sounds(ir)),short=f=>f.replace(/\.(nam|wav)$/i,''),row=(ir,k,t)=>{const l=L(ir),miss=n[k]&&!l.includes(n[k]),s=$('select',{onchange:()=>{if(s.value==='+'){s.value=n[k]||'';ampPick=n;A.pickSound(ir)}else edit(()=>n[k]=s.value)}},$('option',{value:''},ir?'Nessuna cassa':'Nessun suono'),miss?$('option',{value:n[k]},'Manca: '+short(n[k])):null,l.map(f=>$('option',{value:f},short(f))),$('option',{value:'+'},ir?'Carica un file IR (.wav)...':'Carica un file .nam...'));for(const x of[...s.childNodes])if(x.nodeType===3)x.remove();s.value=n[k]||'';return $('div',{class:'ctl'},$('div',{class:'row',style:'margin-bottom:8px'},$('span',{class:'grow'},t),n[k]?$('button',{class:'sw',onclick:()=>dialog('Elimino '+short(n[k])+' dall\'app?',$('p',{},'Il file originale non si tocca.'),buttons(['No'],['Elimina',()=>{A.deleteSound(ir,n[k]);edit(()=>n[k]='')}]))},'Elimina'):null),s)};
  const dbk=m=>v=>dB((v-5)*m),kb=(t,k,f)=>kn(t,n,k,0,10,5,f,{centre:5,snap:5,step:.05}),bad={'nam:manca':'Il file .nam non c\'è più: caricalo di nuovo.','nam:rovinato':'Questo file .nam non si apre.',ir:'Questa cassa non si apre: serve un file .wav.'}[say]||(say.includes(':')?'Suono fatto per '+say.split(':')[1]+' Hz: qui può risultare un po\' diverso.':say==='Carico...'?say:n.nam?'':'Senza un suono caricato la traccia passa com\'è.');
  return[row(false,'nam','Suono NAM'),row(true,'ir','Cassa (IR)'),bad?$('p',{class:'dim small',style:'margin-top:8px'},bad):null,
   $('div',{class:'ctl row'},$('span',{class:'grow'},'Qualità'),sw(n.full,()=>n.full=n.full?0:1,'Full','Lite')),n.ir?yes('Cassa accesa',n,'cab'):null,presets('amp',AMP,n),kb('Gain','gain',dbk(4)),kb('Bassi','bass',dbk(2.4)),kb('Medi','middle',dbk(2.4)),kb('Alti','treble',dbk(2.4)),kb('Output','volume',v=>v<.02?'spento':dB(40*Math.log10(v/5)))]},
 wide:o=>{const q=$('select',{onchange:()=>edit(()=>o.mono=+q.value)},['Stereo','Mono','Mono dal sinistro','Mono dal destro'].map((n,i)=>$('option',{value:i},n)));q.value=String(Math.round(o.mono||0));return[presets('wide',WIDE,o),$('div',{class:'ctl'},$('div',{class:'row',style:'margin-bottom:8px'},$('span',{},'Uscita')),q),o.mono?null:kn('Larghezza',o,'width',0,200,100,v=>Math.round(v)+'%',{centre:100,snap:100}),yes('Bassi in mono',o,'bass'),o.bass?kn('Sotto i',o,'freq',40,400,120,Hz,{log:1}):null]},
 rev:r=>[presets('rev',REV,r),r.mix!=null?mixOf(r):null,kn('Durata',r,'time',.2,8,1.6,v=>it(v)+' s',{log:1}),...expertBox('rev',()=>[kn('Grandezza della stanza',r,'size',0,1,.55,pc),kn('Ritardo iniziale',r,'pre',0,150,20,Ms),kn('Taglia i bassi sotto',r,'low',20,1000,200,Hz,{log:1}),kn('Taglia gli alti sopra',r,'high',1500,18000,8000,Hz,{log:1}),kn('Coda più scura',r,'damp',0,1,.4,pc),r.width!=null?kn('Larghezza',r,'width',0,1,1,pc):null])],
 echo:(e,w)=>{tempo.e=e;const q=$('select',{onchange:()=>edit(()=>e.sync=+q.value)},SYNC.map(([v,n])=>$('option',{value:v},n)));q.value=String(SYNC.reduce((a,x)=>Math.abs(x[0]-e.sync)<Math.abs(a-e.sync)?x[0]:a,99));
  const go=v=>()=>{if(v&&!e.throw){edit(()=>e.throw=1,false)}A.set(w.key+'.p'+w.at+'.now='+v)};
  return[presets('echo',ECHO,e),e.mix!=null?mixOf(e):null,$('div',{class:'ctl'},$('div',{class:'row',style:'margin-bottom:8px'},$('span',{},'Tempo'),$('span',{class:'val',id:'tempo'})),q),e.sync?null:kn('Millisecondi',e,'ms',20,1500,375,Ms,{log:1,set:v=>{e.ms=v;tempo()}}),$('div',{class:'ctl'},$('button',{id:'tap',onpointerdown:tap},'TAP')),
   kn('Ripetizioni',e,'fb',0,.9,.35,pc),w?$('button',{class:'launch',onpointerdown:go(1),onpointerup:go(0),onpointercancel:go(0)},'LANCIA'):null,...expertBox('echo',()=>[w?yes('Solo con LANCIA',e,'throw'):null,yes('Rimbalza tra sinistra e destra',e,'ping'),kn('Si abbassa mentre suoni',e,'duck',0,1,0,pc),kn('Taglia i bassi sotto',e,'low',20,1000,200,Hz,{log:1}),kn('Taglia gli alti sopra',e,'high',1000,16000,5000,Hz,{log:1})])]}};
let ampPick=null;
function addFx(own,name){if(own.ch.length>=MAXFX)return toast('Al massimo '+MAXFX+' effetti per traccia.');dialog('Aggiungi un effetto',$('div',{class:'menu'},Object.entries(FXN).map(([k,n])=>$('button',{onclick:()=>{closeDialog();edit(()=>{// l'ampli va per primo, gli altri in fondo
     tabAt=k==='amp'?0:own.ch.length;own.ch.splice(tabAt,0,newFx(k,name));tab=k;const d=own.ch[tabAt],i=S.tr.indexOf(own);if(k==='dyn'&&i>=0)fit(i,d);if((k==='rev'||k==='echo')&&i<0)d.mix=100})}},n))),buttons(['Chiudi']))}
function chainUI(p,b,own,key,name,t){const ch=own.ch;let at=tab==='send'&&t!=null?-1:ch[tabAt]?.k===tab?tabAt:ch.findIndex(n=>n.k===tab);if(at<0&&!(tab==='send'&&t!=null))at=0;
 p.append($('div',{class:'tabs'},$('div',{class:'in'},ch.map((n,j)=>{const same=ch.filter(x=>x.k===n.k),c=same.length>1?' '+(same.indexOf(n)+1):'';return $('button',{class:(at===j?'on':'')+(n.on?'':' off'),onclick:()=>{tab=n.k;tabAt=j;draw()}},FXN[n.k]+c)})),$('button',{'aria-label':'Aggiungi un effetto',onclick:()=>addFx(own,name)},'+'),t!=null?$('button',{class:at<0?'on':'',onclick:()=>{tab='send';draw()}},'Mandate'):null));
 if(at<0)return false;const n=ch[at];if(!n){b.append($('p',{class:'dim',style:'margin-top:14px'},'Nessun effetto qui: premi + per aggiungerne uno.'));return true}
 const m=t!=null?t:S.tr.length+ +key.slice(1),go=d=>()=>edit(()=>{ch.splice(at,1);ch.splice(at+d,0,n);tabAt=at+d});
 b.append($('div',{class:'row',style:'margin-top:12px'},$('span',{class:'grow'},FXN[n.k]),sw(n.on,()=>{n.on=n.on?0:1;if(n.on&&n.k==='dyn'&&n.level==null&&t!=null)fit(t,n)})),UIFX[n.k](n,{key,at,t,m}),
  $('div',{class:'sec row'},$('button',{class:'grow',disabled:at>0?false:'',onclick:go(-1)},'◂ Prima'),$('button',{class:'grow',disabled:at<ch.length-1?false:'',onclick:go(1)},'Dopo ▸'),$('button',{class:'grow',onclick:()=>edit(()=>{ch.splice(at,1);tabAt=Math.max(0,at-1);tab=ch[tabAt]?.k||'eq'})},'Togli')));return true}
function panel(){document.getElementById('panel')?.remove();if(humOnly&&!sel){humOnly=null;push()}if(!sel){if(view==='time')TL.side();return}const id=()=>sel+tab+tabAt,y=panel.y&&panel.k===id()?panel.y:0,b=$('div',{id:'body'}),title=$('h2',{class:'grow cut'}),put=b.append.bind(b),hd=$('div',{class:'row',style:'padding:10px 8px 8px 16px'},title,ico('x',{class:'plain','aria-label':'Chiudi',onclick:()=>choose(sel)})),p=$('div',{id:'panel'},hd);b.append=(...k)=>put(...k.flat(9).filter(x=>x!=null&&x!==false));tempo.e=null;
 const inside=x=>x&&hd.after($('div',{class:'dim small',style:'padding:0 16px 8px'},'Già dentro il suono: '+x)),panOf=t=>phone?ctl('Pan',{get:()=>t.pan,set:v=>t.pan=v,min:-1,max:1,def:0,centre:0,snap:0,fmt:v=>Math.abs(v)<.01?'centro':Math.round(Math.abs(v)*100)+(v<0?' a sinistra':' a destra')}):null;
 if(sel[0]==='t'){const i=+sel.slice(1),t=S.tr[i],info=song.tracce[i];title.textContent=info.nome;inside(info.stampati);b.append(panOf(t));
  if(!chainUI(p,b,t,sel,info.nome,i)){const g=v=>v<=-60?'spenta':dB(v),o=(n,get,set,def)=>ctl(n,{get:()=>Math.max(-60,get()),set:v=>set(v<=-59.9?-100:v),pos:toPos,from:toDb,min:-60,max:12,def,fmt:g,end:draw});
   song.effetti.forEach((f,k)=>{if(t.w[k]!=null)b.append(o(f.nome+(f.plugin?' ('+f.plugin+')':''),()=>t.w[k],v=>t.w[k]=v,song.tracce[i].mandate.find(m=>m.fx===f.id).db))});b.append(o('Riverbero dell\'app',()=>t.rev,v=>t.rev=v,-10),o('Echo / Delay dell\'app',()=>t.echo,v=>t.echo=v,-14),$('p',{class:'dim small',style:'margin-top:14px'},'Trascina da zero per far partire l\'effetto su questa traccia. Doppio tocco: valore di partenza.'))}}
 if(/^f\d/.test(sel)){const i=+sel.slice(1),f=song.effetti[i];title.textContent=f.nome;inside(f.plugin);b.append(panOf(S.fx[i]));chainUI(p,b,S.fx[i],sel,f.nome,null)}
 if(sel==='rev'){title.textContent='Riverbero';b.append(UIFX.rev(S.rev))}
 if(sel==='echo'){title.textContent='Echo / Delay';b.append(UIFX.echo(S.echo))}
 if(sel==='master'){const m=S.master;title.textContent='Master';b.append($('div',{class:'row',style:'margin-top:12px'},$('span',{class:'grow'},'Limiter: non fa mai superare il tetto'),sw(m.lim,()=>m.lim=m.lim?0:1)),ctl('Tetto',{get:()=>m.ceil,set:v=>m.ceil=v,min:-6,max:0,step:.1,def:-1,fmt:v=>db(v)+' dB'}),$('div',{class:'row small dim',style:'margin-top:8px'},'Sta abbassando'),$('div',{class:'bar',style:'margin-top:6px'},meters.red=$('div')),$('p',{class:'dim small',style:'margin-top:14px'},'Per un mix più forte alza il fader del Master: il limiter ferma i picchi. Se la barra lavora sempre, torna un po\' indietro.'),$('div',{class:'sec row'},$('span',{class:'grow'},'Ascolto in mono (il file resta stereo)'),sw(m.mono,()=>m.mono=m.mono?0:1)));meters.redOf='m'}
 p.append(b);document.getElementById('strips').parentNode.append(p);b.scrollTop=y;panel.k=id();panel.y=y;b.onscroll=()=>{panel.y=b.scrollTop;panel.k=id()};const on=p.querySelector('.tabs .on');if(on)on.scrollIntoView({block:'nearest',inline:'nearest'});tempo()}
function fit(i,e){const v=A.measure(i).split(',').map(Number);if(v.length<3)return;e.floor=v[0];e.level=v[1]}
function tempo(){const t=document.getElementById('tempo');if(t&&tempo.e)t.textContent=Math.round(secs(tempo.e))+' ms'+(tempo.e.sync?'  a '+it(S.bpm)+' BPM':'')}
let taps=[];function tap(){const n=performance.now();if(taps.length&&n-taps[taps.length-1]>2200)taps=[];taps.push(n);if(taps.length>8)taps.shift();if(taps.length>=3){const ms=(n-taps[0])/(taps.length-1);if(taps.length===3)grab(),drop();S.bpm=clamp(Math.round(600000/ms)/10,40,260);if(!tempo.e.sync)tempo.e.ms=ms;push();tempo()}}

/* ---------- marker, loop, tempo ---------- */
function markers(){const l=S.mk.slice().sort((a,b)=>a.s-b.s);dialog('Marker',$('div',{class:'menu'},l.map(m=>$('div',{class:'row',style:'margin-top:8px'},$('button',{class:'grow',style:'margin:0',onclick:()=>{closeDialog();pos=m.s;A.seek(pos);clock();drawWave()}},m.n+'   '+mmss(m.s)),ico('x',{style:'width:48px;margin:0','aria-label':'Elimina marker',onclick:()=>{edit(()=>S.mk.splice(S.mk.indexOf(m),1));markers()}})))),buttons(['Chiudi'],['+ Marker qui ('+mmss(pos)+')',()=>{const at=pos,i=$('input',{type:'text',value:'Marker '+(S.mk.length+1),maxlength:40});dialog('Nuovo marker a '+mmss(at),$('p',{}),i,buttons(['Annulla'],['Aggiungi',()=>edit(()=>S.mk.push({n:i.value.trim()||'Marker',s:at})),1]))},1]))}
const points=()=>[{n:'Inizio',s:0},...S.mk.filter(m=>m.s>.05&&m.s<TL.end()-.05).sort((a,b)=>a.s-b.s),{n:'Fine',s:TL.end()}];
function range(a,b){const p=points(),mk=v=>{const s=$('select',{},p.map((m,i)=>$('option',{value:i},m.n+'  '+mmss(m.s))));s.value=v;return s},x=mk(a),y=mk(b);return{x,y,get:()=>{const u=p[x.value].s,v=p[y.value].s;return[Math.min(u,v),Math.max(u,v)]}}}
function loopDialog(){if(S.loop){edit(()=>S.loop=null);applyLoop();return}const p=points();let i=0;p.forEach((m,k)=>{if(m.s<=pos&&k<p.length-1)i=k});const r=range(i,i+1);dialog('Ripeti un tratto',$('p',{class:'dim'},'Dal'),r.x,$('p',{class:'dim'},'al'),r.y,buttons(['Annulla'],['Ripeti',()=>{const v=r.get();if(v[1]-v[0]<.5)return toast('Il tratto è vuoto');edit(()=>S.loop=v);applyLoop()},1]))}
function applyLoop(){S.loop?A.loop(S.loop[0],S.loop[1]):A.loop(0,0)}
function songMenu(){const g=document.body.classList.contains('grigio');dialog(song.titolo,$('div',{class:'menu'},$('button',{onclick:()=>{closeDialog();keep();A.sendToComputer(song.id,JSON.stringify(S))}},'Invia il mix al computer...'),$('button',{onclick:()=>dialog('Ricomincio da capo?',$('p',{},'Mix e tagli tornano com\'erano quando l\'hai esportato da PalcoDaw. Se cambi idea, premi Annulla.'),buttons(['No'],['Ricomincia',()=>{edit(()=>S=fresh(song));applyLoop()}]))},'Rimetti il mix di partenza...'),$('button',{onclick:()=>{closeDialog();theme(!g)}},g?'Aspetto scuro':'Aspetto grigio, per quando c\'è luce'),$('button',{onclick:()=>{closeDialog();toast('Controllo...');A.check(true)}},'Controlla aggiornamenti')),$('p',{class:'dim small',id:'cpu'}),buttons(['Chiudi']))}
function exportDialog(){const p=points(),r=range(S.loop?Math.max(0,p.findIndex(m=>m.s===S.loop[0])):0,S.loop&&p.some(m=>m.s===S.loop[1])?p.findIndex(m=>m.s===S.loop[1]):p.length-1),n=$('input',{type:'text',value:song.titolo,maxlength:80}),k=$('select',{},[[128,'MP3 128: Social, leggero da inviare'],[192,'MP3 192'],[320,'MP3 320: qualità alta'],[0,'WAV 24 bit']].map(([v,t])=>$('option',{value:v},t)));k.value=A.loadPref('kbps')||'320';let norm=A.loadPref('norm')==='1';const b=$('button',{class:'sw'+(norm?' on':''),onclick:()=>{norm=!norm;b.className='sw'+(norm?' on':'');b.textContent=norm?'Acceso':'Spento'}},norm?'Acceso':'Spento');
 dialog('Esporta il mix',$('p',{class:'dim'},'Nome'),n,$('p',{class:'dim'},'Dal'),r.x,$('p',{class:'dim'},'al'),r.y,$('p',{class:'dim'},'Formato'),k,$('div',{class:'row',style:'flex-wrap:nowrap'},$('span',{class:'grow'},'Normalizza: volume al massimo senza distorcere'),b),
  buttons(['Annulla'],['Esporta',()=>{const v=r.get();if(v[1]-v[0]<.2)return toast('Il tratto è vuoto');A.savePref('kbps',k.value);A.savePref('norm',norm?'1':'');push();A.export(n.value.trim()||song.titolo,v[0],v[1],+k.value,norm);UI.progress('Creo il mix...',0)},1]))}

/* ---------- orologio, onda, livelli ---------- */
function clock(){const t=document.getElementById('time');if(t&&song)t.textContent=mmss(pos)+' / '+mmss(TL.end())}
function drawWave(){const w=document.getElementById('wave');if(!w)return;const c=w.firstChild,d=devicePixelRatio||1,W=w.clientWidth,H=w.clientHeight;if(!W)return;if(c.width!==Math.round(W*d)||c.height!==Math.round(H*d)){c.width=Math.round(W*d);c.height=Math.round(H*d);peaks=null}
 const cols=Math.floor(W/3);if(!peaks)peaks=TL.overview(cols);const g=c.getContext('2d'),cs=getComputedStyle(document.body),col=n=>cs.getPropertyValue(n).trim();g.setTransform(d,0,0,d,0,0);g.clearRect(0,0,W,H);const X=s=>s/dur()*W,x=X(pos);
 if(S.loop){g.fillStyle=col('--accent')+'33';g.fillRect(X(S.loop[0]),0,X(S.loop[1])-X(S.loop[0]),H)}const mid=H/2+9,h=H/2-14;for(let i=0;i<peaks.length;i++){g.fillStyle=i*3<x?col('--accent'):col('--dim');const v=Math.max(1,peaks[i]/255*h);g.fillRect(i*3,mid-v,2,2*v)}
 g.font='600 12px Inter';let edge=-1;for(const m of S.mk.slice().sort((a,b)=>a.s-b.s)){const mx=X(m.s);g.fillStyle=col('--orange');g.fillRect(mx,0,1.5,H);if(mx>edge){g.fillText(m.n,mx+5,13);edge=mx+10+g.measureText(m.n).width}}if(view==='time'){const[a,b]=TL.seen();g.strokeStyle=col('--text');g.globalAlpha=.55;g.lineWidth=1.5;g.strokeRect(X(a)+.75,18,Math.max(3,X(b)-X(a)-1.5),H-20);g.globalAlpha=1}g.fillStyle=col('--text');g.fillRect(x-1,0,2,H);if(view==='time')TL.cursor()}
let level=[];function tick(){if(!song)return;const v=A.status().split(',').map(Number);if(v.length<6)return;const was=playing,w=document.getElementById('wave');playing=!!v[1];if(was!==playing){const p=document.getElementById('play');if(p){p.innerHTML=playing?I.pause:I.play;p.setAttribute('aria-label',playing?'Pausa':'Play')}}
 if(playing&&w&&!w.busy()){pos=S.loop?clamp(v[0],0,dur()):Math.min(v[0],dur());clock();if(view==='time')TL.follow();drawWave()}
 const bar=(k,p)=>{level[k]=Math.max(p,(level[k]||0)*.82);const s=meters[k];if(s)s.style.clipPath='inset('+(1-clamp(toPos(20*Math.log10(level[k]+1e-6)),0,1))*100+'% 0 0 0)'};bar('master',Math.max(v[3],v[4]));S.tr.forEach((t,i)=>bar('t'+i,v[6+3*i]));
 if(meters.red){const r=meters.redOf==='m'?v[5]:v[7+3*meters.redOf];meters.red.style.width=clamp((playing?r:0)/18,0,1)*100+'%';if(meters.led)meters.led.classList.toggle('on',playing&&!!v[8+3*meters.redOf])}
 const c=document.getElementById('cpu');if(c)c.textContent=playing?'Fatica del dispositivo: '+Math.round(v[2]*100)+'%':''}
setInterval(tick,50);

/* ---------- messaggi dall'app ---------- */
const UI=window.UI={insets(l,t,r,b){app.style.padding=t+'px '+r+'px '+b+'px '+l+'px'},keep,say:t=>toast(t,5000),
 progress(t,f){let d=document.getElementById('dlg');if(!t){if(d?.dataset.p)closeDialog();return}if(!d?.dataset.p){d=dialog(t,$('div',{class:'bar'},$('div')),$('div',{class:'row'},$('button',{onclick:()=>{A.cancel();closeDialog()}},'Annulla')));d.dataset.p=d.dataset.stay=1}d.querySelector('h2').textContent=t;d.querySelector('.bar div').style.width=f*100+'%'},
 imported(id,err){closeDialog();if(!song)library();if(err)return dialog('Brano non aperto',$('p',{},err),buttons(['OK']));if(!id)return;const s=JSON.parse(A.songs()).find(x=>x.id===id);if(s&&s.mancano){library();return toast('Prima parte pronta: ora apri gli altri file dello stesso brano.',6000)}load(id)},
 exported(err,name,where){closeDialog();if(err)return err==='annullato'?toast('Esportazione annullata'):dialog('Mix non creato',$('p',{},'Controlla lo spazio libero e riprova.'),buttons(['OK']));dialog('Mix pronto',$('p',{},name+(where?'\n\nLo trovi anche in: '+where:'')),buttons(['Chiudi'],['Invia...',()=>A.share(name),1]))},
 update(v,url,notes,loud){if(v>0)dialog('C\'è la V'+v,$('p',{class:'dim'},notes.split('\n').slice(0,14).join('\n')),buttons(['Dopo'],['Aggiorna',()=>{keep();A.update(url,v);UI.progress('Scarico la V'+v+'...',0)},1]));else if(loud)toast(v<0?'Non riesco a controllare: serve internet.':'Hai già l\'ultima versione.')},
 allowInstall(){closeDialog();dialog('Un permesso, una volta sola',$('p',{},'Android chiede di permettere a PalcoDaw Mix di installare i suoi aggiornamenti.\n\n1. Premi Apri impostazioni.\n2. Accendi l\'interruttore.\n3. Torna qui e premi Installa.'),$('div',{class:'row'},$('button',{onclick:()=>A.openInstallSettings()},'Apri impostazioni'),$('button',{class:'big',onclick:()=>A.installNow()},'Installa'))).dataset.stay=1},
 levels(err){closeDialog();if(err)return err==='annullato'?0:toast('Non riesco a leggere le tracce.');TL.levels()},
 sound(ir,name,bad){const n=ampPick;ampPick=null;if(bad)toast(ir?'Serve un file .wav':'Serve un file .nam',5000);if(name&&n&&S)edit(()=>n[ir?'ir':'nam']=name)},
 ampReady(w,j,note){ampSay[w+'.p'+j+'.']=note;if(sel===w&&tab==='amp')draw()},
 back(){const d=document.getElementById('dlg');if(d){if(!d.dataset.p)closeDialog();return}if(sel)return choose(sel);if(view==='time'&&TL.shut())return;if(view==='time'&&TL.pick)return TL.drop();if(song)return library();A.exit()}};
function size(){const p=innerWidth<640;if(p!==phone){phone=p;document.body.classList.toggle('phone',p)}if(song){draw()}}
addEventListener('resize',()=>{clearTimeout(size.t);size.t=setTimeout(size,60)});view=A.loadPref('vista')==='time'?'time':'mix';phone=innerWidth<640;document.body.classList.toggle('phone',phone);theme(A.loadPref('grigio')==='1');library();A.ready();setTimeout(()=>A.check(false),1500);
