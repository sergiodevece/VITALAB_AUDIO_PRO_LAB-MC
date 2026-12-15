#pragma once

#include "DspTypes.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace mc {

// One instance per slot. The engine provides bounded, smoothed controls and
// owns the large delay memory. A family change resets both histories.
class Effect {
public:
    void reset() noexcept { *this = Effect{}; }

    Stereo tick(int family, Stereo in, const Values& p, Delay& line,
                float sr, float bpm, bool high) noexcept {
        if (first) {
            switchK = pole(0.003f, sr);
            edgeK   = pole(0.00055f, sr);
        }

        // Clock phase is continuous across tempo changes. Delay sync clocks
        // the echo, leaving the independent pitch modulation in Hz.
        if (family != 6) {
            const bool echo = family == 5;
            const float hz = (family == 4 || echo) ? p[2] : p[0];
            float target = hz;
            if (!echo && p[14] >= 0.5f)
                target = bpm / (60.0f * beats(static_cast<int>(p[15])));
            approach(rate, target, switchK);
        }

        Stereo wet = in;
        switch (family) {
            case 0: wet = chorus(in, p, line, sr, high); break;
            case 1: wet = flanger(in, p, line, sr, high); break;
            case 2: wet = phaser(in, p, sr); break;
            case 3: wet = tremolo(in, p); break;
            case 4: wet = ring(in, p, sr); break;
            case 5: wet = echo(in, p, line, sr, bpm, high); break;
            case 6: wet = rotor(in, p, line, sr, high); break;
            case 7: wet = autoPan(in, p); break;
            default: break;
        }
        if (family != 6)
            advance(phase, rate, sr);
        first = false;
        return mix(in, wet, p[5] * 0.01f);
    }

private:
    static constexpr float pi = 3.14159265358979323846f;
    static constexpr float tau = 2.0f * pi;
    bool first = true;
    double phase = 0.0;
    float rate = 0.0f, switchK = 1.0f, edgeK = 1.0f;
    Stereo feedback{}, motion{};
    float selector = 0.0f;

    static float pole(float seconds, float sr) noexcept {
        return -std::expm1(-1.0f / (seconds * sr));
    }

    void approach(float& v, float target, float k) const noexcept {
        v = first ? target : v + k * (target - v);
    }

    static void advance(double& t, float hz, float sr) noexcept {
        t += static_cast<double>(hz) / sr;
        t -= std::floor(t);
    }

    static float wrap(double t) noexcept {
        return static_cast<float>(t - std::floor(t));
    }

    static Stereo mix(Stereo a, Stereo b, float t) noexcept {
        if (t <= 0.0f) return a;
        if (t >= 1.0f) return b;
        return {a.l + t * (b.l - a.l), a.r + t * (b.r - a.r)};
    }

    static Stereo width(Stereo x, float scale) noexcept {
        const float side = (x.l - x.r) * (0.5f * (scale - 1.0f));
        return {x.l + side, x.r - side};
    }

    // Linear at ordinary internal levels. The smooth knee bounds the signal
    // circulating in the feedback loops without clipping the direct path.
    static float guard(float x) noexcept {
        const float a = std::abs(x);
        if (a <= 1.0f) return x;
        return std::copysign(2.0f - 1.0f / a, x);
    }

    static Stereo inject(Stereo x, Stereo tap, float regen) noexcept {
        return {x.l + regen * guard(tap.l), x.r + regen * guard(tap.r)};
    }

    static float wave(double t, int shape, float symmetry = 0.5f) noexcept {
        float u = wrap(t);
        if (shape == 2) return u < symmetry ? 1.0f : -1.0f;
        // Move the halfway point of a cycle without changing its duration.
        if (symmetry != 0.5f)
            u = u < symmetry ? 0.5f * u / symmetry
                             : 0.5f + 0.5f * (u - symmetry) / (1.0f - symmetry);
        if (shape == 1) return 1.0f - 4.0f * std::abs(u - 0.5f);
        if (shape == 3) return 2.0f * u - 1.0f;
        return std::sin(tau * u);
    }

