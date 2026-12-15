#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace mc {
struct Stereo { float l{},r{}; };
using Values = std::array<float,16>;
constexpr float beats(int index) noexcept {
    constexpr float lengths[]{.125f,1.f/6,.25f,1.f/3,.5f,.75f,1.f,1.5f,2.f,3.f,4.f};
    return lengths[std::clamp(index,0,10)];
}
struct Slot { int family{}; bool active{},branchB{}; Values p{}; };
struct Settings {
    float mix=75, trim=0,width=100,balance=30,bpm=120;
    bool bypass=false, parallel=false, high=true;
    std::array<int,8> order{0,1,2,3,4,5,6,7};
    std::array<Slot,8> slots{};
};

class Delay {
    std::vector<Stereo> data;
    int pos{}, valid{}, n{};
    template<bool right> float tap(int ago) const noexcept {
        if (ago < 1 || ago > valid) return 0.f;
        const auto& s=data[static_cast<size_t>(pos>=ago?pos-ago:n+pos-ago)];
        return right ? s.r : s.l;
    }
    template<bool right> float interp(float d, bool high) const noexcept {
        d=std::clamp(d,1.f,float(n-3));
        const int i=static_cast<int>(d);
        float t=d-i,b=tap<right>(i),c=tap<right>(i+1);
        if (!high || i==1) return b+t*(c-b);
        const float a=tap<right>(i-1),e=tap<right>(i+2);
        return b+.5f*t*((c-a)+t*((2*a-5*b+4*c-e)+t*((3*(b-c))+e-a)));
    }
public:
    void prepare(double rate) {
        n=int(std::ceil(rate*4.1))+4;
        data.resize(static_cast<size_t>(n));
        reset();
    }
    void reset() noexcept { pos=valid=0; }
    void push(Stereo v) noexcept {
        data[static_cast<size_t>(pos)]=v;
        if (++pos==n) pos=0;
        valid=std::min(n,valid+1);
    }
    Stereo read(float left,float right,bool high) const noexcept {
        return {interp<false>(left,high),interp<true>(right,high)};
    }
};
}
