#pragma once

// Tests at the JUCE processor boundary. The core suite exercises the individual
// algorithms; this suite drives them exclusively through host-facing controls.
#include "Processor.h"
#include "Params.h"
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace mc_adapter_check {
using Param = juce::RangedAudioParameter;
using Bank = std::map<std::string, Param*>;

inline void check(bool passed, const std::string& reason) {
    if (!passed) throw std::runtime_error("Adapter: " + reason);
}

inline Bank inspect(mc::Processor& proc) {
    Bank params;
    std::set<int> hashes;
    std::set<std::string> labels;
    for (auto* p : proc.getParameters()) {
        auto* parameter = dynamic_cast<Param*>(p);
        check(parameter != nullptr, "expected ranged parameter");
        const auto key = parameter->getParameterID();
        const auto id = key.toStdString();
        const auto label = parameter->getName(256).toStdString();
        check(!id.empty() && params.emplace(id, parameter).second, "repeated ID " + id);
        // Masking also checks the stricter 31-bit compatibility mode.
        check(hashes.insert(key.hashCode() & 0x7fffffff).second, "host hash collision " + id);
        check(!label.empty() && labels.insert(label).second, "repeated label " + label);
        check(parameter->getVersionHint() > 0, "missing AU version hint " + id);
        check(std::abs(parameter->getDefaultValue() - parameter->getValue()) < 2.e-5f,
              "inconsistent default " + id);
    }
    check(proc.getBypassParameter() == params.at("bypass"), "missing registered bypass");
    return params;
}

inline void set(const Bank& params, const std::string& id, float plain) {
    auto* p = params.at(id);
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->convertTo0to1(plain));
    p->endChangeGesture();
}

inline void checkState() {
    mc::Processor source;
    const auto bank = inspect(source);
    // Each family has a complete independent bank for each physical slot.
    auto initial = source.snapshot();
    for (int i = 0; i < 8; ++i) {
        const auto& slot = initial.slots[i];
        check(slot.family == i && slot.active == (i == 0) && initial.order[i] == i,
              "initial layout");
        const auto prefix = "s" + std::to_string(i + 1) + ".";
        for (int family = 0; family < 8; ++family) {
            for (const auto& spec : mc::specs[family]) {
                if (!spec.id) continue;
                const auto id = prefix + mc::ids[family] + "." + spec.id;
                auto* param = bank.at(id);
                const auto& range = param->getNormalisableRange();
                check(range.start == spec.lo && range.end == spec.hi, "range " + id);
                check(std::abs(param->convertFrom0to1(param->getValue()) - spec.def) < .005f,
                      "default " + id);
                check(param->isAutomatable(), "not automatable " + id);
            }
        }
    }

    std::uint32_t pattern = 0x9e3779b9u;
    for (auto& [id, p] : bank) {
        pattern = pattern * 1664525u + 1013904223u;
        p->setValueNotifyingHost(float(pattern >> 8) * (1.f / 16777216.f));
    }
    const mc::Order order{4, 6, 3, 5, 1, 0, 7, 2};
    set(bank, "order", float(mc::encode(order)));
    set(bank, "parallel", 1);
    set(bank, "balance", 61);
    set(bank, "bypass", 1);
    set(bank, "s1.branch", 1);
    set(bank, "s5.branch", 0);
    set(bank, "s5.family", 0);
    set(bank, "s5.chorus.rate", 8.52f);
    set(bank, "s1.family", 0);
    set(bank, "s1.chorus.rate", .27f);
    set(bank, "s1.delay.sync", 1);
    set(bank, "s1.delay.division", 9);
    set(bank, "s1.delay.time", 588.f);
    source.selected = 4;
    source.folded = true;
    source.advanced = false;
    source.editorWidth = 1280;
    source.editorHeight = 760;

    juce::MemoryBlock data;
    source.getStateInformation(data);
    check(data.getSize() > 32, "empty state");
    mc::Processor dest;
    const auto fresh = inspect(dest);
    check(fresh.size() == bank.size(), "parameter count changed");
    const auto pristine = dest.snapshot();
    unsigned char bad[]{0x4c, 0x41, 0x42, 0x00, 0x27, 0x90, 0x00, 0x00};
    dest.setStateInformation(bad, 0);
    dest.setStateInformation(bad, sizeof(bad));
    dest.setStateInformation(data.getData(), int(data.getSize() / 2));
    for (int test = 0; test < 6; ++test) {
        auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize()));
        check(xml && xml->getNumChildElements() > 2, "expected complete XML");
        auto* last = xml->getChildElement(xml->getNumChildElements() - 1);
        switch (test) {
            case 0: xml->setAttribute("schema", 999); break;
            case 1: last->setAttribute("v", "nan"); break;
            case 2: last->setAttribute("v", "1.5"); break;
            case 3: last->setAttribute("v", ".4x"); break;
            case 4: last->setAttribute("id", "invalid_id"); break;
            case 5: last->setAttribute("id", xml->getChildElement(0)->getStringAttribute("id")); break;
        }
        juce::MemoryBlock corrupt;
        juce::AudioProcessor::copyXmlToBinary(*xml, corrupt);
        dest.setStateInformation(corrupt.getData(), int(corrupt.getSize()));
        check(dest.selected == 0 && !dest.folded && dest.advanced, "corrupt state changed UI");
    }
    check(dest.snapshot().order == pristine.order, "corrupt state changed order");
    for (auto& [id, p] : fresh)
        check(std::abs(p->getValue() - p->getDefaultValue()) < 2.e-5f, "partial restore " + id);
    dest.setStateInformation(data.getData(), int(data.getSize()));
    for (auto& [id, p] : fresh)
        check(std::abs(p->getValue() - bank.at(id)->getValue()) < 2.e-5f, "state mismatch " + id);

    const auto read = dest.snapshot();
    check(dest.selected == 4 && dest.folded && !dest.advanced && dest.editorWidth == 1280 &&
          dest.editorHeight == 760, "editor state not recalled");
    check(read.bypass && read.parallel && std::abs(read.balance - 61) < .001f && read.order == order,
          "restored topology");
    check(read.slots[0].branchB && !read.slots[4].branchB &&
          read.slots[0].family == 0 && read.slots[4].family == 0, "duplicate family assignments");
    check(std::abs(read.slots[0].p[0] - .27f) < .001f && std::abs(read.slots[4].p[0] - 8.52f) < .001f,
          "duplicate family banks merged");
    set(fresh, "s5.chorus.rate", 3.15f);
    check(std::abs(dest.snapshot().slots[0].p[0] - .27f) < .001f &&
          std::abs(dest.snapshot().slots[4].p[0] - 3.15f) < .001f, "automation did not follow slot");
    set(fresh, "s1.family", 5);
    const auto delay = dest.snapshot().slots[0];
    check(delay.family == 5 && delay.p[14] == 1 && delay.p[15] == 9 &&
          std::abs(delay.p[0] - 588.f) < .001f, "inactive family settings lost");
    std::cout << "PASS adapter " << bank.size() << " unique IDs, names and masked hashes; "
              << "fresh state round trip (" << data.getSize() << " bytes), malformed input, "
              << "duplicates, inactive banks and automation\n";
}

