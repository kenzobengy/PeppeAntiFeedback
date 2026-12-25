'use strict';
const $=(t,a={},...k)=>{const e=document.createElement(t);for(const[n,v]of Object.entries(a)){if(n==='class')e.className=v;else if(n==='html')e.innerHTML=v;else if(n.startsWith('on'))e[n]=v;else if(v!==false&&v!=null)e.setAttribute(n,v)}for(const c of k.flat())if(c!=null&&c!==false)e.append(c);return e};
const app=document.getElementById('app'),clamp=(v,a,b)=>Math.min(b,Math.max(a,v)),it=(v,d=1)=>v.toFixed(d).replace('.',',');
const I={play:'<svg viewBox="0 0 24 24"><path fill="currentColor" d="M7 4.500v15l12-7.500z"/></svg>',pause:'<svg viewBox="0 0 24 24"><path stroke-width="4" d="M8.500 5v14M15.500 5v14"/></svg>',start:'<svg viewBox="0 0 24 24"><path d="M6 5v14"/><path fill="currentColor" d="M18 5v14l-9-7z"/></svg>',back:'<svg viewBox="0 0 24 24"><path d="M15 5l-7 7 7 7"/></svg>',loop:'<svg viewBox="0 0 24 24"><path d="M17 3l3 3-3 3M4 11V9a3 3 0 013-3h13M7 21l-3-3 3-3M20 13v2a3 3 0 01-3 3H4"/></svg>',flag:'<svg viewBox="0 0 24 24"><path d="M5 21V4h12l-2.500 4L17 12H5"/></svg>',undo:'<svg viewBox="0 0 24 24"><path d="M8 5L4 9l4 4M4 9h10a5 5 0 010 10h-3"/></svg>',more:'<svg viewBox="0 0 24 24"><path stroke-width="4" d="M5 12h.01M12 12h.01M19 12h.01"/></svg>',x:'<svg viewBox="0 0 24 24"><path d="M6 6l12 12M18 6L6 18"/></svg>'};
const ico=(n,a={})=>$('button',{html:I[n],...a});
const db=v=>v<=-60?'−∞':(v>0?'+':v<0?'−':'')+it(Math.abs(v));
const mmss=s=>{s=Math.max(0,s);return Math.floor(s/60)+':'+String(Math.floor(s%60)).padStart(2,'0')};
// corsa dei fader: 0 dB a tre quarti, giu fino al silenzio
const toPos=v=>v<=-60?0:v<-30?(v+60)/30*.2:v<-10?.2+(v+30)/20*.25:.45+(v+10)/22*.55, toDb=p=>p<=.004?-60:p<.2?-60+p/.2*30:p<.45?-30+(p-.2)/.25*20:-10+(p-.45)/.55*22;
let S=null,song=null,sel=null,tab='eq',expert=JSON.parse(A.loadPref('esperto')||'{}'),open_={},undo=[],timer=0,meters={},playing=false,pos=0,peaks=null,phone=false;
const user=k=>JSON.parse(A.loadPref('preset_'+k)||'{}'),saveUser=(k,o)=>A.savePref('preset_'+k,JSON.stringify(o));
function toast(t,ms=3500){const e=document.getElementById('toast');e.textContent=t;e.style.display='block';clearTimeout(toast.t);toast.t=setTimeout(()=>e.style.display='none',ms)}
function dialog(title,...kids){closeDialog();const d=$('div',{class:'dlg',id:'dlg'},$('div',{},$('h2',{},title),kids));d.onclick=e=>{if(e.target===d&&!d.dataset.stay)closeDialog()};document.body.append(d);return d}
function closeDialog(){document.getElementById('dlg')?.remove()}
const buttons=(...b)=>$('div',{class:'row'},b.map(([t,f,big])=>$('button',{class:big?'big':'',onclick:()=>{closeDialog();f&&f()}},t)));

/* ---------- comandi al motore ---------- */
function quanto(d){                                             // "Quanto" muove insieme tutta la Dinamica: 50 = il preset
 const q=d.q/50,p=d.level??-22,g=d.floor!=null?Math.min(p-14,Math.max(d.floor+8,p-30)):p-30;
 return{dyn:d.on,gate:d.gate,gthr:g+(d.gofs||0),grange:d.grange,grel:d.grel,ghold:d.ghold,lev:d.lev,ltarget:p+3,ldown:d.ldown*q,lup:d.lup*Math.min(1,q),comp:d.comp,thr:p+d.thr-(q-1)*4,ratio:1+(d.ratio-1)*Math.min(q,2),atk:d.atk,rel:d.rel,lim:d.lim,ceil:d.ceil,out:d.out||0,mix:d.mix/100}}