    Stereo modulate(double start, float offset, int shape, float k,
                    Stereo& state) const noexcept {
        approach(state.l, wave(start, shape), k);
        approach(state.r, wave(start + offset, shape), k);
        return state;
    }

    // Independent one-pole high/low cuts for the two regenerative delays.
    struct Filter {
        Stereo low{}, band{};
        float prevHP = -1.0f, prevLP = -1.0f, hp = 0.0f, lp = 0.0f;
        Stereo process(Stereo x, float highPass, float lowPass, float sr) noexcept {
            if (prevHP != highPass) {
                prevHP = highPass;
                hp = -std::expm1(-tau * highPass / sr);
            }
            if (prevLP != lowPass) {
                prevLP = lowPass;
                lp = -std::expm1(-tau * std::min(lowPass, sr * 0.48f) / sr);
            }
            low.l += hp * (x.l - low.l);
            low.r += hp * (x.r - low.r);
            band.l += lp * (x.l - low.l - band.l);
            band.r += lp * (x.r - low.r - band.r);
            return band;
        }
    } tone;

    struct Voice {
        double clock = 0.0;
        Stereo shape{};
        float gain = 0.0f;
    };
    std::array<Voice, 8> voices{};
    double drift = 0.0;

    Stereo chorus(Stereo x, const Values& p, Delay& line, float sr, bool high) noexcept {
        constexpr float ratios[8]{1.0f, 0.923f, 1.107f, 0.851f, 1.169f, 0.786f, 1.233f, 0.718f};
        const float spread = p[10] * 0.01f;
        const float depth = p[1] * 0.01f * std::min(0.8f * p[2], 7.5f);
        approach(selector, p[13], switchK);
        const float base = p[2] + selector * 0.14f * std::sin(tau * static_cast<float>(drift));
        advance(drift, 0.29f, sr);
        const float scale = 0.001f * sr;
        Stereo sum{};
        float gainSum = 0.0f;
        for (int i = 0; i < 8; ++i) {
            auto& v = voices[static_cast<std::size_t>(i)];
            approach(v.gain, i < static_cast<int>(p[3]) ? 1.0f : 0.0f, switchK);
            if (v.gain < 1.0e-5f) {
                v.gain = 0.0f;
                continue;
            }
            const double start = v.clock + p[7] / 360.0 + 0.381966 * i * spread;
            advance(v.clock, rate * ratios[i], sr);
            auto m = modulate(start, 0.25f * spread, static_cast<int>(p[6]), switchK, v.shape);
            const auto vout = line.read(scale * (base + depth * m.l),
                                        scale * (base + depth * m.r), high);
            sum.l += v.gain * vout.l;
            sum.r += v.gain * vout.r;
            gainSum += v.gain;
        }
        gainSum = std::max(1.0f, gainSum);
        Stereo y = tone.process({sum.l / gainSum, sum.r / gainSum}, p[8],
                                p[9] / (1.0f + 1.6f * selector), sr);
        // Keep the variable-gain drive *outside* the loop. Its small-signal
        // gain can exceed unity and would otherwise sustain a loud tail.
        line.push(inject(x, y, p[12] * 0.01f));
        const float drive = p[11] * 0.01f + 0.16f * selector;
        if (drive > 0.0f) {
            const float gain = 1.0f + 3.0f * drive;
            const float trim = 1.0f / std::sqrt(gain);
            y = mix(y, {trim * std::tanh(gain * y.l), trim * std::tanh(gain * y.r)},
                    std::min(1.0f, drive));
        }
        return width(y, p[4] * 0.01f);
    }

