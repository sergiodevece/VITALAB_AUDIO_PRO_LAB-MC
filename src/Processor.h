#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"
#include "Params.h"
#include <atomic>

namespace mc {
using Param=juce::RangedAudioParameter;
inline float read(const Param* p) noexcept {
    const auto v=p->getValue();
    return p->convertFrom0to1(std::isfinite(v) ? std::clamp(v,0.f,1.f) : p->getDefaultValue());
}
struct Bank {
    Param *family{}, *active{}, *branch{};
    std::array<std::array<Param*,16>,8> controls{};
};

class Processor final:public juce::AudioProcessor {
public:
    Processor();
    const juce::String getName() const override { return "LAB-MC MULTICOLOUR"; }
    void prepareToPlay(double,int) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    Settings snapshot() const noexcept;

    Param *mix{}, *trim{}, *width{}, *balance{}, *tempo{}, *host{}, *parallel{}, *high{}, *bypass{}, *order{};
    std::array<Bank,8> banks{};
    std::atomic<int> selected{0}, editorWidth{1440}, editorHeight{900};
    std::atomic<bool> folded{false}, advanced{true}, ready{false};
    std::atomic<float> hostTempo{0};
    std::array<std::atomic<float>,4> peaks{};
private:
    Engine engine;
    std::atomic<unsigned> restoreEpoch{};
    Settings current;
    std::vector<Param*> all;
};
}
