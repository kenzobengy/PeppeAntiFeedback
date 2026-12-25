'use strict';
/* ---------- timeline: le tracce una sotto l'altra. I tagli sono solo dati (dove inizia, da dove a dove legge, volume): i file non si toccano ---------- */
const TL=(()=>{
 let sent={},all=false,x0=0,spp=0,y0=0,clip=null,tiles=new Map(),raw=[],busy=false,want=0,tab=null,liv=null,sat=[],lv=[];const RUL=30,GRAB=30;
 const T={pick:null};
 const D=()=>song.durata,R=()=>song.frequenza,el=id=>document.getElementById(id),len=c=>c.b-c.a,end=c=>c.s+c.b-c.a;
 // proprietari dei tagli: tracce, e il suono in comune degli effetti (segue solo quando si lavora su tutte)
 const own=i=>S.tr[i],list=o=>o.cl||[{s:0,a:0,b:D(),g:0}],own_=o=>o.cl||(o.cl=list(o)),com=()=>S.fx.filter((f,i)=>song.effetti[i].comune);
 const name=i=>song.tracce[i].nome;
 T.open=()=>{sent={};T.pick=null;clip=null;tiles.clear();raw=[];liv=null;sat=[];lv=[];spp=0;x0=y0=0;tab=null};
 T.send=()=>{const go=(w,o)=>{const t=o.cl?o.cl.map(c=>[c.s,c.a,c.b,Math.pow(10,c.g/20).toFixed(5)].join()).join(';'):'*';if((sent[w]??'*')!==t){sent[w]=t;A.cuts(w,t);peaks=null}};S.tr.forEach((t,i)=>go('t'+i,t));S.fx.forEach((f,i)=>go('f'+i,f))};
 T.end=()=>{if(!S.tr.some(t=>t.cl))return dur();let e=0;for(const t of S.tr)for(const c of list(t))e=Math.max(e,end(c));return e?e/R():dur()};
 T.overview=n=>{const o=new Uint8Array(n),d=D();if(raw.n!==n){raw=S.tr.map((t,i)=>bytes(A.wave(i,0,d,n)));raw.n=n}S.tr.forEach((t,i)=>{const r=raw[i];if(!r.length)return;for(const c of list(t)){const g=Math.sqrt(Math.pow(10,c.g/20)),p=Math.floor(c.s/d*n),q=Math.min(n,Math.ceil(end(c)/d*n));for(let x=p;x<q;x++){const v=Math.min(255,g*r[clamp(Math.floor((x/n*d-c.s+c.a)/d*n),0,n-1)]);if(v>o[x])o[x]=v}}});return o};
 const bytes=t=>Uint8Array.from(atob(t),x=>x.charCodeAt(0));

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
 T.cut=()=>{const p=Math.round(pos*R());if(!all&&!T.pick)return toast('Prima tocca la traccia da tagliare');let ok=false;edit(()=>{for(const o of group())if(splitAt(o,p))ok=true;const i=T.pick?.i??0;T.pick=find(i,p)},false);if(!ok)toast('Metti il cursore dentro un pezzo, poi Taglia');draw()};
 T.del=shut=>{if(!need())return;const c=cur(),p=c.s,q=end(c),i=T.pick.i;edit(()=>{for(const o of group())(shut?close_:wipe)(o,p,q);T.pick=null;
   if(shut&&all){const d=(q-p)/R(),a=p/R(),b=q/R();S.mk=S.mk.filter(m=>m.s<=a||m.s>=b).map(m=>m.s>=b?{...m,s:m.s-d}:m);if(S.loop&&S.loop[1]>a)S.loop=null}});applyLoop();
  if(!all){if(shut)toast('Dopo questo punto '+name(i)+' è spostata e non è più a tempo con le altre. Se non lo volevi, premi Annulla.',7000);else if(song.effetti.some(f=>f.comune))toast('Il riverbero di questo pezzo può restare: è in comune con le altre tracce.',6000)}};
 T.copy=()=>{if(!need())return;const c=cur(),p=c.s,q=end(c),part=o=>{const t={cl:list(o).map(x=>({...x}))};splitAt(t,p);splitAt(t,q);return t.cl.filter(x=>x.s>=p-48&&end(x)<=q+48).map(x=>({...x,s:Math.max(0,x.s-p)}))};
  clip={len:q-p,all,i:T.pick.i,tr:all?S.tr.map(part):[part(own(T.pick.i))],fx:all?S.fx.map(part):null};toast(all?'Copiato da tutte le tracce':'Copiato da '+name(T.pick.i));T.build()};
 T.paste=()=>{if(!clip)return;const p=Math.round(pos*R()),q=p+clip.len;if(q>D()+R()*.02)return toast('Qui non ci sta: supera la fine del brano');
  edit(()=>{const put=(o,l)=>{wipe(o,p,q);o.cl.push(...l.map(x=>({...x,s:x.s+p})));o.cl.sort((a,b)=>a.s-b.s)};if(clip.all){S.tr.forEach((t,i)=>put(t,clip.tr[i]));S.fx.forEach((f,i)=>{if(song.effetti[i].comune)put(f,clip.fx[i])})}else put(own(clip.i),clip.tr[0]);T.pick=find(clip.i,p+10)});toast(clip.all?'Incollato su tutte le tracce':'Incollato su '+name(clip.i))};
 T.vol=()=>{if(!need())return;const c=cur(),i=T.pick.i;const s=ctl('Gain di questo pezzo',{get:()=>c0().g,set:v=>c0().g=v,min:-24,max:18,def:0,centre:0,snap:0,fmt:v=>db(v)+' dB',end:()=>paint()});function c0(){return own_(own(i))[list(own(i)).findIndex(x=>x.s===c.s)]}
  dialog(name(i),s,$('p',{class:'dim small'},'Cambia solo questo pezzo. Puoi ascoltare mentre lo regoli.'),$('div',{class:'row'},$('button',{onclick:()=>{A.seek(pos=c.s/R());A.play()}},'Ascolta da qui'),$('button',{class:'big',onclick:()=>{closeDialog();draw()}},'Va bene')))};
 T.drop=()=>{T.pick=null;T.build()};

 /* ----- Livella i cambi di gain ----- */
 const FR=()=>Math.round(R()/10);
 T.shut=()=>{if(!liv)return false;stopTry();liv=null;draw();return true};
 T.levels=()=>{lv=[];sat=[];S.tr.forEach((t,i)=>{const b=bytes(A.levels(i)),l=new Float32Array(b.length>>1),q=[];for(let k=0;k<l.length;k++){l[k]=b[2*k]/2-120;if(b[2*k+1])q.push(k)}lv.push(l);sat.push(q)});if(lv.some(l=>!l.length))return toast('Non riesco a leggere le tracce.');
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
 T.side=()=>{if(!liv)return;const b=$('div',{id:'body'}),hd=$('div',{class:'row',style:'padding:10px 8px 8px 16px'},$('h2',{class:'grow cut'},'Livella i cambi di gain'),ico('x',{class:'plain','aria-label':'Chiudi',onclick:T.shut})),y=T.side.y||0;const add=(...k)=>b.append(...k.flat(9).filter(Boolean));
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
 const cv=()=>document.querySelector('#tl .cv'),W=()=>cv().clientWidth,H=()=>cv().clientHeight,rowH=()=>Math.max(phone?66:72,Math.min(150,(H()-RUL)/S.tr.length)),X=s=>(s-x0)/spp,P=x=>x0+x*spp;
 const bound=()=>{const w=W();spp=clamp(spp,R()/400,D()/(w*.96));x0=clamp(x0,-20*spp,Math.max(-20*spp,D()+40*spp-w*spp));y0=clamp(y0,0,Math.max(0,RUL+rowH()*S.tr.length-H()))};
 T.seen=()=>cv()&&spp?[Math.max(0,x0/R()),Math.min(dur(),P(W())/R())]:[0,dur()];
 T.build=()=>{const t=el('tl');if(!t||view!=='time')return;if(!t.firstChild)make(t);if(!W())return;if(!spp){spp=D()/(W()*.96);x0=-20*spp}bound();
  const h=t.querySelector('.heads');h.innerHTML='';S.tr.forEach((o,i)=>{const small=rowH()<78;h.append($('div',{class:'h'+(sel==='t'+i||T.pick?.i===i?' sel':''),style:'--c:'+(song.tracce[i].colore||'var(--accent)')+';top:'+(RUL+i*rowH()-y0)+'px;height:'+rowH()+'px'},$('button',{class:'nm cut',onclick:()=>choose('t'+i)},name(i)),
   $('div',{class:'ms'},$('button',{class:'m'+(o.mute?' on':''),onclick:()=>edit(()=>{o.mute=o.mute?0:1;if(o.mute)o.solo=0})},'M'),$('button',{class:'s'+(o.solo?' on':''),onclick:()=>edit(()=>{o.solo=o.solo?0:1;if(o.solo)o.mute=0})},'S'))))});
  h.append($('div',{class:'h',style:'top:0;height:'+RUL+'px;z-index:2;border-left:0'}));
  const b=t.querySelector('.tools'),sx=b.scrollLeft,c=cur(),off=x=>x?false:'';b.innerHTML='';b.append($('button',{class:all?'on':'',onclick:()=>{all=!all;T.build();toast(all?'Lavori su tutte le tracce insieme: restano a tempo':'Lavori solo sulla traccia che tocchi')}},all?'Tutte le tracce':'Una traccia'),
   $('button',{class:'big',style:'min-height:46px',onclick:T.cut},'Taglia'),$('button',{disabled:off(c),onclick:()=>T.del(false)},'Elimina'),$('button',{disabled:off(c),onclick:()=>T.del(true)},'Elimina e chiudi'),$('button',{disabled:off(c),onclick:T.vol},'Gain'+(c&&c.g?' '+db(c.g):'')),$('button',{disabled:off(c),onclick:T.copy},'Copia'),$('button',{disabled:off(clip),onclick:T.paste},'Incolla'),$('button',{class:liv?'on':'',onclick:()=>{if(liv){T.shut();return}if(sel)choose(sel);UI.progress('Ascolto le tracce...',0);A.measureLevels()}},'Livella'),
   $('button',{'aria-label':'Allontana',onclick:()=>zoom(2,W()/2)},'−'),$('button',{'aria-label':'Avvicina',onclick:()=>zoom(.5,W()/2)},'+'),$('button',{onclick:()=>{spp=D()/(W()*.96);x0=-20*spp;view_()}},'Vedi tutto'));b.scrollLeft=sx;paint()};
 function zoom(f,at){const p=pos*R(),inside=X(p)>0&&X(p)<W();if(inside&&at===W()/2)at=X(p);const s=P(at);spp*=f;bound();x0=s-at*spp;view_()}
 const view_=()=>{bound();const h=document.querySelectorAll('#tl .heads .h');S.tr.forEach((o,i)=>{if(h[i])h[i].style.top=RUL+i*rowH()-y0+'px'});paint();drawWave()};
 function ctx(c){const d=devicePixelRatio||1,w=W(),h=H();if(c.width!==Math.round(w*d)||c.height!==Math.round(h*d)){c.width=Math.round(w*d);c.height=Math.round(h*d)}const g=c.getContext('2d');g.setTransform(d,0,0,d,0,0);g.clearRect(0,0,w,h);return g}
 function tile(i,k,n){const key=i+':'+k+':'+n;let t=tiles.get(key);if(t)return t;if(want<=0){busy=true;return null}want--;const w=512*Math.pow(2,k);if(tiles.size>900)tiles.clear();t=bytes(A.wave(i,n*w,(n+1)*w,512));tiles.set(key,t);return t}
 function paint(){if(!cv()||!W()||!song)return;const g=ctx(cv().children[0]),cs=getComputedStyle(document.body),col=n=>cs.getPropertyValue(n).trim(),w=W(),h=H(),rh=rowH();want=14;busy=false;const k=Math.max(0,Math.floor(Math.log2(spp*2))),per=Math.pow(2,k);
  S.tr.forEach((o,i)=>{const y=RUL+i*rh-y0;if(y>h||y+rh<RUL)return;g.fillStyle=col('--groove');g.fillRect(0,y+1,w,rh-2);const quiet=o.mute||(S.tr.some(t=>t.solo)&&!o.solo),c0=song.tracce[i].colore||col('--accent');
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
  const st=[.1,.25,.5,1,2,5,10,15,30,60,120,300,600,1200].find(s=>s*R()/spp>=74)||3600;g.font='500 12px Inter';for(let s=Math.max(0,Math.ceil(x0/R()/st)*st);s*R()<Math.min(P(w),D());s+=st){const x=X(s*R());g.fillStyle=col('--line');g.fillRect(x,RUL,1,h);g.fillStyle=col('--dim');g.fillRect(x,RUL-7,1,7);g.fillText(st<1?mmss(s+1e-6)+','+String(Math.round(s%1*100)).padStart(2,'0'):mmss(s+1e-6),x+4,RUL-3)}
  g.font='600 12px Inter';let edge=-1;for(const m of S.mk.slice().sort((a,b)=>a.s-b.s)){const x=X(m.s*R());if(x<-200||x>w)continue;g.fillStyle=col('--orange');g.fillRect(x,0,1.5,h);if(x>edge){g.fillText(m.n,x+5,12);edge=x+10+g.measureText(m.n).width}}
  T.cursor();if(busy)requestAnimationFrame(()=>view==='time'&&paint())}
 T.paint=paint;
 T.cursor=()=>{if(!cv()||!W())return;const g=ctx(cv().children[1]),x=X(pos*R()),t=getComputedStyle(document.body).getPropertyValue('--text').trim();if(x<-8||x>W()+8)return;g.fillStyle=t;g.fillRect(x-1,0,2,H());g.beginPath();g.moveTo(x-9,0);g.lineTo(x+9,0);g.lineTo(x,13);g.fill()};
 T.follow=()=>{if(!cv()||!spp||tab)return;const x=X(pos*R());if(x>W()-30||x<0){x0=pos*R()-W()*.1*spp;view_()}};
 T.centre=()=>{if(!cv()||!spp)return;const x=X(pos*R());if(x<0||x>W()){x0=pos*R()-W()/2*spp;view_()}};

 /* ----- dita ----- */
 function make(t){const c=$('div',{class:'cv'},$('canvas'),$('canvas'));t.append($('div',{class:'mid'},$('div',{class:'heads'}),c),$('div',{class:'tools'}));const f=new Map();let g=null;
  const at=e=>{const r=c.getBoundingClientRect();return[e.clientX-r.left,e.clientY-r.top]},row=y=>{const i=Math.floor((y-RUL+y0)/rowH());return i>=0&&i<S.tr.length?i:-1};
  // si attacca a cursore, marker e bordi degli altri pezzi
  const snap=(p,skip)=>{const l=[0,D(),pos*R(),...S.mk.map(m=>m.s*R())];S.tr.forEach(o=>list(o).forEach(q=>{if(!skip(q))l.push(q.s,end(q))}));let b=p,d=9*spp;for(const v of l)if(Math.abs(v-p)<d){d=Math.abs(v-p);b=v}return Math.round(b)};
  function hold(){if(!g||g.m||g.how!=='tap')return;const c1=cur();if(!c1||g.i!==T.pick.i||P(g.x)<c1.s||P(g.x)>end(c1))return;start('move');navigator.vibrate&&navigator.vibrate(20);toast('Trascina per spostare il pezzo',1500)}
  function start(how){const c1=cur();grab();g.how=how;g.m=true;tab=how;g.tw=twins(c1).map(([o,k])=>{const l=own_(o),q=l[k];return{q,s:q.s,a:q.a,b:q.b,lo:k?end(l[k-1]):0,hi:k+1<l.length?l[k+1].s:D()}});g.s=c1.s;g.e=end(c1)}
  const move=x=>{const d=Math.round((x-g.x)*spp),me=q=>g.tw.some(t=>t.q===q),min=Math.round(R()*.05);let v;
   if(g.how==='left'){v=snap(g.s+d,me)-g.s;for(const t of g.tw)v=clamp(v,Math.max(t.lo-t.s,-t.a),t.b-t.a-min);for(const t of g.tw){t.q.s=t.s+v;t.q.a=t.a+v}}
   else if(g.how==='right'){v=snap(g.e+d,me)-g.e;for(const t of g.tw)v=clamp(v,min-(t.b-t.a),Math.min(t.hi-t.s-(t.b-t.a),D()-t.b));for(const t of g.tw)t.q.b=t.b+v}
   else{const p=snap(g.s+d,me),q=snap(g.e+d,me);v=Math.abs(p-g.s-d)&&Math.abs(p-g.s-d)<9*spp?p-g.s:q-g.e;for(const t of g.tw)v=clamp(v,t.lo-t.s,t.hi-t.s-(t.b-t.a));for(const t of g.tw)t.q.s=t.s+v}paint()};
  c.onpointerdown=e=>{c.setPointerCapture(e.pointerId);f.set(e.pointerId,at(e));if(f.size===2){clearTimeout(hold.t);if(g&&g.tw){undoDrag()}const[a,b]=[...f.values()];g={how:'pinch',d:Math.max(20,Math.abs(a[0]-b[0])),p:P((a[0]+b[0])/2),spp,y:(a[1]+b[1])/2,y0,m:true};return}if(f.size>2)return;
   const[x,y]=at(e);g={how:y<RUL?'ruler':'tap',x,y,x0,y0,i:row(y)};if(g.how==='ruler'){pos=clamp(P(x)/R(),0,dur());tab='ruler';clock();drawWave();return}const c1=cur();if(c1&&g.i===T.pick.i){const l=X(c1.s),r=X(end(c1)),near=Math.min(GRAB,(r-l)/3);if(x>l-14&&x<l+near)g.edge='left';else if(x<r+14&&x>r-near)g.edge='right'}hold.t=setTimeout(hold,420)};
  const undoDrag=()=>{for(const t of g.tw){t.q.s=t.s;t.q.a=t.a;t.q.b=t.b}g.tw=null;tab=null;drop()};
  c.onpointermove=e=>{if(!f.has(e.pointerId)||!g)return;f.set(e.pointerId,at(e));if(g.how==='pinch'){if(f.size<2)return;const[a,b]=[...f.values()];spp=g.spp*g.d/Math.max(20,Math.abs(a[0]-b[0]));bound();x0=g.p-(a[0]+b[0])/2*spp;y0=g.y0+g.y-(a[1]+b[1])/2;view_();return}
   const[x,y]=at(e);if(g.how==='ruler'){pos=clamp(P(x)/R(),0,dur());clock();drawWave();return}if(g.tw)return move(x);if(!g.m){if(Math.hypot(x-g.x,y-g.y)<8)return;clearTimeout(hold.t);if(g.edge){start(g.edge);return move(x)}g.m=true;g.how='scroll'}if(g.how==='scroll'){x0=g.x0-(x-g.x)*spp;y0=g.y0-(y-g.y);view_()}};
  c.onpointerup=c.onpointercancel=e=>{if(!f.has(e.pointerId))return;f.delete(e.pointerId);clearTimeout(hold.t);if(!g)return;if(g.how==='pinch'){if(!f.size)g=null;return}
   if(g.tw){const s=g.tw[0]&&cur();g.tw=null;tab=null;drop();push();draw()}else if(g.how==='ruler'){tab=null;A.seek(pos)}else if(g.how==='tap'&&!g.m&&e.type==='pointerup'){pos=clamp(P(g.x)/R(),0,dur());A.seek(pos);clock();T.pick=g.i>=0?find(g.i,Math.round(P(g.x))):null;drawWave();T.build()}if(!f.size)g=null}}
 return T})();
