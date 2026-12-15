#pragma once

// Shared, offline test specification for the *packaged* plug-ins. No shared
// objects from the effect itself are linked into either test host.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace probe {
inline void check(bool valid, const std::string& reason) {
    if (!valid) throw std::runtime_error(reason);
}

using State = std::vector<std::uint8_t>;
struct Measurement {
    double error{}, energy{};
    float peakError{};
};

// Send deterministic, decorrelated test noise. Measure error relative to a
// scaled dry reference only after allowing the parameter ramps to settle.
template <typename Plugin>
Measurement measure(Plugin& plugin, int hz, int maxBlock, float gain = 1.f) {
    std::uint32_t seed = 0x4c61624d;
    const auto sample = [&] {
        seed = 1664525u * seed + 1013904223u;
        return (static_cast<float>(seed >> 8) * (1.f / 16777216.f) - .5f) * .16f;
    };
    std::vector<float> l(maxBlock), r(maxBlock), inL(maxBlock), inR(maxBlock);
    Measurement m;
    const int warmup = hz / 3, frames = hz;
    int block = 0;
    for (int pos = 0; pos < frames; ++block) {
        const int cap = block % 9 == 0 ? 1 : (block % 9 == 5 ? 37 : maxBlock);
        const int n = std::min({cap, maxBlock, frames - pos});
        for (int i = 0; i < n; ++i) {
            inL[i] = l[i] = sample();
            inR[i] = r[i] = sample();
        }
        plugin.render(l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]) ||
                std::abs(l[i]) > 4.f || std::abs(r[i]) > 4.f)
                throw std::runtime_error("non-finite sample or runaway level");
            if (pos + i < warmup) continue;
            const float el = l[i] - gain * inL[i], er = r[i] - gain * inR[i];
            m.error += el * el + er * er;
            m.energy += l[i] * l[i] + r[i] * r[i];
            m.peakError = std::max({m.peakError, std::abs(el), std::abs(er)});
        }
        pos += n;
    }
    return m;
}

// Measure an actual period in the audio path. The default tremolo has 80%
// depth, so a constant 0.125 input crosses 0.075 once upwards per cycle.
template <typename Plugin>
void checkTempo(Plugin& fx, int hz, int block) {
    std::vector<float> l(block), r(block);
    for (const int bpm : {90, 150}) {
        fx.setTempo(bpm);
        const int expected = hz * 60 / bpm;
        int last = -1, periods = 0;
        float previous = 0;
        for (int pos = 0; pos < hz * 3; pos += block) {
            std::fill(l.begin(), l.end(), .125f);
            std::fill(r.begin(), r.end(), .125f);
            fx.render(l.data(), r.data(), block);
            for (int i = 0; i < block; ++i) {
                if (pos + i > hz / 3 && previous < .075f && l[i] >= .075f) {
                    if (last >= 0) {
                        const int period = pos + i - last;
                        check(std::abs(period - expected) <= 3, "host tempo " + std::to_string(bpm) +
                              " BPM, expected " + std::to_string(expected) +
                              " samples, got " + std::to_string(period));
                        ++periods;
                    }
                    last = pos + i;
                }
                previous = l[i];
            }
        }
        check(periods >= 2, "insufficient tremolo cycles");
        std::cout << "PASS host tempo " << bpm << " BPM, " << periods
                  << " periods within 3 samples of " << expected << std::endl;
    }
}