function cmd(){
 const o={};
 S.tr.forEach((t,i)=>{const k='t'+i+'.';Object.assign(o,{[k+'vol']:t.vol<=-60?-120:t.vol,[k+'pan']:t.pan,[k+'mute']:t.mute,[k+'solo']:t.solo,[k+'eq']:t.eq.on,[k+'lo']:t.eq.lo,[k+'mi']:t.eq.mi,[k+'hi']:t.eq.hi,[k+'mf']:t.eq.mf,[k+'rev']:t.rev,[k+'echo']:t.echo});
  for(const[n,v]of Object.entries(quanto(t.dyn)))o[k+n]=v;for(const[f,v]of Object.entries(t.w))o[k+'w'+f]=v});
 S.fx.forEach((f,i)=>Object.assign(o,{['f'+i+'.vol']:f.vol<=-60?-120:f.vol,['f'+i+'.pan']:f.pan,['f'+i+'.mute']:f.mute}));
 const r=S.rev,e=S.echo;Object.assign(o,{'rev.vol':r.vol<=-60?-120:r.vol,'rev.mute':r.mute,'rev.time':r.time,'rev.size':r.size,'rev.pre':r.pre,'rev.low':r.low,'rev.high':r.high,'rev.damp':r.damp,
  'echo.vol':e.vol<=-60?-120:e.vol,'echo.mute':e.mute,'echo.ms':echoMs(),'echo.fb':e.fb,'echo.low':e.low,'echo.high':e.high,'echo.ping':e.ping,'echo.duck':e.duck,'master.vol':S.master.vol<=-60?-120:S.master.vol,'master.lim':S.master.lim,'master.ceil':S.master.ceil,'master.mono':S.master.mono});
 return o}
const echoMs=()=>clamp(S.echo.sync?60000/S.bpm*S.echo.sync:S.echo.ms,1,2500);
let sent={};
function push(){const o=cmd(),d=[];for(const k in o){const v=+(+o[k]).toFixed(4);if(sent[k]!==v){sent[k]=v;d.push(k+'='+v)}}if(d.length)A.set(d.join(';'));clearTimeout(timer);timer=setTimeout(keep,600)}
function keep(){if(song&&S)A.saveMix(song.id,JSON.stringify(S))}
let before=null;const grab=()=>{before=JSON.stringify(S)},drop=()=>{const n=JSON.stringify(S);if(before&&before!==n){undo.push(before);if(undo.length>60)undo.shift();const u=document.getElementById('undo');if(u)u.disabled=false}before=null};
const edit=(f,re=true)=>{grab();f();drop();push();if(re)draw()};
function doUndo(){if(!undo.length)return;S=JSON.parse(undo.pop());push();applyLoop();draw()}

function fresh(j){return{v:1,bpm:j.bpm||120,loop:null,mk:j.marker.map(m=>({n:m.nome,s:m.pos/j.frequenza})),
 tr:j.tracce.map(t=>({vol:t.volume,pan:t.pan,mute:t.mute?1:0,solo:t.solo?1:0,eq:{on:1,lo:t.eq?.bassi||0,mi:t.eq?.medi||0,hi:t.eq?.alti||0,mf:t.eq?.freq||1000},dyn:{on:0,preset:dynFor(t.nome),q:50,mix:100,out:0,...DYN[dynFor(t.nome)]},w:Object.fromEntries(t.mandate.map(m=>[j.effetti.findIndex(f=>f.id===m.fx),m.db])),rev:-100,echo:-100})),
 fx:j.effetti.map(f=>({vol:f.volume,pan:f.pan,mute:f.mute?1:0})),rev:{vol:0,mute:0,preset:'Voce',...REV.Voce},echo:{vol:0,mute:0,preset:'Voce',...ECHO.Voce},master:{vol:j.master||0,lim:1,ceil:-1,mono:0}}}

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
 song=JSON.parse(t);undo=[];sent={};sel=null;open_={};peaks=null;S=fresh(song);
 try{const m=JSON.parse(A.loadMix(id)||'null');if(m&&m.tr.length===S.tr.length)S=m}catch(e){}
 push();applyLoop();pos=0;playing=false;screen_()}
const dur=()=>song.durata/song.frequenza;

