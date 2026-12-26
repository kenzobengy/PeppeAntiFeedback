'use strict';
/* ---------- timeline: le tracce una sotto l'altra. I tagli sono solo dati (dove inizia, da dove a dove legge, volume): i file non si toccano ---------- */
const TL=(()=>{
 let sent={},all=false,x0=0,spp=0,y0=0,clip=null,tiles=new Map(),raw=[],busy=false,want=0,tab=null,liv=null,sat=[],lv=[],grid=A.loadPref('griglia')==='1';const RUL=48,GRAB=30,LOW=42;
 const T={pick:null,range:null};let PU=null;
 const D=()=>song.durata,R=()=>song.frequenza,el=id=>document.getElementById(id),len=c=>c.b-c.a,end=c=>c.s+c.b-c.a;
 // proprietari dei tagli: tracce, e il suono in comune degli effetti (segue solo quando si lavora su tutte)
 const own=i=>S.tr[i],list=o=>o.cl||[{s:0,a:0,b:D(),g:0}],own_=o=>o.cl||(o.cl=list(o)),com=()=>S.fx.filter((f,i)=>song.effetti[i].comune);
 const name=i=>song.tracce[i].nome;
 T.open=()=>{sent={};T.pick=T.range=null;if(!PU)PU=makePulisci(T,{chosen,source});PU.close();PU.read();clip=null;tiles.clear();raw=[];liv=null;sat=[];lv=[];spp=0;x0=y0=0;tab=null};
 T.send=()=>{const go=(w,o)=>{const t=o.cl?o.cl.map(c=>[c.s,c.a,c.b,Math.pow(10,c.g/20).toFixed(5)].join()).join(';'):'*';if((sent[w]??'*')!==t){sent[w]=t;A.cuts(w,t);peaks=null}};S.tr.forEach((t,i)=>go('t'+i,t));S.fx.forEach((f,i)=>go('f'+i,f))};
 T.end=()=>{if(!S.tr.some(t=>t.cl&&!t.del))return dur();let e=0;for(const t of S.tr)if(!t.del)for(const c of list(t))e=Math.max(e,end(c));return e?e/R():dur()};
 T.overview=n=>{const o=new Uint8Array(n),d=D();const ck=n+'|'+PU.version+S.tr.map(t=>t.clean?1:0);if(raw.n!==ck){raw=S.tr.map((t,i)=>bytes(A.wave(i,0,d,n,!!t.clean)));raw.n=ck}S.tr.forEach((t,i)=>{const r=raw[i];if(!r.length||t.del||t.off)return;for(const c of list(t)){const g=Math.sqrt(Math.pow(10,c.g/20)),p=Math.floor(c.s/d*n),q=Math.min(n,Math.ceil(end(c)/d*n));for(let x=p;x<q;x++){const v=Math.min(255,g*r[clamp(Math.floor((x/n*d-c.s+c.a)/d*n),0,n-1)]);if(v>o[x])o[x]=v}}});return o};
 const bytes=t=>Uint8Array.from(atob(t),x=>x.charCodeAt(0));

 // dove legge la registrazione il punto x della timeline: [inizio, punto nel file, fine del pezzo, inizio del pezzo]
 function source(i,x){const c=list(own(i)).find(c=>x>=c.s&&x<end(c));return c?[Math.round(x),Math.round(c.a+x-c.s),end(c),c.s]:null}
 // tratto della registrazione scelto per Pulisci: intervallo sul righello, o il pezzo toccato
 function chosen(i){const l=list(own(i)),r=T.range||(T.pick?.i===i&&l.length>1&&cur()?[cur().s,end(cur())]:null);if(!r)return null;let a=1/0,b=0;for(const c of l){const p=Math.max(r[0],c.s),q=Math.min(r[1],end(c));if(q>p){a=Math.min(a,c.a+p-c.s);b=Math.max(b,c.a+q-c.s)}}return b-a>R()?[a,b]:null}
 T.fresh=()=>{tiles.clear();peaks=null;raw.n=''};
 const bt=()=>beat()*R(),unit=()=>{let u=bt();if(u/spp<13)u*=num();while(u/spp<13)u*=2;return u},gridAt=p=>Math.round(Math.round(p/unit())*unit());

 /* ----- operazioni ----- */
 function splitAt(o,p){const l=own_(o),k=l.findIndex(c=>p>c.s+48&&p<end(c)-48);if(k<0)return false;const c=l[k],m=c.a+p-c.s;l.splice(k,1,{...c,b:m},{...c,s:p,a:m});return true}
 function wipe(o,p,q){splitAt(o,p);splitAt(o,q);o.cl=own_(o).filter(c=>!(c.s>=p-48&&end(c)<=q+48))}
 function close_(o,p,q){wipe(o,p,q);for(const c of o.cl)if(c.s>=p)c.s=Math.max(p,c.s-(q-p))}
 const group=()=>all?[...S.tr,...com()]:T.pick?[own(T.pick.i)]:[];
 const cur=()=>T.pick&&own(T.pick.i)?list(own(T.pick.i))[T.pick.k]:null;
 // i pezzi gemelli nelle altre tracce: stesso inizio e stessa fine
 const twins=c=>all?[...S.tr,...com()].map(o=>[o,list(o).findIndex(x=>Math.abs(x.s-c.s)<3&&Math.abs(end(x)-end(c))<3)]).filter(x=>x[1]>=0):[[own(T.pick.i),T.pick.k]];
 const find=(i,p)=>{const k=list(own(i)).findIndex(c=>p>=c.s&&p<end(c));return k<0?null:{i,k}};
 const need=()=>{if(cur())return true;toast('Prima tocca un pezzo per sceglierlo');return false};
 T.cut=()=>{const p=Math.round(pos*R());if(!all&&!T.pick)return toast('Prima tocca la traccia da dividere');let ok=false;edit(()=>{for(const o of group())if(splitAt(o,p))ok=true;const i=T.pick?.i??0;T.pick=find(i,p)},false);if(!ok)toast('Metti il cursore dentro un pezzo, poi Dividi');draw()};
 T.del=shut=>{if(!need())return;const c=cur(),p=c.s,q=end(c),i=T.pick.i;edit(()=>{for(const o of group())(shut?close_:wipe)(o,p,q);T.pick=null;
   if(shut&&all){const d=(q-p)/R(),a=p/R(),b=q/R();S.mk=S.mk.filter(m=>m.s<=a||m.s>=b).map(m=>m.s>=b?{...m,s:m.s-d}:m);if(S.loop&&S.loop[1]>a)S.loop=null}});applyLoop();
  if(!all){if(shut)toast('Dopo questo punto '+name(i)+' è spostata e non è più a tempo con le altre. Se non lo volevi, premi Annulla.',7000);else if(song.effetti.some(f=>f.comune))toast('Il riverbero di questo pezzo può restare: è in comune con le altre tracce.',6000)}};
 T.copy=quiet=>{if(!need())return;const c=cur(),p=c.s,q=end(c),part=o=>{const t={cl:list(o).map(x=>({...x}))};splitAt(t,p);splitAt(t,q);return t.cl.filter(x=>x.s>=p-48&&end(x)<=q+48).map(x=>({...x,s:Math.max(0,x.s-p)}))};
  clip={len:q-p,all,i:T.pick.i,tr:all?S.tr.map(part):[part(own(T.pick.i))],fx:all?S.fx.map(part):null};if(quiet!==true)toast(all?'Copiato da tutte le tracce':'Copiato da '+name(T.pick.i));T.build()};
 T.cutOut=()=>{if(!need())return;T.copy(true);T.del(false);toast('Tagliato: metti il cursore dove vuoi e premi Incolla')};
 T.twice=()=>{if(!need())return;const keep=clip,p=pos;T.copy(true);pos=end(cur())/R();T.paste(true);clip=keep;pos=p;T.build()};
 T.paste=quiet=>{if(!clip)return;const p=Math.round(pos*R()),q=p+clip.len;if(q>D()+R()*.02)return toast('Qui non ci sta: supera la fine del brano');
  edit(()=>{const put=(o,l)=>{wipe(o,p,q);o.cl.push(...l.map(x=>({...x,s:x.s+p})));o.cl.sort((a,b)=>a.s-b.s)};if(clip.all){S.tr.forEach((t,i)=>put(t,clip.tr[i]));S.fx.forEach((f,i)=>{if(song.effetti[i].comune)put(f,clip.fx[i])})}else put(own(clip.i),clip.tr[0]);T.pick=find(clip.i,p+10)});if(quiet!==true)toast(clip.all?'Incollato su tutte le tracce':'Incollato su '+name(clip.i))};
 T.vol=()=>{if(!need())return;const c=cur(),i=T.pick.i;const s=ctl('Gain di questo pezzo',{get:()=>c0().g,set:v=>c0().g=v,min:-24,max:18,def:0,centre:0,snap:0,fmt:v=>db(v)+' dB',end:()=>paint()});function c0(){return own_(own(i))[list(own(i)).findIndex(x=>x.s===c.s)]}
  dialog(name(i),s,$('p',{class:'dim small'},'Cambia solo questo pezzo. Puoi ascoltare mentre lo regoli.'),$('div',{class:'row'},$('button',{onclick:()=>{A.seek(pos=c.s/R());A.play()}},'Ascolta da qui'),$('button',{class:'big',onclick:()=>{closeDialog();draw()}},'Va bene')))};
 T.drop=()=>{T.pick=null;T.build()};

 /* ----- Livella i cambi di gain ----- */
 const FR=()=>Math.round(R()/10);
 T.shut=()=>{if(PU?.close()){if(song&&view==='time')draw();return true}if(!liv)return false;stopTry();liv=null;draw();return true};
 T.levels=()=>{PU.close();lv=[];sat=[];S.tr.forEach((t,i)=>{const b=bytes(A.levels(i)),l=new Float32Array(b.length>>1),q=[];for(let k=0;k<l.length;k++){l[k]=b[2*k]/2-120;if(b[2*k+1])q.push(k)}lv.push(l);sat.push(q)});if(lv.some(l=>!l.length))return toast('Non riesco a leggere le tracce.');
  const on=LV.band(lv);liv=lv.map((l,i)=>{const o=LV.find(l,on);if(o.length<2)return null;const w=o.map(x=>{let n=0;for(let t=x.a;t<x.b;t++)n+=on[t]||0;return n});return{o,ref:w.indexOf(Math.max(...w)),st:o.map(()=>({fix:0,done:null}))}});draw()};
 const gain=(v,k)=>clamp(Math.round((v.o[v.ref].lev-v.o[k].lev+v.st[k].fix)*2)/2,-24,k===v.ref?0:12);
 // cambia il gain di un tratto della registrazione, ovunque siano finiti i suoi pezzi
 function gainOn(o,p,q,g){const l=own_(o);for(const x of[p,q])for(let k=0;k<l.length;k++){const c=l[k];if(x>c.a+48&&x<c.b-48){const m=c.s+x-c.a;l.splice(k,1,{...c,b:x},{...c,s:m,a:x});k++}}for(const c of l)if(c.a>=p-48&&c.b<=q+48)c.g=clamp(+(c.g+g).toFixed(2),-24,24)}
 const span=(v,k)=>[v.o[k].a*FR(),k===v.o.length-1?D():v.o[k].b*FR()];
 let trying=null;function stopTry(){if(!trying)return;trying=null;delete sent.t_;A.stop();for(const w in sent)if(w[0]==='t')sent[w]='?';T.send()}
 const where=(i,x)=>{const c=list(own(i)).find(c=>x>=c.a&&x<c.b);return c?c.s+x-c.a:null};
 function listen(i,k,fix){const v=liv[i],[p,q]=span(v,k);if(trying===i+':'+k+fix){stopTry();return draw()}stopTry();const t={cl:list(own(i)).map(c=>({...c}))};if(fix&&!v.st[k].done)gainOn(t,p,q,gain(v,k));if(!fix&&v.st[k].done)gainOn(t,p,q,-gain(v,k));
  A.cuts('t'+i,t.cl.map(c=>[c.s,c.a,c.b,Math.pow(10,c.g/20).toFixed(5)].join()).join(';'));sent['t'+i]='?';trying=i+':'+k+fix;
  // si parte poco prima del cambio, dove tutti e due i lati suonano
  let x=k?p:q-4*R();const l=lv[i],loud=LV.pct(l,.9)-20;if(k){let f=Math.round(p/FR());for(let n=0;n<1200&&f+n<l.length;n++)if(l[f+n]>loud){x=(f+n)*FR();break}x-=3*R()}const s=where(i,Math.max(0,x))??where(i,p+48);if(s==null){stopTry();return toast('Questo tratto non è più nella timeline')}pos=s/R();A.seek(pos);A.play();T.centre();draw()}
 const accept=(i,k,yes)=>{const v=liv[i],[p,q]=span(v,k),s=v.st[k],g=gain(v,k);stopTry();if(yes===!!s.done){s.done=yes?true:false;return draw()}edit(()=>gainOn(own(i),p,q,yes?g:-g),false);s.done=yes;T.pick=null;draw()};
 T.side=()=>{if(PU.side())return;if(!liv)return;const b=$('div',{id:'body'}),hd=$('div',{class:'row',style:'padding:10px 8px 8px 16px'},$('h2',{class:'grow cut'},'Livella i cambi di gain'),ico('x',{class:'plain','aria-label':'Chiudi',onclick:T.shut})),y=T.side.y||0;const add=(...k)=>b.append(...k.flat(9).filter(Boolean));
  const none=liv.map((v,i)=>v?null:name(i)).filter(Boolean);if(liv.some(Boolean))add($('p',{class:'dim small',style:'margin-top:6px'},'Qui il livello cambia e resta cambiato. Scegli il tratto che suona giusto: gli altri si adeguano a quello. Non cambia niente finché non premi Va bene.'));
  liv.forEach((v,i)=>{if(!v)return;add($('h2',{style:'margin-top:16px'},name(i)),song.tracce[i].stampati?$('p',{class:'dim small'},song.tracce[i].stampati+' è già dentro il suono: qui torna uguale il volume, non la distorsione.'):null);
   v.o.forEach((x,k)=>{const s=v.st[k],g=gain(v,k),ref=k===v.ref,need=v.o[v.ref].lev-x.lev,any=v.st.some(z=>z.done),nudge=d=>()=>{const u=s.done;if(u)accept(i,k,false);s.fix=clamp(s.fix+d,-24,24);if(u)accept(i,k,true);else draw()};
    add($('div',{class:'tr'+(ref?' ref':'')},$('div',{class:'row'},$('span',{class:'grow',style:'font-weight:600'},mmss(x.a/10)+' – '+mmss(x.b/10)),ref?$('span',{class:'val'},'Suona giusto'):$('button',{disabled:any?'':false,onclick:()=>{stopTry();v.ref=k;v.st.forEach(z=>z.fix=0);draw()}},'Usa questo')),
     ref?null:$('div',{},$('div',{class:'row',style:'margin-top:8px'},$('span',{class:'grow'},'Gain'),$('button',{'aria-label':'Meno',onclick:nudge(-.5)},'−'),$('span',{class:'val',style:'min-width:72px'},db(g)+' dB'),$('button',{'aria-label':'Più',onclick:nudge(.5)},'+')),need>12.4&&!s.fix?$('p',{class:'dim small'},'Servirebbero '+db(need)+' dB: mi fermo a +12 per non alzare troppo il fruscio.'):null,
      $('div',{class:'row',style:'margin-top:8px'},$('button',{class:trying===i+':'+k+false?'on':'',onclick:()=>listen(i,k,false)},'▶ Prima'),$('button',{class:trying===i+':'+k+true?'on':'',onclick:()=>listen(i,k,true)},'▶ Dopo'),$('button',{class:'yes'+(s.done?' on':''),onclick:()=>accept(i,k,true)},'✓ Va bene'),$('button',{class:s.done===false?'on':'',onclick:()=>accept(i,k,false)},'✗ Lascia così')))))})});
  if(none.length)add($('p',{class:'dim small',style:'margin-top:16px'},(liv.some(Boolean)?'Nessun cambio trovato: ':'Non trovo cambi di gain in: ')+none.join(', ')+'. Se ne senti uno, taglia il pezzo e usa Gain a mano.'));
  const q=sat.map((s,i)=>[i,s]).filter(x=>x[1].length);if(q.length){add($('div',{class:'sec'},$('h2',{},'Punti saturi'),$('p',{class:'dim small'},'Sono segnati in rosso sulle tracce. Abbassandoli suonano più piano, ma la distorsione resta.')));for(const[i,s]of q)add($('div',{class:'row',style:'margin-top:8px'},$('span',{class:'grow'},name(i)+': '+s.length),$('button',{onclick:()=>{const now=pos*R();let n=s.map(f=>where(i,f*FR())).filter(x=>x!=null);n=n.find(x=>x>now+R()*.3)??n[0];if(n==null)return;pos=n/R();A.seek(pos);spp=Math.min(spp,R()/12);x0=n-W()*.4*spp;view_();clock()}},'Vai al prossimo')))}
  const p=$('div',{id:'panel'},hd,b);el('tl').parentNode.append(p);b.scrollTop=y;b.onscroll=()=>T.side.y=b.scrollTop};

 /* ----- schermo ----- */
 const cv=()=>document.querySelector('#tl .cv'),W=()=>cv().clientWidth,H=()=>cv().clientHeight,X=s=>(s-x0)/spp,P=x=>x0+x*spp;let rows=[],total=0;
 function layout(){const min=phone?152:116,o=order(),big=o.filter(i=>!S.tr[i].small).length,full=big?clamp((H()-RUL-(o.length-big)*LOW)/big,min,170):min;let y=RUL;rows=[...o.map(i=>({k:'t'+i,i,o:S.tr[i],info:song.tracce[i],h:S.tr[i].small?LOW:full})),...S.fx.map((f,n)=>({k:'f'+n,f:n,o:f,info:song.effetti[n],h:f.small?LOW:min})),...ownFx().map(([k,n])=>({k,o:S[k],info:{nome:n},h:S[k].small?LOW:min})),...(ownFx().length<2?[{k:'add',o:{},h:LOW+8}]:[])];for(const r of rows){r.y=y;y+=r.h}total=y}
 const bound=()=>{const w=W();spp=clamp(spp,R()/400,D()/(w*.96));x0=clamp(x0,-20*spp,Math.max(-20*spp,D()+40*spp-w*spp));y0=clamp(y0,0,Math.max(0,total-H()))};
 T.seen=()=>cv()&&spp?[Math.max(0,x0/R()),Math.min(dur(),P(W())/R())]:[0,dur()];
 const setSolo=(o,v)=>edit(()=>{o.solo=v;if(v)o.mute=0});
 const midiB=i=>$('button',{class:'fxb',onclick:()=>MD.show(i)},'Suono');
 function head(r){if(r.k==='add')return $('div',{class:'h',style:'--c:var(--violet);top:'+(r.y-y0)+'px;height:'+r.h+'px'},$('div',{style:'padding-left:6px'},$('button',{class:'fxb',onclick:addOwn},'+ Effetto')));const o=r.o,t=r.i!=null,fx=r.f!=null,k=r.k,low=r.h<=LOW,c=t?r.info.colore||'var(--accent)':'var(--violet)',val=$('span',{class:'val'}),n=o.ch?busyFx(o.ch):0;
  const fold=ico(low?'shut':'open',{class:'ar','aria-label':low?'Riapri la traccia':'Riduci la traccia',onclick:()=>edit(()=>o.small=low?0:1)}),more=ico('more',{class:'plain','aria-label':'Opzioni della traccia',onclick:()=>t?trackMenu(r.i):fxMenu(r)}),nm=$('button',{class:'nm cut',onclick:()=>choose(k)},r.info.nome),
   M=$('button',{class:'m'+(o.mute?' on':''),onclick:()=>edit(()=>{o.mute=o.mute?0:1;if(o.mute)o.solo=0})},'M'),So=t||fx?$('button',{class:'s'+(o.solo?' on':''),onclick:()=>setSolo(o,o.solo?0:1)},'S'):null,FX=$('button',{class:'fxb'+(n?' on':''),onclick:()=>t||fx?fxPopup(k):choose(k)},t||fx?(n?'FX '+n:'FX'):'Regola'),icon=t?$('span',{class:'ic',html:trackIcon(r.info.tipo)}):null;
  const e=$('div',{class:'h'+(sel===k||(t&&T.pick?.i===r.i)?' sel':'')+(o.off?' off':''),style:'--c:'+c+';top:'+(r.y-y0)+'px;height:'+r.h+'px'});
  const mt=()=>{const z=$('s');z.flat=true;meters[k]=z;return $('div',{class:'mh'},z)},vol=()=>$('div',{},phone?null:$('span',{class:'lb'},'Volume'),slider({get:()=>o.vol,set:x=>o.vol=x,pos:toPos,from:toDb,min:-60,max:12,snap:0,slow:1.7,def:t?song.tracce[r.i].volume:0,label:x=>val.textContent=db(x)+' dB'}),val);
  if(low)e.append($('div',{},fold,icon,nm,M,So));
  else if(phone)e.append($('div',{},fold,icon,nm,more),$('div',{},M,So,FX),t?$('div',{},S.tr[r.i].midi?midiB(r.i):PU.button(r.i),mt()):$('div',{},mt()),vol());
  else e.append($('div',{},fold,more,icon,nm,M,So),$('div',{style:'padding-left:6px'},t?(S.tr[r.i].midi?midiB(r.i):PU.button(r.i)):$('span',{class:'lb',style:'padding:0 6px 0 0'},'Effetto condiviso'),FX,mt()),vol());
  return e}
 const busyFx=ch=>ch.filter(n=>n.on&&(n.k!=='eq'||n.lo||n.mi||n.hi)).length;
 /* ----- menu della traccia: gli stessi di PalcoDaw, senza la registrazione ----- */
 const menu=(title,...l)=>dialog(title,$('div',{class:'menu'},l.filter(Boolean).map(([n,f,dis])=>$('button',{disabled:dis?'':false,onclick:()=>{closeDialog();f()}},n))),buttons(['Chiudi']));
 function viewMenu(o){const A_=[...S.tr,...S.fx,S.rev,S.echo];menu('Vista ridotta',[o.small?'Riapri questa':'Riduci questa',()=>edit(()=>o.small=o.small?0:1)],['Riduci tutte tranne questa',()=>edit(()=>A_.forEach(x=>x.small=x===o?0:1))],['Riapri tutte',()=>edit(()=>A_.forEach(x=>x.small=0))])}
 function openEq(i){const t=own(i);let j=t.ch.findIndex(n=>n.k==='eq');if(j<0){if(t.ch.length>=MAXFX)return toast('Al massimo '+MAXFX+' effetti per traccia.');edit(()=>t.ch.unshift(newFx('eq')),false);j=0}tab='eq';tabAt=j;sel=null;choose('t'+i)}
 function trackMenu(i){const t=own(i),l=order(),at=l.indexOf(i),go=d=>()=>edit(()=>{l.splice(at,1);l.splice(at+d,0,i);S.ord=l});
  menu(name(i),['Rinomina...',()=>rename('Rinomina la traccia',name(i),n=>edit(()=>t.nome=n))],['Apri EQ',()=>openEq(i)],['Effetti...',()=>fxPopup('t'+i)],S.tr[i].midi?['Suono e note...',()=>MD.show(i)]:['Pulisci...',()=>PU.show(i)],['Colore...',()=>dialog('Colore di '+name(i),$('div',{class:'pick'},$('button',{onclick:()=>{closeDialog();edit(()=>delete t.colore)}},$('i',{style:'background:'+(base.t[i][1]||'var(--accent)')}),'Di partenza'),COLS.map(([n,c])=>$('button',{onclick:()=>{closeDialog();edit(()=>t.colore=c)}},$('i',{style:'background:'+c}),n))),buttons(['Chiudi']))],
   ['Icona...',()=>dialog('Icona di '+name(i),$('div',{class:'pick'},$('button',{onclick:()=>{closeDialog();edit(()=>t.tipo='')}},'Nessuna'),Object.keys(ICO).map(k=>$('button',{html:trackIcon(k)+ICO[k][0],onclick:()=>{closeDialog();edit(()=>t.tipo=k)}}))),buttons(['Chiudi']))],['Sposta in alto',go(-1),at===0],['Sposta in basso',go(1),at===l.length-1],song.tracce[i].mono?null:[t.mono?'Rendi stereo':'Rendi mono',()=>edit(()=>t.mono=t.mono?0:1)],['Vista ridotta...',()=>viewMenu(t)],
   [t.off?'Riattiva traccia':'Disattiva traccia',()=>edit(()=>t.off=t.off?0:1)],['Elimina traccia',()=>{edit(()=>{t.del=1;t.solo=0;if(T.pick?.i===i)T.pick=null;if(sel==='t'+i)sel=null});toast('Eliminata dal mix. Torna con Annulla, o dal menu in alto: Rimetti le tracce eliminate.',6000)},l.length<2])}
 function fxMenu(r){menu(r.info.nome,r.f!=null?['Rinomina...',()=>rename('Rinomina',r.info.nome,n=>edit(()=>r.o.nome=n))]:null,r.f!=null?['Effetti...',()=>fxPopup(r.k)]:['Regola...',()=>{sel=null;choose(r.k)}],['Vista ridotta...',()=>viewMenu(r.o)],r.f!=null?null:['Togli',()=>dropOwn(r.k)])}
 function clipMenu(){if(!need())return;const c=cur(),i=T.pick.i;menu(name(i),['Duplica',T.twice],['Ripeti questo pezzo',()=>{edit(()=>S.loop=[c.s/R(),end(c)/R()]);applyLoop()}],S.loop?['Togli la ripetizione',()=>{edit(()=>S.loop=null);applyLoop()}]:null,['Marker qui',()=>newMarker(pos)],S.tr[i].midi?null:['Pulisci...',()=>PU.show(i)],['Elimina e chiudi il vuoto',()=>T.del(true)])}
 T.build=()=>{const t=el('tl');if(!t||view!=='time')return;if(!t.firstChild)make(t);if(!W())return;if(!spp){spp=D()/(W()*.96);x0=-20*spp}layout();bound();
  const h=t.querySelector('.heads');h.innerHTML='';for(const r of rows)h.append(head(r));h.append($('div',{class:'h',style:'top:0;height:'+RUL+'px;z-index:2;border-left:0'},$('span',{class:'dim small',style:'padding-left:8px'},grid?'Griglia accesa':'')));
  const b=t.querySelector('.tools'),sx=b.scrollLeft,c=cur(),off=x=>x?false:'',solo=[...S.tr,...S.fx].some(x=>x.solo);b.innerHTML='';
  if(T.range)b.append($('button',{class:'big',style:'min-height:46px',onclick:()=>{edit(()=>S.loop=T.range.map(x=>x/R()));applyLoop()}},'Ripeti la selezione'),$('button',{onclick:()=>{T.range=null;T.build()}},'Togli selezione'));
  b.append($('button',{class:all?'on':'',onclick:()=>{all=!all;T.build();toast(all?'Lavori su tutte le tracce insieme: restano a tempo':'Lavori solo sulla traccia che tocchi')}},all?'Tutte le tracce':'Una traccia'),
   $('button',{class:T.range?'':'big',style:'min-height:46px',onclick:T.cut},'Dividi'),$('button',{disabled:off(c),onclick:T.cutOut},'Taglia'),$('button',{disabled:off(c),onclick:T.copy},'Copia'),$('button',{disabled:off(clip),onclick:T.paste},'Incolla'),$('button',{disabled:off(c),onclick:()=>T.del(false)},'Elimina'),$('button',{disabled:off(c),onclick:T.vol},'Gain'+(c&&c.g?' '+db(c.g):'')),$('button',{disabled:off(c),onclick:clipMenu},'Altro...'),
   $('button',{class:grid?'on':'',onclick:()=>{grid=!grid;A.savePref('griglia',grid?'1':'');T.build()}},'Griglia'),$('button',{disabled:off(solo),onclick:()=>edit(()=>[...S.tr,...S.fx].forEach(x=>x.solo=0))},'Togli Solo'),$('button',{class:liv?'on':'',onclick:()=>{if(liv){T.shut();return}if(sel)choose(sel);UI.progress('Ascolto le tracce...',0);A.measureLevels()}},'Livella'),
   $('button',{'aria-label':'Allontana',onclick:()=>zoom(2,W()/2)},'−'),$('button',{'aria-label':'Avvicina',onclick:()=>zoom(.5,W()/2)},'+'),$('button',{onclick:()=>{spp=D()/(W()*.96);x0=-20*spp;view_()}},'Vedi tutto'));b.scrollLeft=sx;paint()};
 function zoom(f,at){const p=pos*R(),inside=X(p)>0&&X(p)<W();if(inside&&at===W()/2)at=X(p);const s=P(at);spp*=f;bound();x0=s-at*spp;view_()}
 const view_=()=>{bound();const h=document.querySelectorAll('#tl .heads .h');rows.forEach((r,i)=>{if(h[i])h[i].style.top=r.y-y0+'px'});paint();drawWave()};
 function ctx(c){const d=devicePixelRatio||1,w=W(),h=H();if(c.width!==Math.round(w*d)||c.height!==Math.round(h*d)){c.width=Math.round(w*d);c.height=Math.round(h*d)}const g=c.getContext('2d');g.setTransform(d,0,0,d,0,0);g.clearRect(0,0,w,h);return g}
 function tile(i,k,n){const cl=!!own(i).clean,key=i+':'+k+':'+n+(cl?'p':'');let t=tiles.get(key);if(t)return t;if(want<=0){busy=true;return null}want--;const w=512*Math.pow(2,k);if(tiles.size>900)tiles.clear();t=bytes(A.wave(i,n*w,(n+1)*w,512,cl));tiles.set(key,t);return t}
 function paint(){if(!cv()||!W()||!song)return;const g=ctx(cv().children[0]),cs=getComputedStyle(document.body),col=n=>cs.getPropertyValue(n).trim(),w=W(),h=H();want=14;busy=false;const k=Math.max(0,Math.floor(Math.log2(spp*2))),per=Math.pow(2,k);
  rows.forEach(r_=>{const{o,i,h:rh}=r_,y=r_.y-y0;if(y>h||y+rh<RUL)return;g.fillStyle=col('--groove');g.fillRect(0,y+1,w,rh-2);if(i==null)return;const quiet=o.mute||o.off||(S.tr.some(t=>t.solo&&!t.del)&&!o.solo),c0=song.tracce[i].colore||col('--accent');
   list(o).forEach((c,n)=>{const a=X(c.s),b=X(end(c));if(b<0||a>w)return;const on=T.pick&&T.pick.i===i&&T.pick.k===n,mate=!on&&all&&cur()&&Math.abs(c.s-cur().s)<3&&Math.abs(end(c)-end(cur()))<3,l=Math.max(a,-4),r=Math.min(b,w+4),yy=y+3,hh=rh-6;
    g.globalAlpha=quiet?.35:1;g.fillStyle=c0;g.save();g.globalAlpha*=on?.42:mate?.32:.2;g.fillRect(l,yy,Math.max(1,r-l-1),hh);g.restore();
    const mid=yy+hh/2,m=hh/2-3,amp=Math.pow(10,c.g/20);g.fillStyle=c0;for(let x=Math.max(0,Math.floor(a/2)*2);x<Math.min(w,b-1);x+=2){if(x<a)continue;const q0=c.a+(P(x)-c.s),c1=Math.floor(q0/per),c2=Math.max(c1,Math.floor((q0+2*spp)/per)-1);let v=0;for(let q=c1;q<=c2;q++){if(q<0)continue;const t=tile(i,k,q>>9);if(t&&t[q&511]>v)v=t[q&511]}v/=255;v=Math.min(1,v*v*amp);v=Math.sqrt(v);g.fillRect(x,mid-Math.max(.5,v*m),1.4,Math.max(1,2*v*m))}
    g.globalAlpha=1;g.fillStyle=col('--bg');g.fillRect(b-1,yy,1.5,hh);if(on||mate){g.strokeStyle=on?col('--text'):c0;g.lineWidth=on?2:1.5;g.strokeRect(l+1,yy+1,Math.max(2,r-l-3),hh-2)}
    if(on){g.fillStyle=col('--text');for(const[x,d]of[[a,1],[b,-1]])if(x>-20&&x<w+20){const xx=d>0?x+1:x-13;g.fillRect(xx,mid-22,12,44);g.fillStyle=col('--bg');g.fillRect(xx+4,mid-10,1.5,20);g.fillRect(xx+7,mid-10,1.5,20);g.fillStyle=col('--text')}}
    if(sat[i]?.length){g.fillStyle=col('--red');let last=-9;for(const f of sat[i]){const q=f*FR();if(q<c.a||q>=c.b)continue;const x=X(c.s+q-c.a);if(x<0||x>w||x-last<2)continue;last=x;g.fillRect(x-1,yy,3,9)}}
    if(liv?.[i])for(const z of liv[i].o.slice(1)){const q=z.a*FR();if(q<c.a-9||q>=c.b)continue;const x=X(c.s+q-c.a);g.fillStyle=col('--text');for(let yq=yy;yq<yy+hh;yq+=9)g.fillRect(x-1,yq,2,5)}
    if(c.g&&r-l>50){g.font='600 12px Inter';const s=db(c.g)+' dB',tw=g.measureText(s).width,tx=Math.max(l,0)+(on?18:6);g.fillStyle=col('--bg');g.globalAlpha=.75;g.fillRect(tx-3,yy+3,tw+6,17);g.globalAlpha=1;g.fillStyle=col('--text');g.fillText(s,tx,yy+16)}})});
  // righello, marker, tratto ripetuto
  g.fillStyle=col('--panel');g.fillRect(0,0,w,RUL);if(S.loop){g.fillStyle=col('--accent');g.globalAlpha=.3;g.fillRect(X(S.loop[0]*R()),0,(S.loop[1]-S.loop[0])*R()/spp,h);g.globalAlpha=1}
  if(T.range){const a=X(T.range[0]),b=X(T.range[1]);g.fillStyle=col('--text');g.globalAlpha=.14;g.fillRect(a,0,b-a,h);g.globalAlpha=1;g.fillRect(a,0,1.5,h);g.fillRect(b-1.5,0,1.5,h)}
  g.font='500 12px Inter';if(grid){const u=unit(),B=bt()*num();for(let q=Math.max(0,Math.ceil(x0/u));q*u<Math.min(P(w),D());q++){const bar=Math.abs(q*u/B-Math.round(q*u/B))<1e-6;g.fillStyle=col(bar?'--dim':'--line');g.globalAlpha=bar?.35:.8;g.fillRect(X(q*u),RUL,1,h)}g.globalAlpha=1}
  let nb=1;const bw=bt()*num();while(nb*bw/spp<44)nb*=2;g.fillStyle=col('--text');for(let q=Math.max(0,Math.ceil(x0/bw/nb)*nb);q*bw<Math.min(P(w),D());q+=nb){const x=X(q*bw);g.fillRect(x,18,1,13);g.fillText(q+1,x+4,29)}
  const st=[.1,.25,.5,1,2,5,10,15,30,60,120,300,600,1200].find(s=>s*R()/spp>=74)||3600;for(let s=Math.max(0,Math.ceil(x0/R()/st)*st);s*R()<Math.min(P(w),D());s+=st){const x=X(s*R());if(!grid){g.fillStyle=col('--line');g.fillRect(x,RUL,1,h)}g.fillStyle=col('--dim');g.fillRect(x,RUL-9,1,9);g.fillText(st<1?mmss(s+1e-6)+','+String(Math.round(s%1*100)).padStart(2,'0'):mmss(s+1e-6),x+4,RUL-4)}
  g.font='600 12px Inter';let edge=-1;for(const m of S.mk.slice().sort((a,b)=>a.s-b.s)){const x=X(m.s*R());if(x<-200||x>w)continue;g.fillStyle=col('--orange');g.fillRect(x,0,1.5,h);if(x>edge){g.fillText(m.n,x+5,12);edge=x+10+g.measureText(m.n).width}}
  T.cursor();if(busy)requestAnimationFrame(()=>view==='time'&&paint())}
 T.paint=paint;
 T.cursor=()=>{const c=cv();if(!c||!spp)return;const x=X(pos*R()),e=c.lastChild;if(x<-12||x>W()+12){e.style.opacity=0;return}e.style.opacity=1;e.style.transform='translateX('+(x-9).toFixed(1)+'px)'};
 T.follow=()=>{if(!cv()||!spp||tab)return;const x=X(pos*R());if(x>W()-30||x<0){x0=pos*R()-W()*.1*spp;view_()}};
 T.centre=()=>{if(!cv()||!spp)return;const x=X(pos*R());if(x<0||x>W()){x0=pos*R()-W()/2*spp;view_()}};

 /* ----- dita ----- */
 // le testate scorrono in su e in giu insieme alle tracce
 function scrollHeads(h){let s=null,skip=false;h.addEventListener('pointerdown',e=>{skip=false;s=e.target.closest('.hs')?null:{id:e.pointerId,y:e.clientY,y0,m:false}});h.addEventListener('pointermove',e=>{if(!s||e.pointerId!==s.id)return;if(!s.m&&Math.abs(e.clientY-s.y)<9)return;s.m=skip=true;y0=s.y0+s.y-e.clientY;view_()});const up=()=>s=null;h.addEventListener('pointerup',up);h.addEventListener('pointercancel',up);h.addEventListener('click',e=>{if(skip){e.stopPropagation();e.preventDefault();skip=false}},true)}
 function make(t){const c=$('div',{class:'cv'},$('canvas'),$('div',{class:'cur'}));t.append($('div',{class:'mid'},$('div',{class:'heads'}),c),$('div',{class:'tools'}));const f=new Map();let g=null;
  const at=e=>{const r=c.getBoundingClientRect();return[e.clientX-r.left,e.clientY-r.top]},row=y=>{const r=rows.find(r=>y+y0>=r.y&&y+y0<r.y+r.h);return r&&r.i!=null?r.i:-1};scrollHeads(t.querySelector('.heads'));
  // si attacca a cursore, marker e bordi degli altri pezzi
  const snap=(p,skip)=>{const l=[0,D(),pos*R(),...S.mk.map(m=>m.s*R())];S.tr.forEach(o=>o.del||list(o).forEach(q=>{if(!skip(q))l.push(q.s,end(q))}));let b=p,d=9*spp;if(grid){b=gridAt(p);d=Math.min(Math.abs(b-p),d)}for(const v of l)if(Math.abs(v-p)<d){d=Math.abs(v-p);b=v}return Math.round(b)};
  function hold(){if(!g||g.m||g.how!=='tap')return;const c1=cur();if(!c1||g.i!==T.pick.i||P(g.x)<c1.s||P(g.x)>end(c1))return;start('move');navigator.vibrate&&navigator.vibrate(20);toast('Trascina per spostare il pezzo',1500)}
  function start(how){const c1=cur();grab();g.how=how;g.m=true;tab=how;g.tw=twins(c1).map(([o,k])=>{const l=own_(o),q=l[k];return{q,s:q.s,a:q.a,b:q.b,lo:k?end(l[k-1]):0,hi:k+1<l.length?l[k+1].s:D()}});g.s=c1.s;g.e=end(c1)}
  const move=x=>{const d=Math.round((x-g.x)*spp),me=q=>g.tw.some(t=>t.q===q),min=Math.round(R()*.05);let v;
   if(g.how==='left'){v=snap(g.s+d,me)-g.s;for(const t of g.tw)v=clamp(v,Math.max(t.lo-t.s,-t.a),t.b-t.a-min);for(const t of g.tw){t.q.s=t.s+v;t.q.a=t.a+v}}
   else if(g.how==='right'){v=snap(g.e+d,me)-g.e;for(const t of g.tw)v=clamp(v,min-(t.b-t.a),Math.min(t.hi-t.s-(t.b-t.a),D()-t.b));for(const t of g.tw)t.q.b=t.b+v}
   else{const p=snap(g.s+d,me),q=snap(g.e+d,me);v=Math.abs(p-g.s-d)&&Math.abs(p-g.s-d)<9*spp?p-g.s:q-g.e;for(const t of g.tw)v=clamp(v,t.lo-t.s,t.hi-t.s-(t.b-t.a));for(const t of g.tw)t.q.s=t.s+v}paint()};
  c.onpointerdown=e=>{c.setPointerCapture(e.pointerId);f.set(e.pointerId,at(e));if(f.size===2){clearTimeout(hold.t);if(g&&g.tw){undoDrag()}const[a,b]=[...f.values()];g={how:'pinch',d:Math.max(20,Math.abs(a[0]-b[0])),p:P((a[0]+b[0])/2),spp,y:(a[1]+b[1])/2,y0,m:true};return}if(f.size>2)return;
   const[x,y]=at(e);g={how:y<RUL?'ruler':'tap',x,y,x0,y0,i:row(y)};if(g.how==='ruler'){tab='ruler';g.a=snap(P(x),()=>false);return}const c1=cur();if(c1&&g.i===T.pick.i){const l=X(c1.s),r=X(end(c1)),near=Math.min(GRAB,(r-l)/3);if(x>l-14&&x<l+near)g.edge='left';else if(x<r+14&&x>r-near)g.edge='right'}hold.t=setTimeout(hold,420)};
  const undoDrag=()=>{for(const t of g.tw){t.q.s=t.s;t.q.a=t.a;t.q.b=t.b}g.tw=null;tab=null;drop()};
  c.onpointermove=e=>{if(!f.has(e.pointerId)||!g)return;f.set(e.pointerId,at(e));if(g.how==='pinch'){if(f.size<2)return;const[a,b]=[...f.values()];spp=g.spp*g.d/Math.max(20,Math.abs(a[0]-b[0]));bound();x0=g.p-(a[0]+b[0])/2*spp;y0=g.y0+g.y-(a[1]+b[1])/2;view_();return}
   const[x,y]=at(e);if(g.how==='ruler'){if(!g.m&&Math.abs(x-g.x)<8)return;g.m=true;const q=clamp(snap(P(x),()=>false),0,D()),p=clamp(g.a,0,D());T.range=[Math.min(p,q),Math.max(p,q)];paint();return}if(g.tw)return move(x);if(!g.m){if(Math.hypot(x-g.x,y-g.y)<8)return;clearTimeout(hold.t);if(g.edge){start(g.edge);return move(x)}g.m=true;g.how='scroll'}if(g.how==='scroll'){x0=g.x0-(x-g.x)*spp;y0=g.y0-(y-g.y);view_()}};
  c.onpointerup=c.onpointercancel=e=>{if(!f.has(e.pointerId))return;f.delete(e.pointerId);clearTimeout(hold.t);if(!g)return;if(g.how==='pinch'){if(!f.size)g=null;return}
   if(g.tw){const s=g.tw[0]&&cur();g.tw=null;tab=null;drop();push();draw()}else if(g.how==='ruler'){tab=null;if(g.m){if(T.range&&T.range[1]-T.range[0]<R()*.05)T.range=null;T.build()}else if(e.type==='pointerup'){const k=g.y<18&&S.mk.map(m=>[m,g.x-X(m.s*R())]).filter(q=>q[1]>-14&&q[1]<90).sort((a,b)=>a[1]-b[1]).pop();if(k)markerMenu(k[0]);else{T.range=null;goTo(clamp((grid?gridAt(P(g.x)):P(g.x))/R(),0,dur()));T.build()}}}else if(g.how==='tap'&&!g.m&&e.type==='pointerup'){pos=clamp((grid?gridAt(P(g.x)):P(g.x))/R(),0,dur());A.seek(pos);clock();T.pick=g.i>=0?find(g.i,Math.round(P(g.x))):null;drawWave();T.build()}if(!f.size)g=null}}
 return T})();
