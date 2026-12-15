#include "Adapter.h"
#include "Widgets.h"
#include <iostream>

namespace {
using namespace juce;
using mc_adapter_check::check;
void syncUI() {
    for(int i=0;i<7;++i) { Thread::sleep(10); Timer::callPendingTimersSynchronously(); }
}
MouseEvent pointer(Component& c,float x,float y) {
    auto t=Time::getCurrentTime();
    return {Desktop::getInstance().getMainMouseSource(),{x,y},ModifierKeys::leftButtonModifier,
        0,0,0,0,0,&c,&c,t,{20,40},t,1,false};
}
void checkUI(File folder) {
    mc::Processor p;
    mc_adapter_check::Clock clock;
    p.setPlayHead(&clock);
    p.prepareToPlay(48000,256);
    AudioBuffer<float> signal(2,256);
    MidiBuffer midi;
    for(int k=0;k<8;++k) {
        signal.clear();signal.setSample(0,0,.52f);signal.setSample(1,1,-.38f);
        p.processBlock(signal,midi);
    }
    p.editorWidth=1070;p.editorHeight=718;
    std::unique_ptr<AudioProcessorEditor> editor(p.createEditor());
    auto& e=*editor;
    int expectedW=1070,expectedH=718;
    if(auto* d=Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        expectedW=jlimit(960,1070,int(d->userBounds.getWidth())-32);
        expectedH=jlimit(650,718,int(d->userBounds.getHeight())-100);
    }
    check(e.getWidth()==expectedW && e.getHeight()==expectedH,"editor size recall");
    auto find=[&](String id)->Component& {
        auto* c=e.findChildWithID(id);
        check(c && c->isVisible(),"missing control "+id.toStdString());
        return *c;
    };
    auto press=[&](String id) {
        auto& b=dynamic_cast<Button&>(find(id));
        check(b.isEnabled(),"disabled "+id.toStdString());
        b.onClick();syncUI();
    };
    auto checkBounds=[&] {
        for(auto* c:e.getChildren()) if(c->isVisible() && c->getComponentID().isNotEmpty()) {
            const auto key=c->getComponentID().toStdString();
            check(e.getLocalBounds().contains(c->getBounds()) && c->getWidth()>=18 && c->getHeight()>=18,"bounds "+key);
            for(auto* b:e.getChildren()) if(b!=c && b->isVisible() && b->getComponentID().isNotEmpty())
                check(!b->getBounds().intersects(c->getBounds()),"overlap "+key+" and "+b->getComponentID().toStdString());
        }
    };
    auto capture=[&](String name) {
        checkBounds();
        if(folder==File()) return;
        check(folder.createDirectory().wasOk(),"capture directory");
        auto img=e.createComponentSnapshot(e.getLocalBounds());
        check(img.isValid() && img.getWidth()==e.getWidth(),"snapshot size");
        auto f=folder.getChildFile(name+".png");
        FileOutputStream out(f);
        check(out.openedOk() && out.setPosition(0) && out.truncate().wasOk() && PNGImageFormat().writeImageToStream(img,out),"PNG");
        out.flush();
        std::cout<<"CAPTURE "<<name<<" "<<img.getWidth()<<"x"<<img.getHeight()<<"\n";
    };
    e.setSize(1440,900);
    syncUI();
    capture("Startup");
    mc::ui::setValue(p.parallel,1);
    for(auto& b:p.banks) mc::ui::setValue(b.active,1);
    for(int k=0;k<95;++k) {
        signal.clear();signal.setSample(0,0,.56f);signal.setSample(1,1,-.38f);
        p.processBlock(signal,midi);
    }
    syncUI();
    capture("LAB-MC");
    press("path01");check(p.snapshot().slots[0].branchB,"path");
    press("path01");
    press("power01");check(!p.snapshot().slots[0].active,"power");
    press("power01");
    press("down");check(p.snapshot().order[0]==1,"down");
    press("up");check(p.snapshot().order[0]==0,"up");
    press("node04");check(p.selected==3,"node");
    press("prev");check(p.selected==2,"prev");
    press("next");check(p.selected==3,"next");
    press("row01");check(p.selected==0,"row");
    press("bypass");check(p.snapshot().bypass,"bypass");
    press("bypass");press("high");check(!p.snapshot().high,"quality");
    press("host");check(mc::read(p.host)==0,"host");
    press("advanced");check(!p.advanced,"fold advanced");
    press("advanced");press("hide");check(p.folded,"hide");
    press("flow");check(!p.folded,"show");
    auto exercise=[&](String id,mc::Param* expected) {
        auto& knob=dynamic_cast<mc::ui::Dial&>(find(id));
        check(knob.p==expected,"incorrectly assigned "+id.toStdString());
        const auto initial=knob.p->getValue();
        if(!knob.isEnabled()) return;
        if(!dynamic_cast<AudioParameterChoice*>(knob.p)) {
            auto a=pointer(knob,20,40);
            knob.mouseDown(a);
            knob.mouseDrag(pointer(knob,20,initial>.5f?110:-30));
            knob.mouseUp(a);
            check(std::abs(knob.p->getValue()-initial)>.04f,"drag "+id.toStdString());
            knob.mouseDoubleClick(a);
            check(std::abs(knob.p->getValue()-knob.p->getDefaultValue())<.0001f,"reset "+id.toStdString());
        } else {
            knob.keyPressed(KeyPress(initial>.5f?KeyPress::downKey:KeyPress::upKey));
            check(knob.p->getValue()!=initial,"choice "+id.toStdString());
            mc::ui::setValue(knob.p,knob.p->convertFrom0to1(initial));
        }
    };
    exercise("mix",p.mix); exercise("trim",p.trim); exercise("width",p.width);exercise("balance",p.balance);exercise("tempo",p.tempo);
    int total=0;
    for(int f=0;f<8;++f) {
        p.selected=f;syncUI();
        for(int i=0;i<16;++i) if(auto* param=p.banks[f].controls[f][i]) {
            exercise("param"+String(i),param);++total;
        }
        checkBounds();
    }
    p.selected=5;
    mc::ui::setValue(p.banks[5].controls[5][14],1);
    e.setSize(960,650);syncUI();
    capture("Compact");
    press("flow");capture("Compact-Flow");
    press("node01");capture("Compact-Chorus");
    press("flow");press("node01");find("param0");
    for(int i=0;i<8;++i) {
        p.selected=i;
        for(int j=0;j<8;++j) mc::ui::setValue(p.banks[j].branch,float(j<i));
        e.setSize(1240+i,650);
        checkBounds();
        e.setSize(960+i,650);
        checkBounds();
    }
    p.selected=0;
    for(int i=0;i<8;++i) mc::ui::setValue(p.banks[i].branch,1);
    e.setSize(1240,650);syncUI();
    capture("Eight-on-B");
    mc::ui::setValue(p.parallel,0);
    e.setSize(1280,800);syncUI();
    capture("Series");
    e.setSize(1920,1200);syncUI();checkBounds();
    std::cout<<"PASS UI "<<total<<" effect controls, mix, width, trim, tempo, balance, power, bypass, host, routing, order, quality, selection, fold, bounds and overlap\n";
    p.setPlayHead(nullptr);
}
}
int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    try {
        checkAdapter();
        checkUI(argc>1 ? File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[1])):File());
        return 0;
    } catch(const std::exception& e){ std::cerr<<"FAIL "<<e.what()<<"\n";return 1; }
}