/* ---------- schermata del mix ---------- */
function screen_(){app.innerHTML='';const inner=$('div',{style:'flex:1;display:flex;min-height:0'},$('div',{id:'strips'}));
 app.append($('div',{id:'top',class:'row'},ico('back',{class:'plain','aria-label':'Elenco',onclick:library}),$('div',{class:'grow cut',style:'min-width:90px'},$('h2',{class:'cut'},song.titolo)),
  ico('start',{'aria-label':'Dall\'inizio',onclick:()=>{pos=S.loop?S.loop[0]:0;A.seek(pos);clock()}}),$('button',{id:'play',html:I.play,'aria-label':'Play',onclick:()=>{playing?A.stop():A.play();setTimeout(tick,30)}}),ico('loop',{id:'loop','aria-label':'Loop',onclick:loopDialog}),$('div',{id:'time'}),
  ico('flag',{'aria-label':'Marker',onclick:markers}),ico('undo',{id:'undo','aria-label':'Annulla',disabled:undo.length?false:'',onclick:doUndo}),$('button',{onclick:exportDialog},'Esporta'),ico('more',{'aria-label':'Menu',onclick:songMenu})),
  $('div',{id:'wave'},$('canvas')),inner);
 const w=document.getElementById('wave'),go=(e,end)=>{pos=clamp(e.offsetX/w.clientWidth,0,1)*dur();clock();drawWave();if(end)A.seek(pos)};let d=false;
 w.onpointerdown=e=>{d=true;w.setPointerCapture(e.pointerId);go(e)};w.onpointermove=e=>d&&go(e);w.onpointerup=e=>{if(d)go(e,true);d=false};w.onpointercancel=()=>d=false;w.busy=()=>d;
 draw()}
function draw(){if(!song)return;const box=document.getElementById('strips');if(!box)return;const sx=box.scrollLeft,sy=box.scrollTop;box.innerHTML='';meters={};document.getElementById('loop').classList.toggle('on',!!S.loop);
 S.tr.forEach((t,i)=>box.append(strip(song.tracce[i],t,'t'+i,i)));
 song.effetti.forEach((f,i)=>folder(box,'f'+i,f.nome,S.fx[i],f.plugin||'Effetto di PalcoDaw',S.tr.map((t,k)=>t.w[i]!=null?[song.tracce[k],()=>t.w[i],v=>t.w[i]=v,-10]:null)));
 folder(box,'rev','Riverbero (app)',S.rev,'',S.tr.map((t,k)=>[song.tracce[k],()=>t.rev,v=>t.rev=v,-10]));
 folder(box,'echo','Echo / Delay (app)',S.echo,'',S.tr.map((t,k)=>[song.tracce[k],()=>t.echo,v=>t.echo=v,-14]));
 box.append(master());box.scrollLeft=sx;box.scrollTop=sy;panel();clock();drawWave()}
function meterBar(k){const s=$('s');meters[k]=s;return $('div',{class:'mt'},s)}
function lane(o,key){const v=$('div',{class:'val'}),f=fader({...o,label:x=>v.textContent=db(x)});if(key&&!phone)f.append(meterBar(key));return[f,v]}
function strip(info,t,key,i){const[f,v]=lane({get:()=>t.vol,set:x=>t.vol=x,def:song.tracce[i].volume},key);const n=(t.eq.on&&(t.eq.lo||t.eq.mi||t.eq.hi)?1:0)+(t.dyn.on?1:0);
 const nm=$('button',{class:'nm',onclick:()=>choose(key)},$('span',{},info.nome)),ms=$('div',{class:'ms'},$('button',{class:'m'+(t.mute?' on':''),onclick:()=>edit(()=>{t.mute=t.mute?0:1;if(t.mute)t.solo=0})},'M'),$('button',{class:'s'+(t.solo?' on':''),onclick:()=>edit(()=>{t.solo=t.solo?0:1;if(t.solo)t.mute=0})},'S')),fx=$('button',{class:'fxb'+(n?' on':''),onclick:()=>choose(key)},n?'FX '+n:'FX');
 const pan=$('div',{class:'pan'},slider({get:()=>t.pan,set:x=>t.pan=x,min:-1,max:1,def:0,centre:0,snap:0,slow:1.6}));
 return $('div',{class:'st'+(sel===key?' sel':''),style:'--c:'+(info.colore||'var(--accent)')},phone?[$('div',{class:'hd'},nm,fx,ms),$('div',{class:'row'},$('div',{class:'grow'},f),$('div',{style:'width:52px'},v))]:[nm,fx,pan,f,v,ms])}
