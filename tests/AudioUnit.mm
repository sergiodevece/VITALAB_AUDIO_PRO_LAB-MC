// Host for the uninstalled LAB-MC AUv2. AudioComponentRegister is process-local.
// The --factory test intentionally checks only loading and selector lookup.
#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>
#include "Probe.h"
#include <atomic>
#include <cstring>
#include <map>
#include <set>

namespace {
using probe::check;
constexpr auto global = kAudioUnitScope_Global;
constexpr AudioComponentDescription description{
    'aufx', 'LmCo', 'VtLb', kAudioComponentFlag_SandboxSafe, 0};
AudioComponentFactoryFunction makeUnit{};
std::atomic<int> calls{};

void ok(OSStatus value, const char* action) {
    if (value != noErr)
        throw std::runtime_error(std::string(action) + " OSStatus " + std::to_string(value));
}

AudioComponentPlugInInterface* countedFactory(const AudioComponentDescription* desc) {
    ++calls;
    return makeUnit(desc);
}

void load(NSString* path) {
    check([path.lastPathComponent isEqual:@"LAB-MC MULTICOLOUR.component"], "invalid AU bundle path");
    // Keep the module resident until process exit because the registered
    // factory function must stay valid for the lifetime of the registration.
    static const auto bundle = CFBundleCreate(nullptr,
        (__bridge CFURLRef)[NSURL fileURLWithPath:path isDirectory:YES]);
    check(bundle, "CFBundleCreate");
    NSDictionary* info = (__bridge NSDictionary*)CFBundleGetInfoDictionary(bundle);
    NSArray* units = info[@"AudioComponents"];
    check([info[@"CFBundleIdentifier"] isEqual:@"org.vitalab.audiopro.labmc"] &&
          [info[@"CFBundleShortVersionString"] isEqual:@"0.1.0"] && units.count == 1, "wrong AU identity");
    NSDictionary* entry = units.firstObject;
    check([entry[@"name"] isEqual:@"VITALAB Audio Pro: LAB-MC MULTICOLOUR"] &&
          [entry[@"type"] isEqual:@"aufx"] && [entry[@"subtype"] isEqual:@"LmCo"] &&
          [entry[@"manufacturer"] isEqual:@"VtLb"] && [entry[@"version"] intValue] == 256 &&
          [entry[@"sandboxSafe"] boolValue] && [entry[@"factoryFunction"] isEqual:@"LAB_MC_MULTICOLOURAUFactory"],
          "unexpected AU description");
    check(CFBundleLoadExecutable(bundle), "cannot load AU executable");
    makeUnit = reinterpret_cast<AudioComponentFactoryFunction>(
        CFBundleGetFunctionPointerForName(bundle, (__bridge CFStringRef)entry[@"factoryFunction"]));
    check(makeUnit != nullptr, "missing AU factory symbol");
    std::cout << "AUv2 aufx LmCo VtLb v0.1.0 " << [entry[@"factoryFunction"] UTF8String] << std::endl;
}

int inspectFactory() {
    // Opening requires a genuine instance handle, and Close requires Open.
    // An unregistered, unopened table therefore remains owned by this short-lived process.
    static auto* const table = makeUnit(&description);
    check(table && table->Open && table->Close && table->Lookup && !table->reserved,
          "invalid AU dispatch table");
    constexpr SInt16 selectors[]{
        kAudioUnitInitializeSelect, kAudioUnitUninitializeSelect, kAudioUnitGetPropertyInfoSelect,
        kAudioUnitGetPropertySelect, kAudioUnitSetPropertySelect, kAudioUnitGetParameterSelect,
        kAudioUnitSetParameterSelect, kAudioUnitResetSelect, kAudioUnitRenderSelect};
    for (auto id : selectors)
        check(table->Lookup(id) != nullptr, "missing AU selector " + std::to_string(id));
    std::cout << "PASS factory and " << std::size(selectors)
              << " selectors. No registration, instantiation or audio render in this test.\n";
    return 0;
}

struct AudioSource {
    std::array<std::vector<float>, 2> data;
    double hz{}, clock{}, hostBpm{120}, beatPosition{};
    UInt32 frames{};
    bool delivered{};
    static OSStatus read(void* user, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                         UInt32 bus, UInt32 n, AudioBufferList* list) {
        auto& self = *static_cast<AudioSource*>(user);
        if (bus != 0 || !list || list->mNumberBuffers != 2 || n != self.frames) return kAudio_ParamError;
        const auto size = static_cast<UInt32>(n * sizeof(float));
        for (int c = 0; c < 2; ++c) {
            auto& out = list->mBuffers[c];
            if (out.mNumberChannels != 1) return kAudio_ParamError;
            if (!out.mData) out.mData = self.data[c].data();
            else {
                if (out.mDataByteSize < size) return kAudio_ParamError;
                std::memmove(out.mData, self.data[c].data(), size);
            }
            out.mDataByteSize = size;
        }
        self.delivered = true;
        return noErr;
    }
    static OSStatus beat(void* user, Float64* ppq, Float64* bpm) {
        const auto& self = *static_cast<AudioSource*>(user);
        if (ppq) *ppq = self.beatPosition;
        if (bpm) *bpm = self.hostBpm;
        return noErr;
    }
};

struct Owner {
    AudioUnit unit{};
    bool initialized{};
    ~Owner() {
        if (initialized) AudioUnitUninitialize(unit);
        if (unit) AudioComponentInstanceDispose(unit);
    }
};

class Instance {
    AudioSource source;
    Owner owner;
    struct Parameter { AudioUnitParameterID key; float lo, range; bool automatable; };
    std::map<std::string, Parameter> parameters;

