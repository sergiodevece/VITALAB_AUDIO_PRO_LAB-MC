#pragma once
#include "DspTypes.h"

namespace mc {
inline constexpr const char* names[]{"Chorus","Flanger","Phaser","Tremolo","Ring Shifter","Mod Delay","Rotor Cabinet","Auto Pan"};
inline constexpr const char* shortNames[]{"Chorus","Flanger","Phaser","Tremolo","Ring Shift","Mod Delay","Rotor","Auto Pan"};
inline constexpr const char* ids[]{"chorus","flanger","phaser","tremolo","ring","delay","rotor","pan"};
enum Group { Mod, Tone, Space, Colouration };
inline constexpr const char* groups[]{"Modulation","Tone","Stereo","Character"};
struct Spec {
    const char* id{};
    const char* name{};
    float lo{},hi{},def{};
    const char* unit="";
    Group group=Mod;
    float step=.1f,skew=1.f;
    const char* labels=nullptr;
    bool discrete() const { return labels!=nullptr || step>=1.f; }
};
constexpr auto makeSpecs() {
    std::array<std::array<Spec,16>,8> s{};
    auto rate=[](float v,float lo=.02f,float hi=12.f) -> Spec {
        return {"rate","Rate",lo,hi,v,"Hz",Mod,.01f,.4f};
    };
    auto depth=[](float v)->Spec {return {"depth","Depth",0,100,v,"%"};};
    auto phase=[](float v)->Spec {return {"phase","Phase",0,360,v,"°",Space};};
    auto width=[](float v)->Spec {return {"width","Width",0,200,v,"%",Space};};
    auto mix=[](float v)->Spec {return {"mix","Mix",0,100,v,"%"};};
    auto fb=[](float v,float m=95)->Spec {return {"feedback","Feedback",-m,m,v,"%",Colouration};};
    const Spec wave{"wave","Shape",0,3,0,"",Mod,1,1,"Sine|Triangle|Square|Saw"};
    const Spec hp{"hpf","HPF",20,1000,80,"Hz",Tone,.5f,.45f};
    const Spec lp{"lpf","LPF",2000,20000,12000,"Hz",Tone,.5f,.65f};
    s[0]={ rate(.72f,.05f,10),depth(42),{"delay","Delay",1,50,12.5f,"ms",Mod,.01f},
           {"voices","Voices",1,8,4,"",Colouration,1},width(138),mix(68),wave,phase(90),hp,lp,
           {"spread","Spread",0,200,140,"%",Space},{"drive","Drive",0,100,15,"%",Colouration},
           fb(22,75),{"vintage","Vintage",0,1,0,"",Colouration,1,1,"Off|On"} };
    s[1]={rate(.23f),depth(72),{"delay","Delay",.1f,12,2.1f,"ms",Mod,.01f,.55f},fb(48),width(100),
          mix(50),{"polarity","Polarity",0,1,0,"",Colouration,1,1,"Normal|Invert"},phase(90),wave};
    s[2]={rate(.38f),depth(78),{"centre","Centre",80,8000,960,"Hz",Tone,.5f,.4f},fb(38,90),
          width(115),mix(50),{"stages","Stages",0,5,2,"",Colouration,1,1,"2|4|6|8|10|12"},phase(75),wave};
    s[3]={rate(4.5f,.05f,30),depth(80),{"symmetry","Symmetry",5,95,50,"%"},phase(0),
          {"mode","Stereo",0,2,0,"",Space,1,1,"Linked|Offset|Alternating"},mix(100),wave};
    s[4]={ Spec{"freq","Frequency",0,4000,125,"Hz",Tone,.01f,.32f},
           {"mode","Mode",0,2,0,"",Colouration,1,1,"Ring|Shift Up|Shift Down"},
           rate(.48f,.02f,20),depth(10),{"offset","Offset",-100,100,3,"Hz",Space,.01f},mix(85),wave};
    s[5]={ Spec{"time","Time",5,2000,360,"ms",Mod,.1f,.55f},fb(38),rate(.4f,.02f,10),depth(24),
           {"spread","Spread",-100,100,22,"%",Space},mix(35),wave,phase(90),hp,lp };
    s[6]={ Spec{"slow","Slow",.1f,3,.78f,"Hz",Mod,.01f},{"fast","Fast",3,12,6.8f,"Hz",Mod,.01f},
           {"accel","Ramp",.1f,10,1.8f,"s",Mod,.01f},
           {"balance","Horn",0,100,50,"%",Tone},width(125),mix(90),
           {"speed","Speed",0,1,0,"",Mod,1,1,"Slow|Fast"},{"level","Level",-18,6,0,"dB",Colouration},
           {"tone","Tone",-100,100,5,"%",Tone} };
    s[7]={rate(.56f,.02f,20),depth(90),phase(0),
          {"mode","Pan Law",0,2,0,"",Space,1,1,"Balance|Equal Power|Crossfeed"},width(100),mix(100),wave};
    for(int f=0;f<8;++f) if(f!=6) {
        s[f][14]={"sync","Sync",0,1,0,"",Mod,1,1,"Free|Sync"};
        s[f][15]={"division","Division",0,10,f==5?5.f:6.f,"",Mod,1,1,"1/32|1/16T|1/16|1/8T|1/8|1/8D|1/4|1/4D|1/2|1/2D|1/1"};
    }
    return s;
}
inline constexpr auto specs=makeSpecs();
inline Values defaults(int family) {
    Values p{};
    for(int i=0;i<16;++i) p[i]=specs[family][i].def;
    return p;
}
// One integer for the whole permutation. Every representable value has a valid order.
using Order=std::array<int,8>;
inline int encode(Order o) {
    int index=0;
    for(int i=0;i<8;++i) {
        int lower=0;
        for(int j=i+1;j<8;++j) lower+=o[j]<o[i];
        index=index*(8-i)+lower;
    }
    return index;
}
inline Order decode(int index) {
    Order result{}, bag{0,1,2,3,4,5,6,7};
    int step=40320;
    for(int i=0;i<8;++i) {
        step/=(8-i);
        const int from=index/step;
        result[i]=bag[from];
        index%=step;
        for(int j=from;j<7-i;++j) bag[j]=bag[j+1];
    }
    return result;
}
}