function folder(box,key,name,f,sub,kids){kids=kids.filter(Boolean);const op=open_[key],own=key==='rev'||key==='echo',[fa,v]=lane({get:()=>f.vol,set:x=>f.vol=x,def:0});const live=kids.some(k=>k[1]()>-60);
 const nm=$('button',{class:'nm',onclick:()=>own?choose(key):toggle()},$('span',{},name));function toggle(){open_[key]=!op;draw()}
 const o=$('button',{class:'fxb'+(live?' on':''),onclick:toggle},(op?'▾ ':'▸ ')+'Mandate'),m=$('div',{class:'ms'},$('button',{class:'m'+(f.mute?' on':''),onclick:()=>edit(()=>f.mute=f.mute?0:1)},'M'));
 box.append($('div',{class:'st fx'+(sel===key?' sel':'')},phone?[$('div',{class:'hd'},nm,o,m),$('div',{class:'row'},$('div',{class:'grow'},fa),$('div',{style:'width:52px'},v))]:[nm,own?$('button',{class:'fxb',onclick:()=>choose(key)},'Regola'):$('div',{class:'dim small cut',style:'min-height:40px;white-space:normal;line-height:1.2'},sub),o,fa,v,m]));
 if(op)for(const[info,get,set,def]of kids){const[c,cv]=lane({get:()=>Math.max(-60,get()),set:x=>set(x<=-59.9?-100:x),def,snap:null});box.append($('div',{class:'st child'},$('div',{class:'nm',style:'font-size:13px'},$('span',{},info.nome)),c,cv))}}
function master(){const m=S.master,[f,v]=lane({get:()=>m.vol,set:x=>m.vol=x,def:0},'master');return $('div',{class:'st master'+(sel==='master'?' sel':'')},phone?[$('div',{class:'hd'},$('button',{class:'nm',onclick:()=>choose('master')},$('span',{},'Master')),$('button',{class:'fxb'+(m.lim?' on':''),onclick:()=>choose('master')},'Limiter')),$('div',{class:'row'},$('div',{class:'grow'},f),$('div',{style:'width:52px'},v))]:[$('button',{class:'nm',onclick:()=>choose('master')},$('span',{},'Master')),$('button',{class:'fxb'+(m.lim?' on':''),onclick:()=>choose('master')},'Limiter'),$('button',{class:'fxb'+(m.mono?' on':''),onclick:()=>edit(()=>m.mono=m.mono?0:1)},m.mono?'Senti in mono':'Stereo'),f,v])}

/* ---------- pannello a lato ---------- */
function choose(k){sel=sel===k?null:k;draw()}
function sw(on,f,a='Acceso',b='Spento'){return $('button',{class:'sw'+(on?' on':''),onclick:()=>edit(f)},on?a:b)}
function presets(kind,base,o,apply){const u=user(kind),s=$('select',{onchange:()=>{const n=s.value;if(!n)return;edit(()=>{Object.assign(o,n.startsWith('*')?u[n.slice(1)]:base[n]);o.preset=n;apply&&apply()})}});
 const same=p=>p&&Object.keys(p).every(k=>k==='preset'||o[k]===p[k]),cur=o.preset?.startsWith('*')?u[o.preset.slice(1)]:base[o.preset];
 s.append($('optgroup',{label:'Preset'},Object.keys(base).map(n=>$('option',{value:n},n))));if(Object.keys(u).length)s.append($('optgroup',{label:'I miei preset'},Object.keys(u).map(n=>$('option',{value:'*'+n},n))));s.value=o.preset;if(cur&&!same(cur)){const x=s.options[s.selectedIndex];x.textContent+=' *'}
 return $('div',{class:'row',style:'margin-top:12px'},$('div',{class:'grow'},s),$('button',{onclick:()=>{const i=$('input',{type:'text',value:o.preset?.startsWith('*')?o.preset.slice(1):'',maxlength:40,placeholder:'Nome del preset'});dialog('Salva preset',$('p',{class:'dim'},'Lo ritrovi in ogni brano, sotto "I miei preset".'),i,buttons(['Annulla'],...(o.preset?.startsWith('*')?[['Elimina',()=>{delete u[o.preset.slice(1)];saveUser(kind,u);o.preset=Object.keys(base)[0];draw()}]]:[]),['Salva',()=>{const n=i.value.trim();if(!n)return;const c={};for(const k of Object.keys(base[Object.keys(base)[0]]).concat(kind==='dyn'?['q','mix','out','gofs']:[]))if(o[k]!=null)c[k]=o[k];u[n]=c;saveUser(kind,u);o.preset='*'+n;push();draw();toast('Preset salvato')},1]))}},'Salva'))}