    Stereo flanger(Stereo x, const Values& p, Delay& line, float sr, bool high) noexcept {
        auto m = modulate(phase + p[7] / 360.0, p[4] * 0.0025f,
                          static_cast<int>(p[8]), switchK, motion);
        const float base = sr * 0.001f * p[2];
        const float excursion = (base - 1.0f) * p[1] * 0.01f;
        auto y = line.read(base + excursion * m.l, base + excursion * m.r, high);
        line.push(inject(x, y, p[3] * 0.01f));
        approach(selector, 1.0f - 2.0f * p[6], switchK);
        return {selector * y.l, selector * y.r};
    }

    // Each first-order lattice rotates or reflects an input and a stored sample.
    // The pair is norm-preserving even with a time-varying coefficient.
    std::array<Stereo, 12> allPass{};
    static float section(float x, float& memory, float a, float b) noexcept {
        const float y = a * x + b * memory;
        memory = b * x - a * memory;
        return y;
    }

    Stereo phaser(Stereo x, const Values& p, float sr) noexcept {
        auto m = modulate(phase + p[7] / 360.0, p[4] * 0.0025f,
                          static_cast<int>(p[8]), switchK, motion);
        auto coeff = [&](float u) noexcept {
            const float f = std::clamp(p[2] * std::exp2(0.028f * p[1] * u), 15.0f, 0.44f * sr);
            const float g = std::tan(pi * f / sr);
            return (g - 1.0f) / (g + 1.0f);
        };
        const float al = coeff(m.l), ar = coeff(m.r);
        const float bl = std::sqrt(1.0f - al * al), br = std::sqrt(1.0f - ar * ar);
        auto y = inject(x, feedback, p[3] * 0.01f);
        approach(selector, p[6], switchK);
        // Keep the entire ladder warm to crossfade adjacent even-order taps.
        Stereo out{};
        for (int i = 0; i < 12; ++i) {
            auto& z = allPass[static_cast<std::size_t>(i)];
            y.l = section(y.l, z.l, al, bl);
            y.r = section(y.r, z.r, ar, br);
            if ((i & 1) != 0) {
                const float gain = std::max(0.0f, 1.0f - std::abs(selector - static_cast<float>(i / 2)));
                out.l += gain * y.l;
                out.r += gain * y.r;
            }
        }
        feedback = out;
        return out;
    }

    Stereo tremolo(Stereo x, const Values& p) noexcept {
        const auto shape = static_cast<int>(p[6]);
        const float symmetry = 0.01f * p[2];
        const double start = phase + p[3] / 360.0;
        const float l = wave(start, shape, symmetry);
        const float r = wave(start + 0.25 * p[4], shape, symmetry);
        approach(motion.l, l, edgeK);
        approach(motion.r, r, edgeK);
        const float amount = p[1] * 0.005f;
        return {x.l * (1.0f - amount * (1.0f - motion.l)),
                x.r * (1.0f - amount * (1.0f - motion.r))};
    }

    // A polyphase quadrature network. Each path is six cascaded sections
    // H(z)=(a-z^-2)/(1-a*z^-2). Q has an extra one-sample delay. These
    // coefficients fit a 90-degree difference from 0.000205 to 0.499795 Fs.
    struct Quadrature {
        Stereo memory[2][12]{}, previous{};
        int parity = 0;
        void process(Stereo x, Stereo& i, Stereo& q) noexcept {
            constexpr float a[12]{
                0.1232842072f, 0.6015933947f, 0.8665076131f,
                0.9599394615f, 0.9885147472f, 0.9971741160f,
                0.3729526036f, 0.7642926242f, 0.9263202413f,
                0.9784325505f, 0.9940389923f, 0.9991697749f};
            auto* state = memory[parity];
            parity ^= 1;
            auto run = [&](int start) noexcept {
                Stereo v = x;
                for (int j = start; j < start + 6; ++j) {
                    const Stereo next{a[j] * v.l + state[j].l, a[j] * v.r + state[j].r};
                    state[j] = {a[j] * next.l - v.l, a[j] * next.r - v.r};
                    v = next;
                }
                return v;
            };
            i = run(0);
            q = previous;
            previous = run(6);
        }
    } analytic;
    double carrierL = 0.0, carrierR = 0.0;
    float shiftUp = 0.0f, shiftDown = 0.0f;

