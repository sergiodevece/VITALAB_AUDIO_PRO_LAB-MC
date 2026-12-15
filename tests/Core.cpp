// Standalone, deterministic, device-free checks. Build without -ffast-math.
// All stimuli are synthetic measurement signals. No audio files are read or written.
#include "Engine.h"
#include "Params.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

// The process under test is single-threaded. Count C++ heap traffic ONLY while
// inside Engine::process. This cannot detect direct malloc or OS locks.
namespace heapCheck {
bool armed = false;
std::size_t allocations = 0, frees = 0, calls = 0;
void* allocate(std::size_t n, std::size_t align = 0) {
    if (armed) ++allocations;
    void* p = nullptr;
    if (align) {
        if (posix_memalign(&p, align, n ? n : 1)) throw std::bad_alloc();
    } else {
        p = std::malloc(n ? n : 1);
    }
    if (!p) throw std::bad_alloc();
    return p;
}
void release(void* p) noexcept {
    if (p && armed) ++frees;
    std::free(p);
}
}
void* operator new(std::size_t n) { return heapCheck::allocate(n); }
void* operator new[](std::size_t n) { return heapCheck::allocate(n); }
void* operator new(std::size_t n, std::align_val_t a) { return heapCheck::allocate(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return heapCheck::allocate(n, std::size_t(a)); }
void operator delete(void* p) noexcept { heapCheck::release(p); }
void operator delete[](void* p) noexcept { heapCheck::release(p); }
void operator delete(void* p, std::size_t) noexcept { heapCheck::release(p); }
void operator delete[](void* p, std::size_t) noexcept { heapCheck::release(p); }
void operator delete(void* p, std::align_val_t) noexcept { heapCheck::release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { heapCheck::release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { heapCheck::release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { heapCheck::release(p); }

namespace {
using namespace mc;
constexpr double tau = 2. * std::numbers::pi;
constexpr int fs = 48000;
int checks = 0, failures = 0;

void expect(bool pass, const std::string& msg) {
    ++checks;
    if (!pass) {
        ++failures;
        std::fprintf(stderr, "FAIL %s\n", msg.c_str());
    }
}

using Channel = std::vector<float>;
struct Audio {
    Channel l, r;
    explicit Audio(int n) : l(n), r(n) {}
    int size() const { return static_cast<int>(l.size()); }
};
Audio probe(int n) {
    // Independent seeded broadband components plus non-harmonic analysis tones.
    uint32_t seed = 0x9E3779B9;
    auto noise = [&] {
        seed = 1664525u * seed + 1013904223u;
        return float(seed >> 8) * (1.f / 8388608.f) - 1.f;
    };
    Audio a(n);
    for (int i = 0; i < n; ++i) {
        a.l[i] = .08f * noise() + .12f * float(std::sin(tau * i * 997 / fs));
        a.r[i] = .06f * noise() + .10f * float(std::cos(tau * i * 277 / fs));
    }
    return a;
}
double distance(const Audio& a, const Audio& b) {
    double sum = 0;
    for (int i = 0; i < a.size(); ++i) {
        const double l = a.l[i] - b.l[i], r = a.r[i] - b.r[i];
        sum += l * l + r * r;
    }
    return std::sqrt(sum / (2 * a.size()));
}
Audio blend(Audio a, const Audio& b, float weight) {
    for (int i = 0; i < a.size(); ++i) {
        a.l[i] += weight * (b.l[i] - a.l[i]);
        a.r[i] += weight * (b.r[i] - a.r[i]);
    }
    return a;
}
void verify(const Audio& a) {
    for (const auto* c : {&a.l, &a.r})
        for (const auto f : *c)
            if (!std::isfinite(f) || std::abs(f) > 32.f)
                throw std::runtime_error("non-finite sample or runaway output");
}
Settings patch(int active = -1) {
    Settings s{};
    s.mix = 100;
    for (int i = 0; i < 8; ++i)
        s.slots[i] = {i, i == active, i >= 4, defaults(i)};
    return s;
}
void process(Engine& e, float* l, float* r, int n, const Settings& s) {
    ++heapCheck::calls;
    heapCheck::armed = true;
    e.process(l, r, n, s);
    heapCheck::armed = false;
}
void stream(Engine& e, Audio& a, const Settings& s, bool mono = false) {
    constexpr int sizes[]{1, 23, 64, 127, 2, 1024, 17, 7, 509};
    int block = 0;
    for (int i = 0; i < a.size();) {
        const int n = std::min(a.size() - i, sizes[block++ % std::size(sizes)]);
        process(e, a.l.data() + i, mono ? nullptr : a.r.data() + i, n, s);
        i += n;
    }
    verify(a);
}
Audio render(Engine& e, const Settings& s, Audio a) {
    e.reset();
    stream(e, a, s);
    return a;
}

void testGlobals(Engine& e) {
    const auto x = probe(12007);
    Settings s = patch();
    expect(distance(render(e, s, x), x) == 0., "empty chain transparent");
    s.width = 0;
    const auto mid = render(e, s, x);
    bool mono = true;
    for (int i = 0; i < mid.size(); ++i)
        mono &= std::abs(mid.l[i] - mid.r[i]) < 1.e-6f && std::abs(mid.l[i] - .5f*(x.l[i] + x.r[i])) < 1.e-6f;
    expect(mono, "global width zero = mid");
    s = patch(0);
    const auto y = render(e, s, x);
    s.mix = 25;
    expect(distance(render(e, s, x), blend(x, y, .25f)) < 2.e-7, "25% global mix");
    s.mix = 0;
    expect(distance(render(e, s, x), x) == 0., "0% global mix transparent");
    s.trim = 6.0206f;
    expect(distance(render(e, s, x), blend(Audio(x.size()), x, 2.f)) < 2.e-6, "trim +6.0206 dB doubles dry");
    s.bypass = true;
    s.mix = 100;
    s.width = 180;
    expect(distance(render(e, s, x), x) == 0., "global bypass ignores trim, width and DSP");
    s = patch(0);
    s.high = false;
    expect(distance(render(e, s, x), y) > 1.e-6, "quality controls fractional interpolation");
    auto monoIn = x;
    monoIn.r = monoIn.l;
    const auto stereoOut = render(e, s, monoIn);
    e.reset();
    stream(e, monoIn, s, true);
    double maxErr = 0;
    for (int i = 0; i < monoIn.size(); ++i)
        maxErr = std::max(maxErr, std::abs(monoIn.l[i] - .5 * (stereoOut.l[i] + stereoOut.r[i])));
    expect(maxErr < 2.e-6, "mono render = folded stereo reference");
}

void testFamilies(Engine& e) {
    const auto x = probe(fs);
    const auto zero = Audio(fs);
    for (int f = 0; f < 8; ++f) {
        const auto s = patch(f);
        const auto y = render(e, s, x);
        const std::string family = shortNames[f];
        const double change = distance(x, y), level = distance(y, zero);
        std::printf("%-8s default RMS %.6f, residual vs dry %.6f\n", shortNames[f], level, change);
        expect(change > 1.e-4 && level > 1.e-4, family + " meaningful nonzero output");
        auto oneBlock = x;
        e.reset();
        process(e, oneBlock.l.data(), oneBlock.r.data(), x.size(), s);
        expect(distance(oneBlock, y) < 1.e-6, family + " block partition invariance");
        expect(distance(render(e, s, zero), zero) < 1.e-9, family + " silent and clears tails after reset");
    }
}

void testRoutes(Engine& e) {
    const auto x = probe(fs / 2);
    // Compare the graph against independent one-slot renders. Select a
    // time-varying gain and a delayed copy so changing order is observable.
    auto a = patch(3), b = patch(5);
    b.slots[5].p[0] = 65;
    b.slots[5].p[14] = 0;
    const auto xa = render(e, a, x), xb = render(e, b, x);
    const auto xab = render(e, b, xa), xba = render(e, a, xb);
    expect(distance(xab, xba) > 1.e-4, "routing oracle discriminates order");
    auto both = a;
    both.slots[5] = b.slots[5];
    expect(distance(render(e, both, x), xab) < 2.e-6, "series A then B");
    std::swap(both.order[3], both.order[5]);
    expect(distance(render(e, both, x), xba) < 2.e-6, "reordered B then A");
    both.parallel = true;
    for (const int blendB : {0, 30, 100}) {
        both.balance = float(blendB);
        expect(distance(render(e, both, x), blend(xa, xb, blendB / 100.f)) < 2.e-6,
               "parallel branch B weight " + std::to_string(blendB));
    }
    both.slots[3].branchB = true;
    expect(distance(render(e, both, x), xba) < 2.e-6, "reassignment preserves order inside branch");
    both.balance = 0;
    expect(distance(render(e, both, x), x) == 0., "empty branch passes dry signal");
    auto copy = b;
    copy.slots[5].p[0] = 29;
    const auto reference = render(e, copy, xb);
    b.slots[7] = copy.slots[5];
    expect(distance(render(e, b, x), reference) < 2.e-6, "duplicate delays have independent time and history");
}

void testParameters(Engine& e) {
    // All 8! orderings must have distinct, reversible host parameter values.
    Order order{0,1,2,3,4,5,6,7};
    int rank = 0;
    bool roundTrip = true;
    do {
        roundTrip &= encode(order) == rank && decode(rank) == order;
        ++rank;
    } while (std::next_permutation(order.begin(), order.end()));
    expect(roundTrip && rank == 40320, "order encoding across all 8! permutations");

    // Perturb exactly one parameter at a time in a context where it applies.
    // In particular, division needs sync and ramp needs a speed transition.
    const auto x = probe(18000);
    int parameters = 0, responding = 0;
    for (int f = 0; f < 8; ++f) {
        for (int j = 0; j < 16; ++j) {
            const auto& spec = specs[f][j];
            if (!spec.id) continue;
            const auto label = std::string(ids[f]) + "." + spec.id;
            ++parameters;
            bool valid = spec.name && *spec.name && *spec.id && spec.lo < spec.hi
                && spec.def >= spec.lo && spec.def <= spec.hi && defaults(f)[j] == spec.def;
            for (int k = 0; k < j; ++k)
                if (specs[f][k].id && !std::strcmp(spec.id, specs[f][k].id)) valid = false;
            expect(valid, label + " metadata, default and unique ID");

            auto a = patch(f);
            auto& p = a.slots[f].p;
            a.bpm = 180;
            if (f == 3) { p[3] = 45; p[4] = 1; }
            if (f == 5) { p[0] = 48; p[15] = 0; }
            if (f == 6 && (j == 1 || j == 2)) p[6] = 1;
            if (f == 7) p[2] = 40;
            if (j == 15) { p[14] = 1; p[15] = 0; }
            auto b = a;
            float& value = b.slots[f].p[j];
            value = (p[j] - spec.lo > spec.hi - p[j]) ? spec.lo : spec.hi;
            if (!std::strcmp(spec.id, "phase")) value = p[j] + 85;
            if (j == 15) value = 2;
            auto run = [&](Settings target) {
                e.reset();
                if (f == 6 && j == 2) {
                    auto slow = target;
                    slow.slots[f].p[6] = 0;
                    auto lead = probe(2000);
                    stream(e, lead, slow);
                }
                auto audio = x;
                stream(e, audio, target);
                return audio;
            };
            const auto ref = run(a);
            const auto delta = distance(ref, run(b));
            const bool changed = delta > 1.e-7;
            responding += changed;
            expect(changed, label + " one-parameter sensitivity");
        }
    }
    std::printf("Permutation round-trip: %d encodings. Signal sensitivity: %d/%d controls\n",
                rank, responding, parameters);
}

int onset(const Channel& x) {
    return int(std::find_if(x.begin(), x.end(), [](float v) { return std::abs(v) > 1.e-4f; }) - x.begin());
}
double magnitude(const Channel& x, double hz) {
    double re = 0, im = 0;
    const int first = int(x.size()) / 2;
    for (int i = first; i < int(x.size()); ++i) {
        const double phase = tau * hz * i / fs;
        re += x[i] * std::cos(phase);
        im -= x[i] * std::sin(phase);
    }
    return 2 * std::hypot(re, im) / (x.size() - first);
}
void testTimingAndShift(Engine& e) {
    auto delay = patch(5);
    auto& p = delay.slots[5].p;
    p[0] = 50;
    p[1] = p[3] = p[4] = 0;
    p[5] = 100;
    p[14] = 0;
    Audio impulse(fs);
    impulse.l[0] = .5f;
    expect(std::abs(onset(render(e, delay, impulse).l) - 2400) <= 2, "50 ms echo @48k");
    p[14] = 1;
    p[15] = 6;
    for (int bpm : {120, 90}) {
        delay.bpm = float(bpm);
        const auto y = render(e, delay, impulse);
        const int start = onset(y.l);
        std::printf("Delay 1/4 at %d BPM: sample %d\n", bpm, start);
        expect(std::abs(start - fs * 60 / bpm) <= 2, "tempo-synced echo");
        expect(onset(y.r) == fs, "zero spread and feedback: no crossfeed");
    }

    auto ring = patch(4);
    auto& r = ring.slots[4].p;
    r[0] = 100;
    r[3] = r[4] = 0;
    r[5] = 100;
    Audio sine(fs / 2);
    for (int i = 0; i < sine.size(); ++i)
        sine.l[i] = .25f * float(std::sin(tau * i * 1000 / fs));
    for (int mode = 0; mode < 3; ++mode) {
        r[1] = float(mode);
        const auto y = render(e, ring, sine);
        const double low = magnitude(y.l, 900), high = magnitude(y.l, 1100);
        std::printf("Ring mode %d, 900/1100 Hz: %.6f / %.6f\n", mode, low, high);
        if (!mode) expect(low > .05 && high > .05, "ring modulation retains both sidebands");
        if (mode == 1) expect(high > .05 && high > 2 * low, "shift up favors upper sideband");
        if (mode == 2) expect(low > .05 && low > 2 * high, "shift down favors lower sideband");
    }
}

void testDelayBuffer() {
    Delay d;
    d.prepare(fs);
    constexpr int n = 3 * fs * 5 + 103;
    for (bool cubic : {false, true}) {
        for (int i = 0; i < n; ++i) d.push({float(i), -float(i)});
        auto y = d.read(3.5f, 4.f * fs, cubic);
        expect(y.l == n - 3.5f && y.r == -(n - 4 * fs), "wrapped fractional and 4-second reads");
        y = d.read(-99, 1.e20f, cubic);
        expect(y.l == n - 1 && std::isfinite(y.r), "out-of-range tap bounds");
        d.reset();
        y = d.read(3.5f, 4.f * fs, cubic);
        expect(y.l == 0 && y.r == 0, "delay reset invalidates previous samples");
    }
}

void testChorusTail(Engine& e) {
    // Regression: including drive in the feedback path previously allowed
    // self-oscillation after a short burst at maximum drive and regeneration.
    auto s = patch(0);
    auto& p = s.slots[0].p;
    p[0] = 10; p[1] = 100; p[2] = 1; p[3] = 8; p[5] = 100;
    p[6] = 1; p[8] = 20; p[9] = 20000; p[11] = 100; p[12] = 75;
    const auto burst = render(e, s, probe(fs));
    Audio decay(fs), tail(fs), silence(fs);
    stream(e, decay, s);
    stream(e, tail, s);
    const auto rms = distance(tail, silence);
    std::printf("Chorus extreme drive/regen, RMS 1-2 s after burst: %.9g\n", rms);
    expect(distance(burst, silence) > .001 && rms < 1.e-6, "chorus regeneration decays after excitation");
}

void testSwitching(Engine& e) {
    // A fully wet, long delay yields predictable silence during all switches.
    auto s = patch(5);
    auto& p = s.slots[5].p;
    p[0] = 1000;
    p[3] = 0;
    p[5] = 100;
    p[14] = 0;
    Audio dc(2400);
    std::fill(dc.l.begin(), dc.l.end(), .25f);
    e.reset();
    float previous = 0;
    auto transition = [&](float target, const char* name) {
        auto y = dc;
        stream(e, y, s);
        float maxJump = 0;
        for (auto v : y.l) {
            maxJump = std::max(maxJump, std::abs(previous - v));
            previous = v;
        }
        expect(maxJump < .005f && std::abs(previous - target) < 1.e-6f, name);
    };
    transition(0, "initial wet delay");
    s.bypass = true;
    transition(.25f, "bypass ramps to dry");
    s.bypass = false;
    transition(0, "bypass ramps back");
    s.slots[5].active = false;
    transition(.25f, "module deactivation ramps to dry");
    s.slots[5].active = true;
    transition(0, "module activation ramps to wet");
    s.parallel = true;
    s.balance = 0;
    transition(.25f, "mode change commits serial to parallel");
    s.balance = 100;
    transition(0, "branch blend ramps");
    p[5] = 0;
    transition(.25f, "slot mix ramps");
    p[5] = 100;
    transition(0, "slot mix ramps back");
    s.slots[5] = {3, true, true, defaults(3)};
    s.slots[5].p[1] = 0;
    transition(.25f, "family change commits");
    s.trim = 6.0206f;
    transition(.5f, "trim change ramps");
}

void stress(Engine& e) {
    for (const int sr : {44100, 48000, 96000, 192000}) {
        e.prepare(sr);
        auto s = patch();
        for (auto& slot : s.slots) slot.active = true;
        constexpr int sizes[]{1, 0, 7, 31, 128, 511, 4097, 8192};
        float peak = 0;
        bool guards = true;
        for (int k = 0; k < 128; ++k) {
            if (k % 8 == 0) {
                s.order = decode((k * 2387) % 40320);
                s.high = (k & 8) != 0;
                s.parallel = (k & 16) != 0;
                s.balance = float((17 * k) % 101);
                s.bpm = (k & 32) ? 300.f : 30.f;
                s.width = (k & 64) ? 0.f : 200.f;
                s.trim = (k & 32) ? -24.f : 24.f;
                for (int i = 0; i < 8; ++i) {
                    const int f = (i + k / 8) % 8;
                    auto& slot = s.slots[i];
                    slot = {f, true, (i % 2) != 0, defaults(f)};
                    for (int j = 0; j < 16; ++j) {
                        const auto& spec = specs[f][j];
                        if (spec.id)
                            slot.p[j] = (j == 5 || ((j + f + k / 8) & 1)) ? spec.hi : spec.lo;
                    }
                }
            }
            const int n = sizes[k % std::size(sizes)];
            auto x = probe(n + 2);
            x.l.front() = x.r.front() = -17.f;
            x.l.back() = x.r.back() = 17.f;
            if (n >= 31) {
                x.l[1] = std::numeric_limits<float>::quiet_NaN();
                x.r[2] = std::numeric_limits<float>::infinity();
                x.r[3] = std::numeric_limits<float>::denorm_min();
            }
            process(e, x.l.data() + 1, x.r.data() + 1, n, s);
            verify(x);
            guards &= x.l.front() == -17 && x.r.front() == -17 && x.l.back() == 17 && x.r.back() == 17;
            for (int i = 1; i <= n; ++i)
                peak = std::max({peak, std::abs(x.l[i]), std::abs(x.r[i])});
        }
        std::printf("Stress %d Hz, 0..8192 frames, extreme trim and feedback: peak %.5f\n", sr, peak);
        expect(guards && peak > 1.e-5f && peak <= 32.f, "finite, bounded, in-place, guard samples untouched");
    }
}
} // namespace

int main() {
    try {
        Engine e;
        e.prepare(fs);
        testGlobals(e);
        testFamilies(e);
        testRoutes(e);
        testParameters(e);
        testTimingAndShift(e);
        testDelayBuffer();
        testChorusTail(e);
        testSwitching(e);
        stress(e);
        std::printf("Engine::process: %zu calls, %zu C++ allocations, %zu deallocations\n",
                    heapCheck::calls, heapCheck::allocations, heapCheck::frees);
        expect(heapCheck::allocations == 0 && heapCheck::frees == 0, "C++ heap traffic in render");
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Core exception: %s\n", ex.what());
        return 2;
    }
    std::printf("Core: %d / %d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