function expertBox(key,kids){const e=!!expert[key];return[$('div',{class:'sec row'},$('span',{class:'grow dim'},'Regolazioni fini'),$('button',{class:'sw'+(e?' on':''),onclick:()=>{expert[key]=!e;A.savePref('esperto',JSON.stringify(expert));draw()}},'Esperto')),e?kids():null]}
function panel(){document.getElementById('panel')?.remove();if(!sel)return;const y=panel.y&&panel.k===sel+tab?panel.y:0,b=$('div',{id:'body'}),title=$('h2',{class:'grow cut'}),put=b.append.bind(b),hd=$('div',{class:'row',style:'padding:10px 8px 8px 16px'},title,ico('x',{class:'plain','aria-label':'Chiudi',onclick:()=>choose(sel)})),p=$('div',{id:'panel'},hd);b.append=(...k)=>put(...k.flat(9).filter(x=>x!=null&&x!==false));
 if(sel[0]==='t'){const i=+sel.slice(1),t=S.tr[i],info=song.tracce[i];title.textContent=info.nome;
  if(info.stampati)hd.after($('div',{class:'dim small',style:'padding:0 16px 8px'},'Già dentro il suono: '+info.stampati));
  p.append($('div',{class:'tabs'},[['eq','EQ'],['dyn','Dinamica'],['send','Mandate']].map(([k,n])=>$('button',{class:tab===k?'on':'',onclick:()=>{tab=k;draw()}},n))));
  if(tab==='eq'){const e=t.eq,g=v=>db(v)+' dB',o=(n,k)=>ctl(n,{get:()=>e[k],set:v=>e[k]=v,min:-18,max:18,def:0,centre:0,snap:0,fmt:g,end:draw});b.append(phone?ctl('Pan',{get:()=>t.pan,set:v=>t.pan=v,min:-1,max:1,def:0,centre:0,snap:0,fmt:v=>Math.abs(v)<.01?'centro':Math.round(Math.abs(v)*100)+(v<0?' a sinistra':' a destra')}):null,$('div',{class:'row',style:'margin-top:12px'},$('span',{class:'grow'},'EQ'),sw(e.on,()=>e.on=e.on?0:1)),o('Bassi','lo'),o('Medi','mi'),o('Alti','hi'),ctl('Frequenza dei medi',{get:()=>e.mf,set:v=>e.mf=v,min:200,max:5000,log:1,def:1000,fmt:v=>v<1000?Math.round(v)+' Hz':it(v/1000)+' kHz'}))}
  if(tab==='dyn'){const d=t.dyn,red=$('div'),led=$('span',{class:'led'});meters.red=red;meters.led=led;meters.redOf=i;
   b.append($('div',{class:'row',style:'margin-top:12px'},$('span',{class:'grow'},'Dinamica'),sw(d.on,()=>{d.on=d.on?0:1;if(d.on&&d.level==null)fit(i)})),presets('dyn',DYN,d),ctl('Quanto',{get:()=>d.q,set:v=>d.q=v,min:0,max:100,step:1,def:50,fmt:v=>Math.round(v)}),
    $('div',{class:'row small dim',style:'margin-top:4px'},$('span',{class:'grow'},'Sta abbassando'),'Gate ',led),$('div',{class:'bar',style:'margin-top:6px'},red),$('button',{style:'width:100%;margin-top:14px',onclick:()=>{edit(()=>fit(i));toast('Soglie regolate su questa traccia')}},'Adatta al segnale'),
    ctl('Mix',{get:()=>d.mix,set:v=>d.mix=v,min:0,max:100,step:1,def:100,fmt:v=>Math.round(v)+'%'}),ctl('Volume d\'uscita',{get:()=>d.out||0,set:v=>d.out=v,min:-12,max:12,def:0,centre:0,snap:0,fmt:v=>db(v)+' dB'}),
    ...expertBox('dyn',()=>{const c=(n,k,min,max,f,x={})=>ctl(n,{get:()=>d[k]??0,set:v=>d[k]=v,min,max,def:(DYN[d.preset]||DYN.Voce)[k]??0,fmt:f,...x}),dB=v=>db(v)+' dB',ms=v=>Math.round(v)+' ms',h=(n,k)=>$('div',{class:'sec row'},$('span',{class:'grow'},n),sw(d[k],()=>d[k]=d[k]?0:1));
     return[h('1. Gate','gate'),c('Soglia: più sensibile o meno','gofs',-15,15,dB,{centre:0,snap:0}),c('Quanto abbassa','grange',-40,0,dB),c('Tenuta','ghold',10,600,ms),c('Chiusura','grel',30,1500,ms,{log:1}),h('2. Livellatore','lev'),c('Abbassa fino a','ldown',0,15,v=>dB(-v)),c('Alza fino a','lup',0,6,dB),h('3. Compressore','comp'),c('Soglia, rispetto al livello suonato','thr',-12,15,dB,{centre:0}),c('Rapporto','ratio',1,10,v=>it(v)+':1'),c('Attacco','atk',1,80,ms,{log:1}),c('Rilascio','rel',30,600,ms,{log:1}),h('4. Limiter','lim'),c('Tetto','ceil',-20,0,dB)]}))}
  if(tab==='send'){const g=v=>v<=-60?'spenta':db(v)+' dB',o=(n,get,set,def)=>ctl(n,{get:()=>Math.max(-60,get()),set:v=>set(v<=-59.9?-100:v),pos:toPos,from:toDb,min:-60,max:12,def,fmt:g,end:draw});
   song.effetti.forEach((f,k)=>{if(t.w[k]!=null)b.append(o(f.nome+(f.plugin?' ('+f.plugin+')':''),()=>t.w[k],v=>t.w[k]=v,song.tracce[i].mandate.find(m=>m.fx===f.id).db))});b.append(o('Riverbero dell\'app',()=>t.rev,v=>t.rev=v,-10),o('Echo / Delay dell\'app',()=>t.echo,v=>t.echo=v,-14),$('p',{class:'dim small',style:'margin-top:14px'},'Trascina da zero per far partire l\'effetto su questa traccia. Doppio tocco: valore di partenza.'))}}
 if(sel==='rev'){const r=S.rev;title.textContent='Riverbero';b.append(presets('rev',REV,r),ctl('Durata',{get:()=>r.time,set:v=>r.time=v,min:.2,max:8,log:1,def:1.6,fmt:v=>it(v)+' s'}),...expertBox('rev',()=>[ctl('Grandezza della stanza',{get:()=>r.size,set:v=>r.size=v,min:0,max:1,def:.55,fmt:v=>Math.round(v*100)+'%'}),ctl('Ritardo iniziale',{get:()=>r.pre,set:v=>r.pre=v,min:0,max:150,def:20,fmt:v=>Math.round(v)+' ms'}),ctl('Taglia i bassi sotto',{get:()=>r.low,set:v=>r.low=v,min:20,max:1000,log:1,def:200,fmt:v=>Math.round(v)+' Hz'}),ctl('Taglia gli alti sopra',{get:()=>r.high,set:v=>r.high=v,min:1500,max:18000,log:1,def:8000,fmt:v=>it(v/1000)+' kHz'}),ctl('Coda più scura',{get:()=>r.damp,set:v=>r.damp=v,min:0,max:1,def:.4,fmt:v=>Math.round(v*100)+'%'})]))}
 if(sel==='echo'){const e=S.echo;title.textContent='Echo / Delay';const q=$('select',{onchange:()=>edit(()=>e.sync=+q.value)},SYNC.map(([v,n])=>$('option',{value:v},n)));q.value=String(SYNC.reduce((a,x)=>Math.abs(x[0]-e.sync)<Math.abs(a-e.sync)?x[0]:a,99));
  b.append(presets('echo',ECHO,e),$('div',{class:'ctl'},$('div',{class:'row',style:'margin-bottom:8px'},$('span',{},'Tempo'),$('span',{class:'val',id:'tempo'})),q),e.sync?null:ctl('Millisecondi',{get:()=>e.ms,set:v=>{e.ms=v;tempo()},min:20,max:1500,log:1,def:375,fmt:v=>Math.round(v)+' ms'}),$('div',{class:'ctl'},$('button',{id:'tap',onpointerdown:tap},'TAP')),
   ctl('Ripetizioni',{get:()=>e.fb,set:v=>e.fb=v,min:0,max:.9,def:.35,fmt:v=>Math.round(v*100)+'%'}),...expertBox('echo',()=>[$('div',{class:'ctl row'},$('span',{class:'grow'},'Rimbalza tra sinistra e destra'),sw(e.ping,()=>e.ping=e.ping?0:1)),ctl('Si abbassa mentre suoni',{get:()=>e.duck,set:v=>e.duck=v,min:0,max:1,def:0,fmt:v=>Math.round(v*100)+'%'}),ctl('Taglia i bassi sotto',{get:()=>e.low,set:v=>e.low=v,min:20,max:1000,log:1,def:200,fmt:v=>Math.round(v)+' Hz'}),ctl('Taglia gli alti sopra',{get:()=>e.high,set:v=>e.high=v,min:1000,max:16000,log:1,def:5000,fmt:v=>it(v/1000)+' kHz'})]))}
 if(sel==='master'){const m=S.master;title.textContent='Master';b.append($('div',{class:'row',style:'margin-top:12px'},$('span',{class:'grow'},'Limiter: non fa mai superare il tetto'),sw(m.lim,()=>m.lim=m.lim?0:1)),ctl('Tetto',{get:()=>m.ceil,set:v=>m.ceil=v,min:-6,max:0,step:.1,def:-1,fmt:v=>db(v)+' dB'}),$('div',{class:'row small dim',style:'margin-top:8px'},'Sta abbassando'),$('div',{class:'bar',style:'margin-top:6px'},meters.red=$('div')),$('p',{class:'dim small',style:'margin-top:14px'},'Per un mix più forte alza il fader del Master: il limiter ferma i picchi. Se la barra lavora sempre, torna un po\' indietro.'),$('div',{class:'sec row'},$('span',{class:'grow'},'Ascolto in mono (il file resta stereo)'),sw(m.mono,()=>m.mono=m.mono?0:1)));meters.redOf='m'}
 p.append(b);document.getElementById('strips').parentNode.append(p);b.scrollTop=y;b.onscroll=()=>{panel.y=b.scrollTop;panel.k=sel+tab};tempo()}
