#include "Engine.h"
#include "Params.h"
#include "Effects.h"

namespace mc {
namespace {
struct Ramp {
    float x{}, target{}, dx{};
    int remaining{};
    void set(float value, int steps) noexcept {
        if (!steps) { x=target=value; remaining=0; }
        else if (target!=value) { target=value; dx=(value-x)/steps; remaining=steps; }
    }
    float next() noexcept {
        if (remaining) x=(--remaining ? x+dx : target);
        return x;
    }
};
float clean(float sample) noexcept {
    return std::isfinite(sample) ? std::clamp(sample,-32.f,32.f) : 0.f;
}
Stereo blend(Stereo a, Stereo b, float weight) noexcept {
    if (weight>=1.f) return b;
    if (weight<=0.f) return a;
    return {a.l+(b.l-a.l)*weight,a.r+(b.r-a.r)*weight};
}
struct Module {
    Delay line;
    Effect effect;
    std::array<Ramp,16> smooth{};
    Values values{};
    Ramp on;
    int family=-1;
    bool branchB{}, asleep=true;
    void clear() noexcept {
        effect.reset(); line.reset(); asleep=true;
    }
    void setup(const Slot& s,int steps,bool change) noexcept {
        if (change) {
            branchB=s.branchB;
            if (family!=s.family) { clear(); family=s.family; steps=0; }
        }
        if (family!=s.family) return; // Finish fading the previous algorithm.
        on.set(s.active?1.f:0.f,steps);
        for(int j=0;j<16;++j) {
            const auto& spec=specs[family][j];
            smooth[j].set(s.p[j],asleep || spec.discrete() ? 0 : steps);
        }
    }
    Stereo tick(Stereo in,float sr,float bpm,bool high) noexcept {
        const float amount=on.next();
        if (amount==0) {
            if (!asleep) clear();
            return in;
        }
        asleep=false;
        for(int i=0;i<16;++i) values[i]=smooth[i].next();
        auto v=effect.tick(family,in,values,line,sr,bpm,high);
        return blend(in,{clean(v.l),clean(v.r)},amount);
    }
};
} // namespace
struct Engine::Rack {
    float sr=0;
    int steps{}, fade{};
    std::array<Module,8> modules;
    Order order{};
    bool parallel=false, high=true, first=true;
    Ramp mix,width,trim,balance,run,route;
    bool matches(const Settings& s) const noexcept {
        if(s.parallel!=parallel || s.order!=order || high!=s.high) return false;
        for(int i=0;i<8;++i)
            if(s.slots[i].family!=modules[i].family ||
               (parallel && s.slots[i].branchB!=modules[i].branchB)) return false;
        return true;
    }
    void configure(const Settings& s,bool commit) noexcept {
        if(commit) { order=s.order; parallel=s.parallel; high=s.high; }
        for(int j=0;j<8;++j) modules[j].setup(s.slots[j],first?0:steps,commit);
    }
    void process(float* left,float* right,int frames,const Settings& s) noexcept {
        bool transition=!first && !matches(s);
        const int time=first?0:steps;
        route.set(transition ? 0.f : 1.f,first?0:fade);
        configure(s,!transition);
        run.set(s.bypass ? 0.f : 1.f,time);
        width.set(s.width*.01f,time);
        mix.set(s.mix*.01f,time);
        balance.set(s.balance*.01f,time);
        trim.set(std::pow(10.f,s.trim*.05f),time);
        first=false;
        for(int i=0;i<frames;++i) {
            const float bridge=route.next();
            if (transition && !route.remaining) {
                configure(s,true); transition=false; route.set(1,fade);
            }
            const float x=clean(left[i]);
            const Stereo dry{x,right?clean(right[i]):x};
            Stereo a=dry,b=dry;
            for (int id:order) {
                auto& module=modules[id];
                auto& path=parallel && module.branchB ? b : a;
                path=module.tick(path,sr,s.bpm,high);
            }
            const float blendB=balance.next();
            auto wet=parallel ? blend(a,b,blendB) : a;
            const float side=.5f*(wet.l-wet.r)*(width.next()-1);
            wet.l+=side; wet.r-=side;
            auto out=blend(dry,wet,mix.next()*bridge);
            const float gain=trim.next();
            out=blend(dry,{out.l*gain,out.r*gain},run.next());
            if (right) { left[i]=clean(out.l); right[i]=clean(out.r); }
            else left[i]=clean(.5f*(out.l+out.r));
        }
    }
};
Engine::Engine():rack(std::make_unique<Rack>()) {}
Engine::~Engine()=default;
void Engine::prepare(double sampleRate) {
    rack->sr=std::isfinite(sampleRate)?float(std::clamp(sampleRate,8000.,384000.)):48000.f;
    rack->steps=int(.012f*rack->sr);
    rack->fade=int(.006f*rack->sr);
    for(auto& m:rack->modules) m.line.prepare(rack->sr);
    reset();
}
void Engine::reset() noexcept {
    rack->first=true;
    for(auto& m:rack->modules) { m.clear(); m.family=-1; }
}
void Engine::process(float* l,float* r,int n,const Settings& s) noexcept {
    if(rack->sr && l && n>0) rack->process(l,r,n,s);
}
}