    template <class T>
    T property(AudioUnitPropertyID key, AudioUnitElement element = 0) {
        T value{};
        UInt32 bytes = sizeof(value);
        ok(AudioUnitGetProperty(owner.unit, key, global, element, &value, &bytes), "read AU property");
        check(bytes == sizeof(value), "unexpected AU property size");
        return value;
    }
    void inspect() {
        UInt32 bytes{};
        constexpr auto key = kAudioUnitProperty_ParameterList;
        ok(AudioUnitGetPropertyInfo(owner.unit, key, global, 0, &bytes, nullptr), "parameter list size");
        check(bytes > 0 && bytes % sizeof(AudioUnitParameterID) == 0, "invalid AU parameter count");
        std::vector<AudioUnitParameterID> ids(bytes / sizeof(AudioUnitParameterID));
        ok(AudioUnitGetProperty(owner.unit, key, global, 0, ids.data(), &bytes), "parameter list");
        std::set<AudioUnitParameterID> seen;
        for (auto id : ids) {
            check(seen.insert(id).second, "duplicate AU parameter ID");
            auto p = property<AudioUnitParameterInfo>(kAudioUnitProperty_ParameterInfo, id);
            std::string name(p.name);
            if ((p.flags & kAudioUnitParameterFlag_HasCFNameString) && p.cfNameString) {
                name = [(__bridge NSString*)p.cfNameString UTF8String];
                if (p.flags & kAudioUnitParameterFlag_CFNameRelease) CFRelease(p.cfNameString);
            }
            Parameter par{id, p.minValue, p.maxValue - p.minValue,
                          (p.flags & kAudioUnitParameterFlag_IsWritable) != 0 &&
                          (p.flags & kAudioUnitParameterFlag_NonRealTime) == 0};
            check(par.range > 0 && !name.empty() && parameters.emplace(name, par).second,
                  "invalid or repeated AU parameter " + name);
        }
    }
    Parameter param(const char* label) const {
        const auto it = parameters.find(label);
        check(it != parameters.end(), std::string("missing AU parameter: ") + label);
        return it->second;
    }
public:
    Instance(AudioComponent component, int rate, int block) {
        const int before = calls.load();
        ok(AudioComponentInstanceNew(component, &owner.unit), "AudioComponentInstanceNew");
        check(owner.unit && calls.load() > before, "did not use the requested AU factory");
        source.hz = rate;
        for (auto& channel : source.data) channel.resize(block);
        UInt32 limit = static_cast<UInt32>(block);
        ok(AudioUnitSetProperty(owner.unit, kAudioUnitProperty_MaximumFramesPerSlice, global,
                                0, &limit, sizeof(limit)), "maximum frames");
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate = rate;
        fmt.mFormatID = kAudioFormatLinearPCM;
        fmt.mFormatFlags = AudioFormatFlags(kAudioFormatFlagsNativeFloatPacked) |
                           AudioFormatFlags(kAudioFormatFlagIsNonInterleaved);
        fmt.mFramesPerPacket = 1;
        fmt.mChannelsPerFrame = 2;
        fmt.mBitsPerChannel = 32;
        fmt.mBytesPerFrame = fmt.mBytesPerPacket = sizeof(float);
        for (auto scope : {kAudioUnitScope_Input, kAudioUnitScope_Output})
            ok(AudioUnitSetProperty(owner.unit, kAudioUnitProperty_StreamFormat, scope,
                                    0, &fmt, sizeof(fmt)), "stream format");
        AURenderCallbackStruct pull{AudioSource::read, &source};
        ok(AudioUnitSetProperty(owner.unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
                                0, &pull, sizeof(pull)), "input callback");
        HostCallbackInfo timing{};
        timing.hostUserData = &source;
        timing.beatAndTempoProc = AudioSource::beat;
        ok(AudioUnitSetProperty(owner.unit, kAudioUnitProperty_HostCallbacks, global,
                                0, &timing, sizeof(timing)), "host callbacks");
        ok(AudioUnitInitialize(owner.unit), "AudioUnitInitialize");
        owner.initialized = true;
        inspect();
    }
    size_t count() const { return parameters.size(); }
    void setTempo(double bpm) { source.hostBpm = bpm; }
    void set(const char* label, float value) {
        const auto p = param(label);
        check(p.automatable, std::string("not automatable: ") + label);
        ok(AudioUnitSetParameter(owner.unit, p.key, global, 0, p.lo + value * p.range, 0), "set AU parameter");
    }
    float get(const char* label) {
        const auto p = param(label);
        float value{};
        ok(AudioUnitGetParameter(owner.unit, p.key, global, 0, &value), "get AU parameter");
        return (value - p.lo) / p.range;
    }
    void render(float* l, float* r, int n) {
        check(n > 0 && static_cast<size_t>(n) <= source.data[0].size(), "invalid render size");
        std::copy_n(l, n, source.data[0].begin());
        std::copy_n(r, n, source.data[1].begin());
        source.frames = static_cast<UInt32>(n);
        source.delivered = false;
        struct StereoList { UInt32 count; AudioBuffer data[2]; };
        static_assert(offsetof(StereoList, data) == offsetof(AudioBufferList, mBuffers));
        const auto bytes = static_cast<UInt32>(n * sizeof(float));
        StereoList list{2, {{1, bytes, l}, {1, bytes, r}}};
        AudioTimeStamp time{};
        time.mSampleTime = source.clock;
        time.mFlags = kAudioTimeStampSampleTimeValid;
        AudioUnitRenderActionFlags flags{};
        ok(AudioUnitRender(owner.unit, &flags, &time, 0, source.frames,
                           reinterpret_cast<AudioBufferList*>(&list)), "AudioUnitRender");
        check(source.delivered && list.count == 2 && list.data[0].mData == l && list.data[1].mData == r &&
              list.data[0].mDataByteSize == bytes && list.data[1].mDataByteSize == bytes,
              "invalid AU data flow");
        source.clock += n;
        source.beatPosition += n * source.hostBpm / (60.0 * source.hz);
    }
    probe::State save() {
        auto state = property<CFPropertyListRef>(kAudioUnitProperty_ClassInfo);
        check(state, "empty ClassInfo");
        auto data = CFPropertyListCreateData(nullptr, state, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
        CFRelease(state);
        check(data, "ClassInfo serialization");
        const auto* start = CFDataGetBytePtr(data);
        probe::State bytes(start, start + CFDataGetLength(data));
        CFRelease(data);
        return bytes;
    }
    void restore(const probe::State& bytes) {
        auto data = CFDataCreate(nullptr, bytes.data(), bytes.size());
        check(data, "state data");
        auto state = CFPropertyListCreateWithData(nullptr, data, kCFPropertyListImmutable, nullptr, nullptr);
        CFRelease(data);
        check(state, "ClassInfo decode");
        const auto result = AudioUnitSetProperty(owner.unit, kAudioUnitProperty_ClassInfo, global,
                                                0, &state, sizeof(state));
        CFRelease(state);
        ok(result, "ClassInfo restore");
    }
};
} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        try {
            const bool factory = argc == 3 && std::string(argv[2]) == "--factory";
            check(argc == 2 || factory, "Usage: MCAUProbe /path/to/LAB-MC MULTICOLOUR.component [--factory]");
            load([NSString stringWithUTF8String:argv[1]]);
            if (factory) return inspectFactory();
            const auto component = AudioComponentRegister(&description,
                CFSTR("VITALAB Audio Pro: LAB-MC MULTICOLOUR"), 256, countedFactory);
            if (!component) {
                std::cerr << "BLOCKED AudioComponentRegister returned null. No AU instantiation or render.\n";
                return 77;
            }
            const int result = probe::run([&](int hz, int block) {
                return std::make_unique<Instance>(component, hz, block);
            });
            std::cout << "AU factory calls " << calls.load() << std::endl;
            return result;
        } catch (const std::exception& e) {
            std::cerr << "FAIL " << e.what() << '\n';
            return 1;
        }
    }
}
