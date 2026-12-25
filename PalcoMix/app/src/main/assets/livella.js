'use strict';
/* ---------- Livella i cambi di gain: cerca i punti in cui il livello di una traccia cambia e resta cambiato ----------
   lv[i] = livello in dB ogni decimo di secondo. Si misura solo dove il gruppo suona e dove suona anche la traccia. */
const LV=(()=>{
 const med=a=>{a=a.slice().sort((x,y)=>x-y);return a.length?a[a.length>>1]:null},pct=(a,q)=>{const b=Float32Array.from(a).sort();return b[Math.floor(q*(b.length-1))]};
 // decimi in cui il gruppo sta suonando davvero, non chiacchiere e accordature fra un brano e l'altro
 function band(lv){const n=Math.min(...lv.map(l=>l.length)),loud=lv.map(l=>pct(l,.95)),v=new Float32Array(n),o=new Uint8Array(n);
  for(let t=0;t<n;t++){const a=lv.map((l,i)=>l[t]-loud[i]).sort((x,y)=>y-x);v[t]=a[Math.min(a.length-1,a.length>2?1:0)]}
  const W=40;for(let t=0;t<n;t+=5){let k=0,m=0;for(let q=Math.max(0,t-W);q<Math.min(n,t+W);q+=2){m++;if(v[q]>-15)k++}const y=k>.6*m?1:0;for(let q=t;q<Math.min(n,t+5);q++)o[q]=y}
  // sotto il minuto non e un brano: sono prove di suono fra uno e l'altro
  const run=[];for(let t=0,p=0;t<=n;t++)if(t===n||(t&&o[t]!==o[t-1])){if(o[p])run.push([p,t]);p=t}const r=[];for(const x of run){const z=r[r.length-1];if(z&&x[0]-z[1]<100)z[1]=x[1];else r.push(x.slice())}
  const big=r.filter(x=>x[1]-x[0]>=600);if(big.length){const k=new Uint8Array(n);for(const[a,b]of big)for(let t=a;t<b;t++)k[t]=o[t];return k}return o}
 // tratti a livello costante: [{a,b (decimi), lev}]
 function find(l,on,min=3){const n=on.length,B=50,loud=pct(l.filter((_,t)=>on[t]),.9)||pct(l,.95),bl=[],DEEP=14,near=[];
  // il livello forte li intorno: quello che sta molto sotto e il rientro degli altri strumenti, non la traccia
  for(let b=0;b*B<n;b++){const f=[];for(let t=Math.max(0,b*B-450);t<Math.min(n,b*B+500);t+=3)if(on[t])f.push(l[t]);near.push(f.length>20?pct(f,.9):-200)}
  for(let b=0;b*B<n;b++){const f=[];for(let t=b*B;t<Math.min(n,b*B+B);t++)if(on[t]&&l[t]>loud-20&&l[t]>near[b]-DEEP)f.push(l[t]);if(f.length>=15)bl.push({t:b*B,v:med(f)})}
  if(bl.length<8)return[];
  // mediana mobile: una frase forte o piano non conta
  const s=bl.map((x,i)=>med(bl.slice(Math.max(0,i-1),i+2).map(y=>y.v))),N=s.length,S1=[0],S2=[0];s.forEach((x,i)=>{S1.push(S1[i]+x);S2.push(S2[i]+x*x)});
  const cost=(i,j)=>{const m=j-i,q=S1[j]-S1[i];return S2[j]-S2[i]-q*q/m};
  const dif=[];for(let i=1;i<N;i++)dif.push(Math.abs(s[i]-s[i-1]));const noise=Math.max(1,med(dif)*1.05),pen=Math.max(28,14*noise*noise*Math.log(N)/2),M=5,F=[0],K=[0];
  for(let j=1;j<=N;j++){F[j]=Infinity;for(let i=0;i<=j-M;i++){if(F[i]===Infinity)continue;const c=F[i]+cost(i,j)+pen;if(c<F[j]){F[j]=c;K[j]=i}}}
  if(F[N]===Infinity)return[];let g=[];for(let j=N;j>0;j=K[j])g.unshift([K[j],j]);let r=g.map(([i,j])=>({i,j,lev:med(bl.slice(i,j).map(x=>x.v))}));
  const join=k=>{const a=r[k],b=r[k+1];r.splice(k,2,{i:a.i,j:b.j,lev:med(bl.slice(a.i,b.j).map(x=>x.v))})};
  for(let go=true;go;){go=false;
   // un tratto breve che poi torna com'era e un assolo o una strofa piano: non e la manopola
   for(let k=1;k<r.length-1&&!go;k++){const d=r[k].lev-r[k-1].lev,e=r[k+1].lev-r[k-1].lev,sec=(bl[r[k].j-1].t-bl[r[k].i].t)/10;if(Math.abs(e)<Math.max(1.8,Math.abs(d)*.35)&&sec<120){const a=r[k-1],b=r[k+1];r.splice(k-1,3,{i:a.i,j:b.j,lev:med(bl.slice(a.i,b.j).map(x=>x.v))});go=true}}
   for(let k=1;k<r.length-2&&!go;k++){const e=r[k+2].lev-r[k-1].lev,sec=(bl[r[k+1].j-1].t-bl[r[k].i].t)/10;if(Math.abs(e)<1.8&&sec<150){const a=r[k-1],b=r[k+2];r.splice(k-1,4,{i:a.i,j:b.j,lev:med(bl.slice(a.i,b.j).map(x=>x.v))});go=true}}
   if(go)continue;let w=-1,d=min;for(let k=0;k<r.length-1;k++){const e=Math.abs(r[k+1].lev-r[k].lev);if(e<d){d=e;w=k}}if(w>=0){join(w);go=true}}
  // il punto del cambio: il momento piu silenzioso fra l'ultimo pezzo di prima e il primo di dopo
  const o=[];r.forEach((x,k)=>{let a=0;if(k){const p=bl[x.i-1].t,q=bl[x.i].t+B;let best=Infinity;const gap=q-p>150;a=bl[x.i].t;
    if(!gap){let bs=-Infinity;for(let t=p-20;t<=q+20;t++){if(t<60||t>n-60)continue;const f=(u,v)=>{let s=0,c=0;for(let z=u;z<v;z++)if(l[z]>loud-22){s+=l[z];c++}return c>10?s/c:null},x1=f(t-60,t),x2=f(t,t+60);if(x1==null||x2==null)continue;const dd=(x2-x1)*Math.sign(x.lev-r[k-1].lev);if(dd>bs){bs=dd;a=t}}}
    else for(let t=p+B-10;t<bl[x.i].t;t++){let e=0;for(let z=0;z<10;z++)e+=l[t+z];if(e<best){best=e;a=t+5}}}
   o.push({a,lev:x.lev})});o.forEach((x,k)=>x.b=k+1<o.length?o[k+1].a:l.length);return o}
 return{band,find,pct}})();
if(typeof module!=='undefined')module.exports=LV;
