'use strict';
// Preset di partenza. Le soglie sono relative al livello suonato (lo trova "Adatta al segnale")
const G=(range,rel,hold)=>({gate:1,grange:range,grel:rel,ghold:hold});
const DYN={
 'Voce':{...G(-12,250,180),lev:1,ldown:5,lup:0,comp:1,thr:2,ratio:3,atk:8,rel:120,lim:1,ceil:-1},
 'Voce in sala piccola':{...G(-12,300,200),lev:1,ldown:8,lup:0,comp:1,thr:4,ratio:2,atk:10,rel:140,lim:1,ceil:-2},
 'Voce che urla':{...G(-12,250,180),lev:1,ldown:12,lup:0,comp:1,thr:2,ratio:3.5,atk:5,rel:110,lim:1,ceil:-3},
 'Acustico':{...G(-6,500,250),lev:0,ldown:4,lup:0,comp:1,thr:3,ratio:2,atk:20,rel:180,lim:1,ceil:-1},
 'Chitarra':{...G(-10,500,250),lev:0,ldown:4,lup:0,comp:1,thr:4,ratio:2,atk:20,rel:160,lim:1,ceil:-1},
 'Basso':{...G(-10,500,250),lev:0,ldown:4,lup:0,comp:1,thr:0,ratio:4,atk:18,rel:140,lim:1,ceil:-2},
 'Panoramico batteria':{...G(-4,700,300),lev:0,ldown:4,lup:0,comp:1,thr:6,ratio:2,atk:30,rel:220,lim:1,ceil:-1},
 'Cassa':{...G(-20,90,50),lev:0,ldown:4,lup:0,comp:1,thr:4,ratio:4,atk:25,rel:90,lim:1,ceil:-1},
 'Rullante':{...G(-20,110,60),lev:0,ldown:4,lup:0,comp:1,thr:4,ratio:3.5,atk:15,rel:100,lim:1,ceil:-1},
 'Tom':{...G(-20,250,120),lev:0,ldown:4,lup:0,comp:1,thr:4,ratio:3,atk:20,rel:130,lim:1,ceil:-1},
 'Timpano':{...G(-15,400,180),lev:0,ldown:4,lup:0,comp:1,thr:4,ratio:3,atk:20,rel:150,lim:1,ceil:-1},
 'Piatti':{...G(-4,900,300),lev:0,ldown:4,lup:0,comp:0,thr:8,ratio:1.5,atk:30,rel:250,lim:1,ceil:-1}};
const P=(thr,ratio,atk,rel,q)=>({gate:0,grange:-12,grel:250,ghold:180,lev:0,ldown:5,lup:0,comp:1,thr,ratio,atk,rel,lim:1,ceil:-3,q});
Object.assign(DYN,{'Mandata: Batteria piena':P(-8,6,25,120,60),'Mandata: Batteria esplosiva':P(-12,10,2,80,70),'Mandata: Voce davanti':P(-10,5,5,150,55),'Mandata: Basso solido':P(-8,6,15,200,55),'Mandata: Colla':P(-2,2,30,200,50)});
const WIDE={'Com\'è':{width:100,mono:0,bass:0,freq:120},'Bassi al centro':{width:100,mono:0,bass:1,freq:120},'Chitarra larga':{width:145,mono:0,bass:0,freq:120}};
const REV={
 'Voce':{time:1.6,size:.55,pre:25,low:220,high:8000,damp:.4},'Stanza piccola':{time:.6,size:.2,pre:5,low:150,high:8500,damp:.5},'Sala':{time:2.2,size:.8,pre:20,low:160,high:7500,damp:.5},
 'Piastra':{time:1.4,size:.35,pre:0,low:250,high:12000,damp:.15},'Molla':{time:1.8,size:.15,pre:0,low:300,high:4500,damp:.6},'Batteria':{time:.8,size:.3,pre:8,low:300,high:9000,damp:.4},'Rullante':{time:1.2,size:.35,pre:12,low:350,high:10000,damp:.3},'Grande e lungo':{time:4.5,size:1,pre:40,low:200,high:6500,damp:.45}};
const ECHO={
 'Slapback':{sync:0,ms:110,fb:.05,ping:0,low:150,high:5000,duck:0},'Voce':{sync:.5,ms:375,fb:.3,ping:0,low:250,high:4500,duck:.6},'Assolo chitarra':{sync:.75,ms:420,fb:.38,ping:0,low:200,high:4800,duck:.3},
 'Ping-pong':{sync:.5,ms:375,fb:.45,ping:1,low:200,high:6000,duck:0},'Nastro':{sync:0,ms:330,fb:.5,ping:0,low:180,high:2800,duck:0}};
const SYNC=[[0,'Millisecondi'],[1,'1/4'],[.75,'1/8 puntato'],[.5,'1/8'],[2/3,'1/4 terzina'],[1/3,'1/8 terzina'],[.25,'1/16'],[2,'1/2']];
const dynFor=n=>{n=n.toLowerCase();for(const[k,p]of[['pano','Panoramico batteria'],['overhead','Panoramico batteria'],['cassa','Cassa'],['kick','Cassa'],['rull','Rullante'],['snare','Rullante'],['timpano','Timpano'],['tom','Tom'],['piatt','Piatti'],['batt','Panoramico batteria'],['drum','Panoramico batteria'],['acust','Acustico'],['bass','Basso'],['chit','Chitarra'],['guit','Chitarra'],['voc','Voce in sala piccola']])if(n.includes(k))return p;return'Acustico'};
// effetti della catena: gli stessi di PalcoDaw
const AMP={'Neutro':{gain:5,bass:5,middle:5,treble:5,volume:5}};
const FXN={amp:'Ampli NAM',eq:'EQ',dyn:'Dinamica',hum:'Togli ronzio',wide:'Stereo/Mono',rev:'Riverbero',echo:'Echo / Delay'},FXK={eq:1,dyn:2,hum:3,wide:4,rev:5,echo:6,amp:7},MAXFX=8;
const newFx=(k,name)=>({k,on:1,...(k==='eq'?{lo:0,mi:0,hi:0,mf:1000}:k==='dyn'?{q:50,mix:100,out:0,gofs:0,preset:dynFor(name),...DYN[dynFor(name)]}:k==='hum'?{q:100}:k==='amp'?{nam:'',ir:'',full:0,cab:1,preset:'Neutro',...AMP.Neutro}:k==='wide'?{preset:'Com\'è',...WIDE['Com\'è']}:k==='rev'?{mix:20,width:1,preset:'Voce',...REV.Voce}:{mix:25,throw:0,preset:'Voce',...ECHO.Voce})});
// dal computer: li le percentuali vanno da 0 a 100
function fromPc(o){const n={...o};if(n.k==='rev'){n.size/=100;n.damp/=100;n.width/=100}if(n.k==='echo'){n.fb/=100;n.duck/=100;n.sync=n.beats||0;delete n.beats}for(const k in n)if(typeof n[k]==='number')n[k]=+n[k].toFixed(4);return n}