struct Clock final : juce::AudioPlayHead {
    double bpm = 120;
    bool available = true;
    juce::Optional<PositionInfo> getPosition() const override {
        if (!available) return {};
        PositionInfo pos;
        pos.setBpm(bpm);
        pos.setIsPlaying(true);
        return pos;
    }
};

// A synchronous parameter listener forces an audio read at a reproducible
// point DURING restore, after global mix but before the remaining writes.
// The audio block must see the previous complete patch until commit.
inline void checkRestoreBoundary() {
    struct Probe final : juce::AudioProcessorParameter::Listener {
        explicit Probe(mc::Processor& proc) : processor(proc) {}
        mc::Processor& processor;
        int callbacks = 0;
        float error = 0;
        void parameterGestureChanged(int, bool) override {}
        void parameterValueChanged(int, float) override {
            ++callbacks;
            juce::AudioBuffer<float> audio(2, 193);
            juce::MidiBuffer midi;
            for (int c = 0; c < 2; ++c)
                std::fill_n(audio.getWritePointer(c), 193, .125f);
            processor.processBlock(audio, midi);
            for (int i = 0; i < 193; ++i) error += std::abs(audio.getSample(0, i) - .125f);
        }
    };
    mc::Processor source;
    const auto incoming = inspect(source);
    set(incoming, "mix", 100);
    set(incoming, "trim", -12);
    set(incoming, "s1.active", 0);
    juce::MemoryBlock data;
    source.getStateInformation(data);
    mc::Processor target;
    const auto bank = inspect(target);
    set(bank, "mix", 0);
    target.prepareToPlay(48000, 193);
    juce::AudioBuffer<float> audio(2, 193);
    juce::MidiBuffer midi;
    audio.clear();
    target.processBlock(audio, midi);
    Probe probe(target);
    bank.at("mix")->addListener(&probe);
    target.setStateInformation(data.getData(), int(data.getSize()));
    bank.at("mix")->removeListener(&probe);
    check(probe.callbacks > 0 && probe.error < 1.e-6f, "audio observed a partial restore");
    target.reset();
    std::fill_n(audio.getWritePointer(0), 193, .125f);
    std::fill_n(audio.getWritePointer(1), 193, -.25f);
    target.processBlock(audio, midi);
    for (int c = 0; c < 2; ++c) {
        const auto level = c == 0 ? .125f : -.25f;
        const auto scaled = level * std::pow(10.f, -.6f);
        check(std::abs(audio.getSample(c, 192) - scaled) < 1.e-6f, "post-restore gain");
        check(std::abs(target.peaks[c] - std::abs(level)) < 1.e-6f &&
              std::abs(target.peaks[c + 2] - std::abs(scaled)) < 1.e-6f, "meter values");
    }
    target.releaseResources();
    std::cout << "PASS adapter audio during state commit, restored -12 dB gain, four meter peaks\n";
}

