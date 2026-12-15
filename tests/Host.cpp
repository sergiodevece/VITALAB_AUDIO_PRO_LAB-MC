// VST3 test host. Load only the requested bundle, with no system scan, editor
// creation, hardware I/O or dependency on the plug-in's own processor classes.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Probe.h"
#include <map>
#include <set>

namespace {
using probe::check;
struct Transport final : juce::AudioPlayHead {
    std::int64_t sample{};
    double hz{}, bpm{120}, ppq{};
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(true);
        info.setTimeInSamples(sample);
        info.setTimeInSeconds(sample / hz);
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        return info;
    }
};

class Instance {
    Transport transport;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::map<std::string, juce::AudioProcessorParameter*> parameters;
    juce::MidiBuffer midi;

    juce::AudioProcessorParameter& param(const char* label) {
        const auto it = parameters.find(label);
        check(it != parameters.end(), std::string("missing VST3 parameter: ") + label);
        return *it->second;
    }
public:
    Instance(juce::VST3PluginFormat& vst, const juce::PluginDescription& desc, int hz, int block) {
        juce::String error;
        instance = vst.createInstanceFromDescription(desc, hz, block, error);
        check(instance != nullptr, "VST3 instantiation: " + error.toStdString());
        transport.hz = hz;
        instance->setPlayHead(&transport);
        instance->setNonRealtime(true);
        instance->prepareToPlay(hz, block);
        check(instance->getTotalNumInputChannels() == 2 && instance->getTotalNumOutputChannels() == 2,
              "expected 2-in / 2-out stereo effect");
        check(instance->hasEditor(), "missing VST3 editor");
        std::set<std::string> ids;
        for (auto* p : instance->getParameters()) {
            const auto label = p->getName(256).toStdString();
            const auto id = instance->getHostedParameter(p->getParameterIndex())->getParameterID().toStdString();
            check(!id.empty() && ids.insert(id).second, "invalid or repeated ID " + id);
            check(!label.empty() && parameters.emplace(label, p).second, "missing or repeated name " + label);
        }
        check(instance->getBypassParameter() == &param("Bypass"), "VST3 bypass flag missing");
    }
    ~Instance() { instance->releaseResources(); }
    size_t count() const { return parameters.size(); }
    void set(const char* label, float value) {
        auto& p = param(label);
        check(p.isAutomatable(), std::string("not automatable: ") + label);
        p.beginChangeGesture();
        p.setValueNotifyingHost(value);
        p.endChangeGesture();
    }
    float get(const char* label) { return param(label).getValue(); }
    void setTempo(double bpm) { transport.bpm = bpm; }
    void render(float* l, float* r, int frames) {
        float* channels[]{l, r};
        juce::AudioBuffer<float> audio(channels, 2, frames);
        instance->processBlock(audio, midi);
        transport.sample += frames;
        transport.ppq += frames * transport.bpm / (60.0 * transport.hz);
        midi.clear();
    }
    probe::State save() {
        juce::MemoryBlock state;
        instance->getStateInformation(state);
        check(state.getSize() > 0, "missing VST3 state");
        const auto* begin = static_cast<const std::uint8_t*>(state.getData());
        return {begin, begin + state.getSize()};
    }
    void restore(const probe::State& bytes) {
        instance->setStateInformation(bytes.data(), static_cast<int>(bytes.size()));
    }
};
} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Usage: MCHost /path/to/LAB-MC MULTICOLOUR.vst3");
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(file.isDirectory() && file.getFileName() == "LAB-MC MULTICOLOUR.vst3", "invalid LAB-MC VST3 path");
        juce::ScopedJuceInitialiser_GUI gui;
        juce::VST3PluginFormat vst;
        juce::OwnedArray<juce::PluginDescription> desc;
        vst.findAllTypesForFile(desc, file.getFullPathName());
        check(desc.size() == 1, "unexpected VST3 class count " + std::to_string(desc.size()));
        const auto& d = *desc[0];
        std::cout << d.pluginFormatName << " " << d.name << " by " << d.manufacturerName
                  << " v" << d.version << " " << d.category << " ID=" << d.uniqueId << std::endl;
        check(d.name == "LAB-MC MULTICOLOUR" && d.manufacturerName == "VITALAB Audio Pro" &&
              !d.isInstrument && d.pluginFormatName == "VST3" && d.version == "0.1.0",
              "unexpected VST3 identity");
        return probe::run([&](int hz, int block) { return std::make_unique<Instance>(vst, d, hz, block); });
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
