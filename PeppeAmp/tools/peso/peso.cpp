#include "NAM/get_dsp.h"
#include "NAM/slimmable.h"
#include <chrono>
#include <cstdio>
#include <cmath>
int main(int c,char**v){ for(double sz:{0.0,1.0}){ auto d=nam::get_dsp(std::filesystem::path(v[1])); if(auto*s=dynamic_cast<nam::SlimmableModel*>(d.get())) s->SetSlimmableSize(sz);
 int B=128; d->ResetAndPrewarm(48000,B); std::vector<NAM_SAMPLE> a(B),b(B); NAM_SAMPLE*pa=a.data(),*pb=b.data(); double best=1e9; long N=48000*4/B; double e=0;
 for(int k=0;k<3;k++){ auto t=std::chrono::steady_clock::now(); for(long i=0;i<N;i++){ for(int j=0;j<B;j++) a[j]=(NAM_SAMPLE)(0.2*std::sin((i*B+j)*0.05)); d->process(&pa,&pb,B); e+=b[3]; } best=std::min(best,std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count()/4);} 
 printf("  size %.0f: %.2f%% di un core (%g)\n",sz,best*100,e);} }
