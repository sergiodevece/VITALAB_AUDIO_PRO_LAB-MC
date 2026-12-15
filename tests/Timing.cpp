// Informative elapsed times only: offline, single thread, no host or audio device.
#include "Engine.h"
#include "Params.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    using namespace mc;
    using Clock=std::chrono::steady_clock;
    constexpr int block=128;
    std::puts("Offline engine only; 128 frames; one second warm-up + four seconds measured per run; time includes scheduler interruptions.");
    for(int sr:{48000,96000}) {
        for(int mode=0;mode<3;++mode) {
            Engine engine;
            engine.prepare(sr);
            Settings s;
            for(int i=0;i<8;++i) {
                int f=mode==2?0:i;
                s.slots[i]={f,mode!=0 || i==0, i>=4, defaults(f)};
                if(mode==2) s.slots[i].p[3]=8.f;
            }
            std::uint32_t rand=11;
            float x[block],y[block];
            std::vector<double> times;
            times.reserve(4*sr/block);
            double sum=0;
            for(int k=-sr/block;k<4*sr/block;++k) {
                for(int j=0;j<block;++j) {
                    rand=rand*1664525u+1013904223u;
                    x[j]=float(rand>>16)*.000002f-.065536f;
                    y[j]=-.8f*x[j];
                }
                auto begin=Clock::now();
                engine.process(x,y,block,s);
                auto end=Clock::now();
                double us=std::chrono::duration<double,std::micro>(end-begin).count();
                if(k>=0) {times.push_back(us);sum+=us;}
                if(!std::isfinite(x[0]+y[0])) return 1;
            }
            std::sort(times.begin(),times.end());
            std::printf("%d Hz | %-20s | mean %.1f us | p99 %.1f us | max %.1f us | budget %.1f us per block\n",
                        sr,mode==0?"one chorus":mode==1?"eight different":"eight chorus x8",
                        sum/times.size(),times[times.size()*99/100],times.back(),1e6*block/sr);
        }
    }
}
