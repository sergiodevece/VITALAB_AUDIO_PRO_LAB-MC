#include "Processor.h"
#include <map>
#include <sstream>

namespace mc {
using namespace juce;
static_assert(std::atomic<float>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free);
Processor::Processor():AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo(),true)
                                                     .withOutput("Out",AudioChannelSet::stereo(),true)) {
    AudioProcessorParameterGroup* group=nullptr;
    auto add=[&](Param* p) {
        if(group) group->addChild(std::unique_ptr<Param>(p));
        else addParameter(p);
        all.push_back(p);
        return p;
    };
    auto number=[&](String id,String label,const Spec& s) {
        const auto attr=AudioParameterFloatAttributes().withLabel(String::fromUTF8(s.unit));
        return add(new AudioParameterFloat({id,1},label,{s.lo,s.hi,s.step,s.skew},s.def,attr));
    };
    mix=number("mix","Global Mix",{"","",0,100,75,"%"});
    trim=number("trim","Output Trim",{"","",-24,24,0,"dB"});
    width=number("width","Stereo Width",{"","",0,200,100,"%"});
    balance=number("balance","Path B Blend",{"","",0,100,30,"%"});
    tempo=number("tempo","Manual Tempo",{"","",30,300,120,"BPM",Mod,.01f});
    host=add(new AudioParameterBool({"host",1},"Host Sync",true));
    parallel=add(new AudioParameterChoice({"parallel",1},"Routing",{"Series","Parallel"},0));
    high=add(new AudioParameterChoice({"high",1},"Quality",{"Linear","Cubic"},1));
    bypass=add(new AudioParameterBool({"bypass",1},"Bypass",false));
    auto orderAttrs=AudioParameterFloatAttributes().withAutomatable(false).withStringFromValueFunction([](int v,int) {
        StringArray seq;
        for(int i:decode(v)) seq.add(String(i+1));
        return seq.joinIntoString(" ");
    });
    order=add(new AudioParameterFloat({"order",1},"Layer Order",{0,40319,1},0,orderAttrs));
    for(int s=0;s<8;++s) {
        auto& b=banks[s];
        const String prefix="s"+String(s+1)+".", label="0"+String(s+1)+" ";
        auto layer=std::make_unique<AudioProcessorParameterGroup>("layer"+String(s+1),"Layer "+label.trim(), " / ");
        group=layer.get();
        b.active=add(new AudioParameterBool({prefix+"active",1},label+"Active",s==0));
        b.branch=add(new AudioParameterChoice({prefix+"branch",1},label+"Path",{"A","B"},s>=4));
        b.family=add(new AudioParameterChoice({prefix+"family",1},label+"Effect",StringArray(names,8),s));
        for(int f=0;f<8;++f) {
            auto family=std::make_unique<AudioProcessorParameterGroup>(prefix+ids[f],label+names[f]," / ");
            group=family.get();
            for(int j=0;j<16;++j) {
                const auto& spec=specs[f][j];
                if (!spec.id) continue;
                const auto id=prefix+ids[f]+"."+spec.id, title=label+names[f]+" "+spec.name;
                auto& p=b.controls[f][j];
                if(spec.labels) p=add(new AudioParameterChoice({id,1},title,StringArray::fromTokens(spec.labels,"|",""),int(spec.def)));
                else if(spec.step==1) p=add(new AudioParameterInt({id,1},title,int(spec.lo),int(spec.hi),int(spec.def)));
                else p=number(id,title,spec);
            }
            layer->addChild(std::move(family));
        }
        group=nullptr;
        addParameterGroup(std::move(layer));
    }
    current=snapshot();
}
bool Processor::isBusesLayoutSupported(const BusesLayout& layout) const {
    auto in=layout.getMainInputChannelSet();
    return in==layout.getMainOutputChannelSet() && (in==AudioChannelSet::mono() || in==AudioChannelSet::stereo());
}
void Processor::prepareToPlay(double rate,int) {
    engine.prepare(rate);
    hostTempo.store(0);
    ready.store(true);
}
void Processor::releaseResources() { ready.store(false); reset(); }
void Processor::reset() {
    engine.reset();
    for(auto& peak:peaks) peak.store(0);
}
Settings Processor::snapshot() const noexcept {
    Settings r;
    r.mix=read(mix); r.trim=read(trim); r.width=read(width); r.balance=read(balance);
    r.bypass=read(bypass)>.5f; r.parallel=read(parallel)>.5f; r.high=read(high)>.5f;
    const auto bpm=hostTempo.load(std::memory_order_relaxed);
    r.bpm=(read(host)>.5f && bpm>0) ? bpm : read(tempo);
    r.order=decode(int(read(order)));
    for(int i=0;i<8;++i) {
        const auto& bank=banks[i];
        auto& slot=r.slots[i];
        slot.family=int(read(bank.family)); slot.active=read(bank.active)>.5f; slot.branchB=read(bank.branch)>.5f;
        const auto& controls=bank.controls[slot.family];
        for(int j=0;j<16;++j) if(auto* p=controls[j]) slot.p[j]=read(p);
    }
    return r;
}
double Processor::getTailLengthSeconds() const {
    // Estimate a -60 dB decay. Feedback filters and host bounce limits vary.
    const auto s=snapshot();
    double length=.1;
    for(const auto& l:s.slots) if(l.active) {
        if(l.family==5) {
            double time=l.p[14]>.5f?std::min(4.0,60.*beats(int(l.p[15]))/s.bpm):l.p[0]*.001;
            length+=(time+.04)*(1+std::log(.001)/std::log(std::max(.001,std::abs(l.p[1])*.01)));
        } else length+=1.;
    }
    return length;
}
void Processor::processBlock(AudioBuffer<float>& audio,MidiBuffer&) {
    ScopedNoDenormals denormals;
    const auto frames=audio.getNumSamples(), channels=audio.getNumChannels();
    if(!channels || !frames) return;
    float bpm=0;
    if(auto* ph=getPlayHead()) if(auto pos=ph->getPosition()) if(auto v=pos->getBpm())
        if(std::isfinite(*v) && *v>0) bpm=float(std::clamp(*v,1.,999.));
    hostTempo.store(bpm,std::memory_order_relaxed);
    // A restore may run on another thread. Never spin or wait in the callback.
    const unsigned before=restoreEpoch.load();
    if(!(before&1)) {
        const auto s=snapshot();
        if(before==restoreEpoch.load()) current=s;
    }
    auto meter=[&](int offset) {
        for(int i=0;i<2;++i) {
            auto& peak=peaks[offset+i];
            const float m=audio.getMagnitude(std::min(i,channels-1),0,frames);
            if(std::isfinite(m) && m>peak.load(std::memory_order_relaxed)) peak.store(m,std::memory_order_relaxed);
        }
    };
    meter(0);
    engine.process(audio.getWritePointer(0),channels>1?audio.getWritePointer(1):nullptr,frames,current);
    meter(2);
}
void Processor::getStateInformation(MemoryBlock& dest) {
    XmlElement xml("LABMC");
    xml.setAttribute("schema",1);
    xml.setAttribute("selected",selected.load());
    xml.setAttribute("folded",int(folded.load()));
    xml.setAttribute("advanced",int(advanced.load()));
    xml.setAttribute("w",editorWidth.load()); xml.setAttribute("h",editorHeight.load());
    for(auto* p:all) {
        auto* e=xml.createNewChildElement("p");
        e->setAttribute("id",p->getParameterID());
        e->setAttribute("v",double(p->getValue()));
    }
    copyXmlToBinary(xml,dest);
}
void Processor::setStateInformation(const void* data,int bytes) {
    if(!data || bytes<9 || bytes>1048576) return;
    auto xml=getXmlFromBinary(data,bytes);
    if(!xml || !xml->hasTagName("LABMC") || xml->getIntAttribute("schema")!=1) return;
    std::map<String,float> values;
    for(auto* e:xml->getChildIterator()) {
        auto str=e->getStringAttribute("v");
        auto text=str.toStdString();
        float value{};
        std::istringstream stream(text);
        stream.imbue(std::locale::classic());
        stream>>value;
        if(!e->hasTagName("p") || stream.fail() || !stream.eof() || !std::isfinite(value)
           || value<0 || value>1 || !values.emplace(e->getStringAttribute("id"),value).second) return;
    }
    if(values.size()!=all.size()) return;
    for(auto* p:all) if(!values.contains(p->getParameterID())) return;
    restoreEpoch.fetch_add(1);
    for(auto* p:all) {
        const auto v=values.at(p->getParameterID());
        if(v!=p->getValue()) p->setValueNotifyingHost(v);
    }
    selected.store(std::clamp(xml->getIntAttribute("selected"),0,7));
    folded.store(xml->getBoolAttribute("folded")); advanced.store(xml->getBoolAttribute("advanced",true));
    editorWidth.store(std::clamp(xml->getIntAttribute("w",1440),960,1920));
    editorHeight.store(std::clamp(xml->getIntAttribute("h",900),650,1200));
    restoreEpoch.fetch_add(1);
}
} // namespace mc
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new mc::Processor; }
