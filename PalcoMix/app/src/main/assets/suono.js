'use strict';
/* ---------- tracce suonate dal Lettore SF2: suono, trasponi e gate. Il motore rifa la traccia dalle note registrate ---------- */
const midiOf=m=>({sf2:m.sf2,banco:m.banco,suono:m.suono,volume:m.volume,attacco:m.attacco,rilascio:m.rilascio,trasponi:m.trasponi,soglia:m.soglia,doppi:m.doppi});
const MD=(()=>{let sent={},timer={},list={},q='',pick=null,say={},vel={},asked='';
 const key=i=>JSON.stringify(S.tr[i].midi),orig=i=>JSON.stringify(midiOf(song.tracce[i].midi)),M={};
 M.open=()=>{for(const k in timer)clearTimeout(timer[k]);sent={};timer={};say={};vel={};q='';pick=null};
 const start=i=>{timer[i]=0;const k=key(i);say[i]='Preparo il suono...';note(i);A.midi(i,k,k===orig(i))};
 // si rifa mezzo secondo dopo l'ultimo ritocco, cosi un cursore trascinato non fa partire cento calcoli
 M.send=()=>S.tr.forEach((t,i)=>{if(!t.midi)return;const k=key(i);if(sent[i]==null&&k===orig(i)){sent[i]=k;return}if(sent[i]===k)return;sent[i]=k;clearTimeout(timer[i]);timer[i]=setTimeout(()=>start(i),500)});
 M.flush=()=>{for(const i in timer)if(timer[i]){clearTimeout(timer[i]);start(+i)}};
 const note=i=>{const e=document.getElementById('midisay');if(e&&+e.dataset.i===i)e.textContent=say[i]||''};
 M.step=(i,f)=>{say[i]='Preparo il suono... '+Math.round(f*100)+'%';note(i)};
 M.ready=(i,e)=>{if(!song)return;const n=S.tr[i]?.midi?.sf2;say[i]=e?{manca:'Il file '+n+' non è sul dispositivo: caricalo con "Carica un file .sf2".',sf3:'Questo è un file SF3 (compresso): serve un .sf2.',rovinato:'Questo file SF2 non si apre.',spazio:'Lo spazio sul dispositivo è finito: libera un po\' di memoria.',memoria:'Questo SF2 è troppo grande per la memoria del dispositivo.'}[e]||'Il suono non si prepara: riprova.':'';note(i);if(e){if(sel!=='t'+i||tab!=='suono')toast(say[i],6000);return}TL.fresh();if(view==='time')TL.build();drawWave()};
 M.sounds=(n,l)=>{list[n]=l[0]==='!'?{err:l.slice(1)}:l.split('\n').filter(Boolean).map(x=>{const[b,p,...r]=x.split('\t');return{b:+b,p:+p,n:r.join(' ')}});if(sel&&tab==='suono')draw()};
 M.picked=n=>{const i=pick;pick=null;if(!n||i==null||!S?.tr[i]?.midi)return;delete list[n];edit(()=>S.tr[i].midi.sf2=n)};
 M.show=i=>{TL.shut();tab='suono';sel=null;choose('t'+i)};
 M.ui=(b,i)=>{const m=S.tr[i].midi,fonts=JSON.parse(A.fonts()),short=f=>f.replace(/\.sf2$/i,''),s=$('select',{onchange:()=>{if(s.value==='+'){s.value=m.sf2;pick=i;A.pickFont()}else edit(()=>m.sf2=s.value)}},fonts.includes(m.sf2)?null:$('option',{value:m.sf2},'Manca: '+short(m.sf2)),fonts.map(f=>$('option',{value:f},short(f))),$('option',{value:'+'},'Carica un file .sf2...'));for(const x of[...s.childNodes])if(x.nodeType===3)x.remove();s.value=m.sf2;
  const l=list[m.sf2];if(!l&&fonts.includes(m.sf2)&&asked!==m.sf2){asked=m.sf2;A.fontSounds(m.sf2)}if(l)asked='';
  const box=$('div',{class:'suoni'}),fill=()=>{box.innerHTML='';const w=q.toLowerCase();for(const x of l)if(!w||x.n.toLowerCase().includes(w)||(x.b===128&&'batteria'.includes(w)))box.append($('button',{class:x.b===m.banco&&x.p===m.suono?'on':'',onclick:()=>{M.y=box.scrollTop;edit(()=>{m.banco=x.b;m.suono=x.p})}},$('span',{class:'cut'},x.n||'Senza nome'),$('i',{},x.b===128?'Batteria '+x.p:x.b?(x.p+1)+'  banco '+x.b:''+(x.p+1))))};
  const find=$('input',{type:'text',value:q,placeholder:'Cerca un suono...',style:'margin-top:12px',oninput:()=>{q=find.value;fill()}}),semi=v=>{v=Math.round(v);return v?(v>0?'+':'')+v+(Math.abs(v)===1?' semitono':' semitoni'):'com\'è'};
  vel[i]=vel[i]??A.velocities(i).split(',').filter(Boolean).map(Number);const cut=$('p',{class:'dim small',style:'margin-top:6px'}),count=()=>{const v=vel[i],n=v.filter(x=>x<m.soglia).length;cut.textContent=!v.length?'':n?'Restano fuori '+n+' note su '+v.length+'.':'Passano tutte le '+v.length+' note.'};
  b.append($('div',{class:'ctl'},$('div',{class:'row',style:'margin-bottom:8px'},$('span',{class:'grow'},'Strumento SF2'),fonts.includes(m.sf2)?$('button',{class:'sw',onclick:()=>dialog('Elimino '+short(m.sf2)+' dall\'app?',$('p',{},'Il file originale non si tocca. I brani che lo usano restano col suono che hanno adesso.'),buttons(['No'],['Elimina',()=>{A.deleteFont(m.sf2);draw()}]))},'Elimina'):null),s),
   $('p',{class:'small',id:'midisay','data-i':i,style:'margin-top:8px;color:var(--accent);min-height:18px'},say[i]||''));
  if(Array.isArray(l)){b.append(find,box);fill()}else b.append($('p',{class:'dim',style:'margin-top:10px'},l?.err?'Questo file non si apre.':fonts.includes(m.sf2)?'Leggo i suoni...':'Carica il file per cambiare suono. Quello che senti adesso resta.'));
  b.append(kn('Volume dello strumento',m,'volume',-40,12,0,dB,{centre:0,snap:0}),kn('Attacco',m,'attacco',0,2000,0,Ms,{pos:v=>Math.sqrt(v/2000),from:p=>p*p*2000}),kn('Rilascio',m,'rilascio',10,500,100,v=>Math.round(v)+'%',{log:1,snap:100}),
   $('div',{class:'sec row'},$('span',{class:'grow'},'Trasponi'),$('span',{class:'val'},semi(m.trasponi))),$('div',{class:'five'},[['−12',-12],['−1',-1],['0',0],['+1',1],['+12',12]].map(([n,d])=>$('button',{onclick:()=>edit(()=>m.trasponi=d?clamp(m.trasponi+d,-36,36):0)},n))),
   $('div',{class:'sec row'},$('span',{class:'grow'},'Gate MIDI')),kn('Non suonare le note più deboli di',m,'soglia',1,127,1,v=>v<1.5?'spento':Math.round(v)+'',{step:1,set:v=>{m.soglia=Math.round(v);count()}}),cut,kn('Doppi colpi: ignora entro',m,'doppi',0,150,0,v=>v<.5?'spento':Ms(v),{step:1}),
   $('p',{class:'dim small',style:'margin-top:14px'},'Le note registrate non cambiano: puoi tornare indietro quando vuoi.'+(song.tracce[i].mandate.some(x=>x.file)?' Il riverbero e l\'eco già fatti dal computer restano quelli del suono di partenza.':'')));count();if(M.y)setTimeout(()=>box.scrollTop=M.y)};
 return M})();