function fit(i){const v=A.measure(i).split(',').map(Number);if(v.length<3)return;const e=S.tr[i].dyn;e.floor=v[0];e.level=v[1]}
function tempo(){const t=document.getElementById('tempo');if(t)t.textContent=Math.round(echoMs())+' ms'+(S.echo.sync?'  a '+it(S.bpm)+' BPM':'')}
let taps=[];function tap(){const n=performance.now();if(taps.length&&n-taps[taps.length-1]>2200)taps=[];taps.push(n);if(taps.length>8)taps.shift();if(taps.length>=3){const ms=(n-taps[0])/(taps.length-1);if(taps.length===3)grab(),drop();S.bpm=clamp(Math.round(600000/ms)/10,40,260);if(!S.echo.sync)S.echo.ms=ms;push();tempo()}}

/* ---------- marker, loop, tempo ---------- */
function markers(){const l=S.mk.slice().sort((a,b)=>a.s-b.s);dialog('Marker',$('div',{class:'menu'},l.map(m=>$('div',{class:'row',style:'margin-top:8px'},$('button',{class:'grow',style:'margin:0',onclick:()=>{closeDialog();pos=m.s;A.seek(pos);clock();drawWave()}},m.n+'   '+mmss(m.s)),ico('x',{style:'width:48px;margin:0','aria-label':'Elimina marker',onclick:()=>{edit(()=>S.mk.splice(S.mk.indexOf(m),1));markers()}})))),buttons(['Chiudi'],['+ Marker qui ('+mmss(pos)+')',()=>{const at=pos,i=$('input',{type:'text',value:'Marker '+(S.mk.length+1),maxlength:40});dialog('Nuovo marker a '+mmss(at),$('p',{}),i,buttons(['Annulla'],['Aggiungi',()=>edit(()=>S.mk.push({n:i.value.trim()||'Marker',s:at})),1]))},1]))}
const points=()=>[{n:'Inizio',s:0},...S.mk.filter(m=>m.s>.05&&m.s<dur()-.05).sort((a,b)=>a.s-b.s),{n:'Fine',s:dur()}];
function range(a,b){const p=points(),mk=v=>{const s=$('select',{},p.map((m,i)=>$('option',{value:i},m.n+'  '+mmss(m.s))));s.value=v;return s},x=mk(a),y=mk(b);return{x,y,get:()=>{const u=p[x.value].s,v=p[y.value].s;return[Math.min(u,v),Math.max(u,v)]}}}
function loopDialog(){if(S.loop){edit(()=>S.loop=null);applyLoop();return}const p=points();let i=0;p.forEach((m,k)=>{if(m.s<=pos&&k<p.length-1)i=k});const r=range(i,i+1);dialog('Ripeti un tratto',$('p',{class:'dim'},'Dal'),r.x,$('p',{class:'dim'},'al'),r.y,buttons(['Annulla'],['Ripeti',()=>{const v=r.get();if(v[1]-v[0]<.5)return toast('Il tratto è vuoto');edit(()=>S.loop=v);applyLoop()},1]))}
function applyLoop(){S.loop?A.loop(S.loop[0],S.loop[1]):A.loop(0,0)}
function songMenu(){const g=document.body.classList.contains('grigio');dialog(song.titolo,$('div',{class:'menu'},$('button',{onclick:()=>{closeDialog();keep();A.sendToComputer(song.id,JSON.stringify(S))}},'Invia il mix al computer...'),$('button',{onclick:()=>dialog('Ricomincio da capo?',$('p',{},'Il mix torna com\'era quando l\'hai esportato da PalcoDaw. Se cambi idea, premi Annulla.'),buttons(['No'],['Ricomincia',()=>{edit(()=>S=fresh(song));applyLoop()}]))},'Rimetti il mix di partenza...'),$('button',{onclick:()=>{closeDialog();theme(!g)}},g?'Aspetto scuro':'Aspetto grigio, per quando c\'è luce'),$('button',{onclick:()=>{closeDialog();toast('Controllo...');A.check(true)}},'Controlla aggiornamenti')),$('p',{class:'dim small',id:'cpu'}),buttons(['Chiudi']))}
function exportDialog(){const p=points(),r=range(S.loop?Math.max(0,p.findIndex(m=>m.s===S.loop[0])):0,S.loop&&p.some(m=>m.s===S.loop[1])?p.findIndex(m=>m.s===S.loop[1]):p.length-1),n=$('input',{type:'text',value:song.titolo,maxlength:80}),k=$('select',{},[[128,'MP3 128: Social, leggero da inviare'],[192,'MP3 192'],[320,'MP3 320: qualità alta'],[0,'WAV 24 bit']].map(([v,t])=>$('option',{value:v},t)));k.value=A.loadPref('kbps')||'320';let norm=A.loadPref('norm')==='1';const b=$('button',{class:'sw'+(norm?' on':''),onclick:()=>{norm=!norm;b.className='sw'+(norm?' on':'');b.textContent=norm?'Acceso':'Spento'}},norm?'Acceso':'Spento');
 dialog('Esporta il mix',$('p',{class:'dim'},'Nome'),n,$('p',{class:'dim'},'Dal'),r.x,$('p',{class:'dim'},'al'),r.y,$('p',{class:'dim'},'Formato'),k,$('div',{class:'row',style:'flex-wrap:nowrap'},$('span',{class:'grow'},'Normalizza: volume al massimo senza distorcere'),b),
  buttons(['Annulla'],['Esporta',()=>{const v=r.get();if(v[1]-v[0]<.2)return toast('Il tratto è vuoto');A.savePref('kbps',k.value);A.savePref('norm',norm?'1':'');push();A.export(n.value.trim()||song.titolo,v[0],v[1],+k.value,norm);UI.progress('Creo il mix...',0)},1]))}

