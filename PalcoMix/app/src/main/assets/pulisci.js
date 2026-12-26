'use strict';
/* ---------- Pulisci: la stessa finestra di PalcoDaw. Il conto lo fa il motore (clean.h), la registrazione originale non si tocca ---------- */
function makePulisci(T,h){                                      // h: quello che serve della timeline
 let p=null;const others=i=>S.tr.map((t,k)=>k).filter(k=>k!==i),has=new Set(),R=()=>song.frequenza;let version=0;
 const read=()=>{has.clear();for(const x of A.cleaned().split(','))if(x!=='')has.add(+x);version++};
 const cfg=i=>S.tr[i].pul;
 const P={has:i=>has.has(i),read,get version(){return version},get open(){return !!p}};
 P.button=i=>{const t=S.tr[i],on=has.has(i)&&t.clean;return $('div',{class:'split'},ico('vac',{class:on?'on':'','aria-label':on?'Pulita: torna all\'originale':has.has(i)?'Originale: passa alla pulita':'Pulisci',onclick:()=>{if(!has.has(i))return P.show(i);edit(()=>t.clean=t.clean?0:1);toast(song.tracce[i].nome+(t.clean?': senti la traccia pulita':': senti l\'originale'),1800)}}),ico('more',{'aria-label':'Opzioni di Pulisci',onclick:()=>P.show(i)}))};
 P.show=i=>{if(p&&p.i===i)return;P.close();T.shut();if(sel)choose(sel);const span=h.chosen(i);p={i,span,only:!!span,after:true,busy:'',step:0,heard:null,play:false};if(!others(i).length)p.none=true;else if(!cfg(i)||cfg(i).r.length!==others(i).length)scan();else p.say='Come l\'avevi lasciato. Cambia quello che vuoi, o rifai l\'ascolto.';draw()};
 P.close=()=>{if(!p)return false;halt();A.cancel();p=null;return true};
 function scan(){halt();p.heard=null;p.busy='Ascolto le tracce per capire chi contiene cosa...';p.step=0;A.cleanGuess(p.i)}
 T.pulStep=f=>{if(!p)return;p.step=f;const b=document.getElementById('pulbar');if(b)b.style.width=f*100+'%'};
 T.pulKnown=(i,r)=>{if(!p||p.i!==i)return;const v=r.split(',').map(Number);p.busy='';if(!r||v.length<2*others(i).length){p.say='Ascolto non riuscito: riprova.';return draw()}
  const old=cfg(i);S.tr[i].pul={q:old?.q??50,r:others(i).map((k,n)=>[1,v[2*n],v[2*n+1]])};p.say='Pronto. Se una spunta non ti torna, cambiala.';push();draw()};
 const text=()=>cfg(p.i).r.flat().join(',');
 // prova: solo questa traccia, 15 secondi dal cursore, a ripetizione
 function listen(){if(p.busy)return;const i=p.i,at=h.source(i,pos*R());if(!at){p.say='Metti il cursore dove questa traccia suona.';return draw()}A.stop();let[s,src,end]=at;const n=Math.round(15*R());if(end-s<3*R()){const d=Math.min(s-at[3],3*R());s-=d;src-=d}
  p.a=s/R();p.b=Math.min(end,s+n)/R();const key=src+'|'+text();if(p.heard===key){p.src=src;return start()}p.src=src;p.want=key;p.busy='Preparo i 15 secondi...';p.step=0;draw();A.cleanTry(i,text(),src,n,cfg(i).q/100)}
 T.pulTried=(i,ok)=>{if(!p||p.i!==i)return;p.busy='';if(!ok){p.say='Non sono riuscito a preparare la prova: riprova.';return draw()}p.heard=p.want;start()};
 function start(){p.play=true;preview=p.i;push();A.cleanOn(p.i,p.after);A.loop(p.a,p.b);pos=p.a;A.seek(pos);A.play();p.say='Gira a ripetizione: passa da Prima a Dopo e muovi il cursore.';T.centre();draw()}
 function halt(){if(!p||!p.play)return;p.play=false;preview=null;A.stop();A.cleanOn(p.i,false);push();applyLoop()}
 let wait=0;const turn=()=>{clearTimeout(wait);wait=setTimeout(()=>{if(p&&p.play)A.cleanHear(p.i,cfg(p.i).q/100,p.src,p.after)},140)};
 function go(){const i=p.i,s=p.only&&p.span?p.span:[0,song.durata];halt();push();keep();UI.progress('Pulisco la traccia...',0);A.cleanAll(i,text(),s[0],s[1],cfg(i).q/100)}
 T.pulDone=(i,e)=>{closeDialog();if(e){if(e!=='annullato')dialog('Traccia non pulita',$('p',{},e==='spazio'?'Non c\'è abbastanza spazio sul dispositivo: libera un po\' di memoria e riprova.':e==='memoria'?'Il dispositivo non ha abbastanza memoria libera: chiudi le altre app e riprova, oppure pulisci solo una parte.':'Qualcosa non ha funzionato: riprova.'),buttons(['OK']));return}
  read();T.fresh();p=null;edit(()=>S.tr[i].clean=1);toast('Fatto. L\'aspirapolvere passa dalla traccia pulita all\'originale.',5000)};
 P.side=()=>{if(!p)return false;const i=p.i,c=cfg(i),b=$('div',{id:'body'}),add=(...k)=>b.append(...k.flat(9).filter(Boolean)),hd=$('div',{class:'row',style:'padding:10px 8px 8px 16px'},$('h2',{class:'grow cut'},'Pulisci: '+song.tracce[i].nome),ico('x',{class:'plain','aria-label':'Chiudi',onclick:()=>{P.close();draw()}}));
  add($('p',{class:'dim small'},'Toglie da questa traccia quello che è rientrato dalle altre. La registrazione originale non si tocca: torni indietro quando vuoi con l\'aspirapolvere.'));
  if(p.none)add($('p',{style:'margin-top:14px'},'Non ci sono altre tracce: non c\'è niente da togliere.'));
  else{if(c){add($('h2',{style:'margin-top:16px;font-size:15px'},'Tracce da togliere'));others(i).forEach((k,n)=>{if(!c.r[n])return;const r=c.r[n],ch=(x)=>()=>{if(p.busy)return;r[x]=r[x]?0:1;const w=p.play;halt();push();draw();if(w)listen()};add($('div',{class:'ref2'},$('button',{class:'tick'+(r[0]?' yes':''),onclick:ch(0)},song.tracce[k].nome),r[0]?$('button',{class:'tick sub'+(r[1]?' yes':''),onclick:ch(1)},'Ci si sente anche "'+song.tracce[i].nome+'": la pulisco prima'):null))});
    add(ctl('Quanto pulire',{get:()=>c.q,set:v=>{c.q=v;turn()},min:0,max:100,def:50,step:1,fmt:v=>Math.round(v)+''}),$('div',{class:'row small dim'},$('span',{class:'grow'},'poco'),'tanto'))}
   if(p.busy)add($('p',{style:'margin-top:14px'},p.busy),$('div',{class:'bar'},$('div',{id:'pulbar',style:'width:'+p.step*100+'%'})));else if(p.say)add($('p',{class:'small',style:'margin-top:14px;color:var(--accent)'},p.say));
   if(c){const off=p.busy?'':false;add($('div',{class:'row',style:'margin-top:14px'},$('button',{class:'grow',disabled:off,onclick:()=>{if(p.play){halt();p.say='';draw()}else listen()}},p.play?'Ferma':'Ascolta 15 secondi'),$('div',{class:'split'},[['Prima',false],['Dopo',true]].map(([n,v])=>$('button',{style:'width:74px',class:p.after===v?'on':'',onclick:()=>{p.after=v;if(p.play)A.cleanOn(i,v);draw()}},n)))),
     $('button',{class:'tick'+(p.only&&p.span?' yes':''),style:'margin-top:12px',disabled:p.span?false:'',onclick:()=>{p.only=!p.only;draw()}},'Solo la parte selezionata'+(p.span?' ('+mmss((p.span[1]-p.span[0])/R())+')':'')),p.span?null:$('p',{class:'dim small'},'Per pulirne solo un pezzo: chiudi, trascina il dito sul righello per sceglierlo, poi torna qui. È molto più veloce.'),
     $('button',{class:'big',style:'width:100%;margin-top:14px',disabled:off,onclick:go},has.has(i)?'Aggiorna':'Pulisci la traccia'),$('button',{style:'width:100%;margin-top:8px',disabled:off,onclick:()=>{scan();draw()}},'Rifai l\'ascolto'));
    if(song.tracce[i].mandate.some(m=>m.file))add($('p',{class:'dim small',style:'margin-top:14px'},'Il riverbero e l\'eco già fatti dal computer restano quelli della registrazione originale.'))}
   else if(!p.busy)add($('button',{style:'width:100%;margin-top:14px',onclick:()=>{scan();draw()}},'Rifai l\'ascolto'))}
  document.getElementById('tl').parentNode.append($('div',{id:'panel'},hd,b));b.scrollTop=P.y||0;b.onscroll=()=>P.y=b.scrollTop;return true};
 return P}