    Stereo ring(Stereo x, const Values& p, float sr) noexcept {
        approach(motion.l, wave(phase, static_cast<int>(p[6])), edgeK);
        const float hz = p[0] + (p[0] + 100.0f) * (0.01f * p[3]) * motion.l;
        advance(carrierL, std::clamp(hz, -0.45f * sr, 0.45f * sr), sr);
        advance(carrierR, std::clamp(hz + p[4], -0.45f * sr, 0.45f * sr), sr);
        approach(shiftUp, p[1] == 1.0f ? 1.0f : 0.0f, switchK);
        approach(shiftDown, p[1] == 2.0f ? 1.0f : 0.0f, switchK);
        Stereo i{}, q{};
        analytic.process(x, i, q);
        auto multiply = [&](float sample, float real, float imag, double t) noexcept {
            const float angle = tau * static_cast<float>(t);
            return (sample + (shiftUp + shiftDown) * (real - sample)) * std::cos(angle)
                 + (shiftDown - shiftUp) * imag * std::sin(angle);
        };
        return {multiply(x.l, i.l, q.l, carrierL), multiply(x.r, i.r, q.r, carrierR)};
    }

    Stereo currentTap{}, nextTap{};
    float tapFade = 1.0f;

    Stereo echo(Stereo x, const Values& p, Delay& line, float sr,
                float bpm, bool high) noexcept {
        auto m = modulate(phase + p[7] / 360.0, 0.25f, static_cast<int>(p[6]), switchK, motion);
        const float seconds = p[14] >= 0.5f ? beats(static_cast<int>(p[15])) * 60.0f / bpm
                                            : p[0] * 0.001f;
        const float base = sr * std::clamp(seconds, 0.001f, 4.0f);
        const float spread = 0.005f * p[4];
        Stereo wanted{base * (1.0f - std::max(0.0f, spread)),
                      base * (1.0f + std::min(0.0f, spread))};

        // Slow movements can glide. For faster jumps (including tempo grid
        // changes), freeze two heads and crossfade instead of skipping audio.
        if (first) currentTap = wanted;
        if (tapFade >= 1.0f) {
            if (std::abs(wanted.l - currentTap.l) > 0.35f ||
                std::abs(wanted.r - currentTap.r) > 0.35f) {
                nextTap = wanted;
                tapFade = 0.0f;
            } else {
                currentTap = wanted;
            }
        }
        auto read = [&](Stereo times) noexcept {
            const float depth = 0.01f * p[3];
            const float maxSwing = 0.020f * sr;
            return line.read(times.l + depth * m.l * std::min(times.l * 0.7f, maxSwing),
                             times.r + depth * m.r * std::min(times.r * 0.7f, maxSwing), high);
        };
        auto y = read(currentTap);
        if (tapFade < 1.0f) {
            y = mix(y, read(nextTap), tapFade);
            tapFade += 50.0f / sr;
            if (tapFade >= 1.0f) currentTap = nextTap;
        }
        y = tone.process(y, p[8], p[9], sr);
        line.push(inject(x, y, p[1] * 0.01f));
        return y;
    }

    struct Cabinet {
        float oldRamp = -1.0f, drumK = 0.0f, hornK = 0.0f, crossover = 0.0f;
        float oldTone = -101.0f, oldLevel = -19.0f, tilt = 1.0f, level = 1.0f;
        float drumHz = 0.0f, hornHz = 0.0f;
        double drumAngle = 0.0, hornAngle = 0.24;
        Stereo drumLP{}, hornLP{};
    } cab;