/* ---------- orologio, onda, livelli ---------- */
function clock(){const t=document.getElementById('time');if(t&&song)t.textContent=mmss(pos)+' / '+mmss(dur())}
function drawWave(){const w=document.getElementById('wave');if(!w)return;const c=w.firstChild,d=devicePixelRatio||1,W=w.clientWidth,H=w.clientHeight;if(!W)return;if(c.width!==Math.round(W*d)||c.height!==Math.round(H*d)){c.width=Math.round(W*d);c.height=Math.round(H*d);peaks=null}
 const cols=Math.floor(W/3);if(!peaks)peaks=Uint8Array.from(atob(A.peaks(cols)),x=>x.charCodeAt(0));const g=c.getContext('2d'),cs=getComputedStyle(document.body),col=n=>cs.getPropertyValue(n).trim();g.setTransform(d,0,0,d,0,0);g.clearRect(0,0,W,H);const X=s=>s/dur()*W,x=X(pos);
 if(S.loop){g.fillStyle=col('--accent')+'33';g.fillRect(X(S.loop[0]),0,X(S.loop[1])-X(S.loop[0]),H)}const mid=H/2+9,h=H/2-14;for(let i=0;i<peaks.length;i++){g.fillStyle=i*3<x?col('--accent'):col('--dim');const v=Math.max(1,peaks[i]/255*h);g.fillRect(i*3,mid-v,2,2*v)}
 g.font='600 12px Inter';let edge=-1;for(const m of S.mk.slice().sort((a,b)=>a.s-b.s)){const mx=X(m.s);g.fillStyle=col('--orange');g.fillRect(mx,0,1.5,H);if(mx>edge){g.fillText(m.n,mx+5,13);edge=mx+10+g.measureText(m.n).width}}g.fillStyle=col('--text');g.fillRect(x-1,0,2,H)}
let level=[];function tick(){if(!song)return;const v=A.status().split(',').map(Number);if(v.length<6)return;const was=playing,w=document.getElementById('wave');playing=!!v[1];if(was!==playing){const p=document.getElementById('play');if(p){p.innerHTML=playing?I.pause:I.play;p.setAttribute('aria-label',playing?'Pausa':'Play')}}
 if(playing&&w&&!w.busy()){pos=S.loop?clamp(v[0],0,dur()):Math.min(v[0],dur());clock();drawWave()}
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
 back(){const d=document.getElementById('dlg');if(d){if(!d.dataset.p)closeDialog();return}if(sel)return choose(sel);if(song)return library();A.exit()}};
function size(){const p=innerWidth<640;if(p!==phone){phone=p;document.body.classList.toggle('phone',p)}if(song){draw()}}
addEventListener('resize',()=>{clearTimeout(size.t);size.t=setTimeout(size,60)});phone=innerWidth<640;document.body.classList.toggle('phone',phone);theme(A.loadPref('grigio')==='1');library();A.ready();setTimeout(()=>A.check(false),1500);