// A DC measurement input lets us read the tremolo envelope directly. Count
// falling half-level crossings well after the clock and gain ramps settle.
inline void checkTempo() {
    Clock clock;
    mc::Processor proc;
    const auto bank = inspect(proc);
    proc.setPlayHead(&clock);
    proc.prepareToPlay(48000, 193);
    set(bank, "tempo", 90);
    set(bank, "host", 1);
    set(bank, "mix", 100);
    set(bank, "s1.family", 3);
    set(bank, "s1.tremolo.depth", 100);
    set(bank, "s1.tremolo.mix", 100);
    set(bank, "s1.tremolo.sync", 1);
    set(bank, "s1.tremolo.division", 4); // eighth note
    auto verify = [&](float bpm, float expectedHz) {
        constexpr int count = 2 * 48000;
        float last = 0;
        int previous = -1, intervals = 0;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> audio(2, 193);
        for (int first = 0; first < count; first += 193) {
            for (int c = 0; c < 2; ++c)
                std::fill_n(audio.getWritePointer(c), 193, .25f);
            proc.processBlock(audio, midi);
            for (int i = 0; i < 193; ++i) {
                const float v = audio.getSample(0, i);
                if (first + i > 12000 && last > .125f && v <= .125f) {
                    if (previous != -1) {
                        ++intervals;
                        check(std::abs((first + i - previous) - 48000.f / expectedHz) <= 3,
                              "wrong LFO period at " + std::to_string(bpm) + " BPM");
                    }
                    previous = first + i;
                }
                last = v;
            }
        }
        check(intervals >= 2, "could not measure LFO rate");
        check(std::abs(proc.snapshot().bpm - bpm) < .001f, "wrong clock source");
    };
    verify(120, 4);
    clock.bpm = 150;
    verify(150, 5);
    clock.available = false;
    verify(90, 3);
    clock.available = true;
    set(bank, "host", 0);
    verify(90, 3);
    set(bank, "s1.tremolo.sync", 0);
    set(bank, "s1.tremolo.rate", 7);
    verify(90, 7);
    proc.setPlayHead(nullptr);
    proc.releaseResources();
    std::cout << "PASS adapter measured LFO rates 4/5/3/3/7 Hz (host, tempo change, missing host, manual, free)\n";
}

inline void checkLayouts() {
    mc::Processor proc;
    const auto bank = inspect(proc);
    juce::MidiBuffer midi;
    auto layout = proc.getBusesLayout();
    check(layout.inputBuses.size() == 1 && layout.outputBuses.size() == 1, "unexpected buses");
    layout.inputBuses.set(0, juce::AudioChannelSet::create5point1());
    layout.outputBuses.set(0, juce::AudioChannelSet::create5point1());
    check(!proc.checkBusesLayoutSupported(layout), "accepted unsupported surround layout");
    for (int channels : {1, 2}) {
        auto config = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.inputBuses.set(0, config);
        layout.outputBuses.set(0, config);
        check(proc.setBusesLayout(layout), "mono/stereo configuration refused");
        proc.prepareToPlay(44100, 257);
        juce::AudioBuffer<float> empty(channels, 0);
        proc.processBlock(empty, midi);
        set(bank, "bypass", 0);
        set(bank, "mix", 100);
        proc.reset();
        double error = 0;
        for (int block = 0; block < 64; ++block) {
            int n = block % 2 ? 257 : 1;
            juce::AudioBuffer<float> audio(channels, n);
            for (int c = 0; c < channels; ++c)
                std::fill_n(audio.getWritePointer(c), n, c == 0 ? .125f : -.25f);
            proc.processBlock(audio, midi);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i)
                    error += std::abs(audio.getSample(c, i) - (c == 0 ? .125f : -.25f));
        }
        check(std::isfinite(error) && error > 1, "invalid mono/stereo render");
        proc.releaseResources();
    }
    std::cout << "PASS adapter mono/stereo processing, surround rejected, blocks 0/1/257\n";
}
} // namespace mc_adapter_check

inline void checkAdapter() {
    mc_adapter_check::checkState();
    mc_adapter_check::checkRestoreBoundary();
    mc_adapter_check::checkTempo();
    mc_adapter_check::checkLayouts();
}