    Stereo rotor(Stereo x, const Values& p, Delay& line, float sr, bool high) noexcept {
        if (first) cab.crossover = -std::expm1(-tau * 800.0f / sr);
        if (cab.oldRamp != p[2]) {
            cab.oldRamp = p[2];
            cab.hornK = pole(p[2] / 3.0f, sr);
            cab.drumK = pole(p[2] * 0.5f, sr);
        }
        if (cab.oldTone != p[8]) {
            cab.oldTone = p[8];
            cab.tilt = std::exp2(0.0075f * p[8]);
        }
        if (cab.oldLevel != p[7]) {
            cab.oldLevel = p[7];
            cab.level = std::pow(10.0f, 0.05f * p[7]);
        }
        const float target = p[6] >= 0.5f ? p[1] : p[0];
        approach(cab.hornHz, target, cab.hornK);
        approach(cab.drumHz, 0.83f * target, cab.drumK);
        advance(cab.hornAngle, cab.hornHz, sr);
        advance(cab.drumAngle, -cab.drumHz, sr);

        const float stereo = 0.01f * p[4];
        const float separation = 0.125f * stereo;
        const auto rotation = [&](double t) noexcept -> Stereo {
            return {std::cos(tau * (static_cast<float>(t) - separation)),
                    std::cos(tau * (static_cast<float>(t) + separation))};
        };
        const auto d = rotation(cab.drumAngle);
        const auto h = rotation(cab.hornAngle);
        const float scale = sr * 0.001f;
        const auto drum = line.read((3.5f - 0.72f * d.l) * scale, (3.5f - 0.72f * d.r) * scale, high);
        const auto horn = line.read((3.0f - 0.43f * h.l) * scale, (3.0f - 0.43f * h.r) * scale, high);
        line.push(x);
        const float hornGain = cab.level * cab.tilt * std::sqrt(std::max(0.0f, 0.02f * p[3]));
        const float drumGain = cab.level / cab.tilt * std::sqrt(std::max(0.0f, 2.0f - 0.02f * p[3]));
        auto radiate = [&](float bass, float treble, float& lpBass, float& lpTreble,
                           float drumPosition, float hornPosition) noexcept {
            lpBass += cab.crossover * (bass - lpBass);
            lpTreble += cab.crossover * (treble - lpTreble);
            return drumGain * (0.88f + 0.12f * drumPosition) * lpBass
                 + hornGain * (0.76f + 0.24f * hornPosition) * (treble - lpTreble);
        };
        return width({radiate(drum.l, horn.l, cab.drumLP.l, cab.hornLP.l, d.l, h.l),
                      radiate(drum.r, horn.r, cab.drumLP.r, cab.hornLP.r, d.r, h.r)}, stereo);
    }

    float crossfeed = 0.0f;
    Stereo autoPan(Stereo x, const Values& p) noexcept {
        const float u = wave(phase + p[2] / 360.0, static_cast<int>(p[6]));
        approach(motion.l, u, edgeK);
        const float pan = 0.01f * p[1] * motion.l;
        approach(selector, p[3] == 1.0f ? 1.0f : 0.0f, switchK);
        approach(crossfeed, p[3] == 2.0f ? 1.0f : 0.0f, switchK);
        x = width(x, p[4] * 0.01f);
        const float toLeft = std::max(0.0f, -pan);
        const float toRight = std::max(0.0f, pan);
        const Stereo balance{x.l * (1.0f - toRight), x.r * (1.0f - toLeft)};
        // sin/cos with sqrt(2) centre compensation. Crossfeed transfers
        // the missing contribution to the opposite channel (constant sum).
        const float angle = pi * 0.25f * (pan + 1.0f);
        const Stereo power{x.l * 1.41421356f * std::cos(angle),
                           x.r * 1.41421356f * std::sin(angle)};
        const auto y = mix(balance, power, selector);
        return {y.l + crossfeed * toLeft * x.r, y.r + crossfeed * toRight * x.l};
    }
};

} // namespace mc