template <typename Make>
int run(Make make) {
    constexpr std::array<const char*, 8> active{
        "01 Active", "02 Active", "03 Active", "04 Active",
        "05 Active", "06 Active", "07 Active", "08 Active"};
    constexpr std::array<const char*, 8> names{
        "Chorus", "Flanger", "Phaser", "Tremolo",
        "Ring Shifter", "Modulation Delay", "Rotor Cabinet", "Auto Pan"};
    for (const auto& [hz, block] : std::array<std::array<int, 2>, 3>{{
            {44100, 64}, {48000, 257}, {96000, 512}}}) {
        auto fx = make(hz, block);
        std::cout << hz << " Hz, max block " << block << ", " << fx->count()
                  << " parameters" << std::endl;
        const auto expect = [&](const char* label, float value) {
            const float actual = fx->get(label);
            check(std::abs(actual - value) < .001f, std::string(label)
                + " expected " + std::to_string(value) + " got " + std::to_string(actual));
        };
        expect("Global Mix", .75f);
        expect("Output Trim", .5f);
        expect("Bypass", 0);
        for (size_t s = 0; s < active.size(); ++s) expect(active[s], s == 0 ? 1.f : 0.f);
        const auto initial = measure(*fx, hz, block);
        check(initial.error > .01 && initial.energy > .01, "initial chorus silent or dry");
        fx->set("Global Mix", 0);
        const auto dry = measure(*fx, hz, block);
        check(dry.peakError < 1.e-5f, "zero mix changed input");
        fx->set("Output Trim", .25f); // -12 dB
        const auto trim = measure(*fx, hz, block, std::pow(10.f, -.6f));
        check(trim.peakError < 1.e-5f, "trim change did not reach DSP");
        fx->set("Global Mix", 1);
        fx->set("Bypass", 1);
        const auto bypass = measure(*fx, hz, block);
        check(bypass.peakError < 1.e-5f, "bypass changed input");
        std::cout << "PASS dry / trim -12 dB / bypass, peak errors "
                  << dry.peakError << " / " << trim.peakError << " / "
                  << bypass.peakError << std::endl;

        fx->set("Bypass", 0);
        fx->set("Output Trim", .5f);
        fx->set(active[0], 0);
        check(measure(*fx, hz, block).peakError < 1.e-5f, "disabled layers not transparent");
        if (hz == 48000) {
            for (size_t s = 0; s < active.size(); ++s) {
                if (s > 0) fx->set(active[s - 1], 0);
                fx->set(active[s], 1);
                const auto wet = measure(*fx, hz, block);
                check(wet.error > .01 && wet.energy > .01, std::string("silent or dry ") + names[s]);
                std::cout << "PASS solo " << names[s] << ", sum squared difference "
                          << wet.error << std::endl;
            }
            fx->set(active[7], 0);
        }

        fx->set(active[3], 1);
        fx->set("04 Tremolo Sync", 1);
        fx->set("04 Tremolo Division", .6f); // quarter note
        if (hz == 48000) checkTempo(*fx, hz, block);
        fx->set("Routing", 1);
        fx->set("Path B Blend", 1);
        fx->set("05 Effect", 3.f / 7.f); // duplicate tremolo on B
        fx->set("05 Tremolo Depth", 0);
        fx->set(active[4], 1);
        check(measure(*fx, hz, block).peakError < 1.e-5f, "A leaked into B or depth ignored");
        fx->set("05 Tremolo Depth", .9f);
        check(measure(*fx, hz, block).error > .01, "duplicate on B did not respond");
        fx->set(active[4], 0);
        check(measure(*fx, hz, block).peakError < 1.e-5f, "inactive B changed input");
        fx->set("04 Path", 1);
        check(measure(*fx, hz, block).error > .01, "moving layer to B had no effect");
        std::cout << "PASS parallel branches, family duplication, layer depth and reassignment" << std::endl;

        // Save changes after delivery via a render block. Destroy the entire
        // instance before restoring the format-specific state in a new one.
        fx->set("Path B Blend", .82f);
        fx->set("Global Mix", .38f);
        fx->set("Output Trim", .375f);
        fx->set("01 Chorus Rate", .92f);
        fx->set("Bypass", 1);
        measure(*fx, hz, block);
        const float rate = fx->get("01 Chorus Rate");
        check(std::abs(rate - .92f) < .003f, "rate automation not accepted");
        const State bytes = fx->save();
        check(!bytes.empty(), "empty state");
        fx.reset();
        fx = make(hz, block);
        fx->restore(bytes);
        expect("Bypass", 1);
        expect("Global Mix", .38f);
        expect("Output Trim", .375f);
        expect("01 Chorus Rate", rate);
        expect("04 Tremolo Sync", 1);
        expect("04 Tremolo Division", .6f);
        expect("Routing", 1);
        expect("Path B Blend", .82f);
        expect("04 Path", 1);
        expect("05 Effect", 3.f / 7.f);
        expect("05 Tremolo Depth", .9f);
        for (size_t s = 0; s < active.size(); ++s) expect(active[s], s == 3 ? 1.f : 0.f);
        check(measure(*fx, hz, block).peakError < 1.e-5f, "restored bypass changed input");
        fx->set("Bypass", 0);
        const auto resumed = measure(*fx, hz, block, std::pow(10.f, -.3f));
        check(resumed.energy > .01 && resumed.error > .01, "restored tremolo silent or dry");
        std::cout << "PASS fresh instance state (" << bytes.size()
                  << " bytes), active layers, rate, mix, trim, bypass and resumed audio" << std::endl;
    }
    return 0;
}
} // namespace probe
