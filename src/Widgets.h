#pragma once
#include "Processor.h"
#include "Skin.h"

namespace mc::ui {
using namespace juce;
using namespace skin;
using Box=Rectangle<int>;
const C ivory{0xfff1ede5}, dim{0xffbfbcc0}, brass{0xffebd8b8}, green{0xff96f270}, red{0xffff6e61};
const C accents[]{C(0xffcb96f1),C(0xff63b9fe),C(0xff56dad5),C(0xff89dc86),C(0xffffd15e),C(0xffff984b),C(0xffff6766),C(0xffef6fb4)};
inline void text(G& g,R r,const String& str,float size,C c=ivory,int align=Justification::centred,
                 bool bold=false,float spacing=.012f,bool italic=false) {
    if(r.isEmpty() || !g.clipRegionIntersects(r.getSmallestIntegerContainer())) return;
    auto font=Font(FontOptions(size,bold?Font::bold:italic?Font::italic:Font::plain)).withExtraKerningFactor(spacing);
    g.setFont(font);
    g.setColour(Colours::black.withAlpha(.7f));
    g.drawFittedText(str,r.translated(0,1).toNearestInt(),align,1,.75f);
    g.setColour(c);
    g.drawFittedText(str,r.toNearestInt(),align,1,.75f);
}
inline void separator(G& g,float x,float y,float end,bool vertical=true) {
    g.setColour(C(0xff070708));
    if(vertical) g.drawVerticalLine(int(x),y,end); else g.drawHorizontalLine(int(y),x,end);
    g.setColour(C(0x66c7c5c6));
    if(vertical) g.drawVerticalLine(int(x)+1,y,end); else g.drawHorizontalLine(int(y)+1,x,end);
}
inline R centered(R r,float w,float h) { return R(w,h).withCentre(r.getCentre()); }
inline void setValue(Param* p,float raw) {
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->convertTo0to1(raw));
    p->endChangeGesture();
}
inline void toggle(Param* p) { setValue(p,read(p)>.5f ? 0.f:1.f); }
inline void choice(Component& c,Param* p) {
    PopupMenu menu;
    auto& labels=static_cast<AudioParameterChoice*>(p)->choices;
    for(int i=0;i<labels.size();++i) menu.addItem(i+1,labels[i],true,int(read(p))==i);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&c).withDeletionCheck(c),
        [p,safe=Component::SafePointer<Component>(&c)](int id){ if(safe && id>0) setValue(p,float(id-1)); });
}

class Key final:public Button {
public:
    Key():Button("") {}
    std::function<void(G&,R,bool,bool)> render;
    void paintButton(G& g,bool over,bool down) override {
        auto r=getLocalBounds().toFloat();
        if(render) render(g,r,over,down);
        if(hasKeyboardFocus(true)) {
            g.setColour(brass);
            g.drawRoundedRectangle(r.reduced(1),4,1);
        }
    }
};

enum Face { Main, Small, Strip, Mix, Blend, Tempo };
class Dial final:public Component, public SettableTooltipClient {
public:
    Param* p=nullptr;
    String label;
    C tint=ivory;
    Face face=Main;
    bool clocked=false, syncTime=false;
    float clock=0;
    Param* drag=nullptr;
    float start{},last=-1;
    Dial() {setWantsKeyboardFocus(true);}
    ~Dial() override {finish();}
    void finish() { if(drag!=nullptr) {drag->endChangeGesture();drag=nullptr;} }
    void mouseDown(const MouseEvent& e) override {
        if(!isEnabled()) return;
        if(auto* cp=dynamic_cast<AudioParameterChoice*>(p)) {
            if(cp->choices.size()==2) toggle(p); else choice(*this,cp);
            return;
        }
        finish();
        drag=p; start=p->getValue(); drag->beginChangeGesture();
    }
    void mouseDrag(const MouseEvent& e) override {
        if(!drag) return;
        auto delta=e.getDistanceFromDragStartX()-e.getDistanceFromDragStartY();
        drag->setValueNotifyingHost(jlimit(0.f,1.f,start+delta/(e.mods.isShiftDown()?1600.f:180.f)));
        repaint();
    }
    void mouseUp(const MouseEvent&) override {finish();}
    void mouseDoubleClick(const MouseEvent&) override {
        if(isEnabled() && !dynamic_cast<AudioParameterChoice*>(p)) {
            finish(); setValue(p,p->convertFrom0to1(p->getDefaultValue())); repaint();
        }
    }
    void step(int direction,bool fine) {
        auto& range=p->getNormalisableRange();
        if(p->isDiscrete()) setValue(p,jlimit(range.start,range.end,read(p)+float(direction)));
        else if(fine) setValue(p,jlimit(range.start,range.end,read(p)+direction*range.interval));
        else setValue(p,p->convertFrom0to1(jlimit(0.f,1.f,p->getValue()+direction*.01f)));
        repaint();
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& wheel) override {
        if(isEnabled() && wheel.deltaY) step(wheel.deltaY>0?1:-1,e.mods.isShiftDown());
    }
    bool keyPressed(const KeyPress& k) override {
        auto code=k.getKeyCode();
        if(code==KeyPress::upKey || code==KeyPress::rightKey) step(1,k.getModifiers().isShiftDown());
        else if(code==KeyPress::downKey || code==KeyPress::leftKey) step(-1,k.getModifiers().isShiftDown());
        else if(code==KeyPress::returnKey && dynamic_cast<AudioParameterChoice*>(p)) choice(*this,p);
        else if(code==KeyPress::homeKey) setValue(p,p->convertFrom0to1(p->getDefaultValue()));
        else return false;
        return true;
    }
    void mouseEnter(const MouseEvent&) override {repaint();}
    void mouseExit(const MouseEvent&) override {repaint();}
    String formatted(float value,bool showUnit=true) const {
        auto units=p->getLabel();
        auto d=p->getNormalisableRange().interval;
        auto num=String(value,d<.1f?2:d<1.f?1:0);
        if(num.containsChar('.')) num=num.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        if(!showUnit || units.isEmpty()) return num;
        if(units=="Hz" && value>=1000.f && !std::fmod(value,100.f)) return String(value*.001f,1)+" kHz";
        return num+(units=="%"||units==String::fromUTF8("°")?"":" ")+units;
    }
    void paint(G& g) override {
        auto full=getLocalBounds().toFloat(),r=full;
        auto h=r.getHeight(),w=r.getWidth();
        const bool over=isMouseOverOrDragging() || hasKeyboardFocus(true);
        const auto col=over?tint:ivory;
        const auto size=std::clamp(h*.112f,14.f,18.f);
        auto* cp=dynamic_cast<AudioParameterChoice*>(p);
        auto val=read(p);
        String value=cp?cp->choices[int(val)]:formatted(val);
        if(face==Blend) value=formatted(100.f-val,false)+" : "+formatted(val,false);
        if(face==Tempo) value=String(clocked?clock:val,2)+" BPM";
        auto inset=[&](R b,float fs,C colour) {
            skin::panel(g,b,4,true);
            text(g,b.reduced(3,0),value,fs,colour);
        };
        auto drop=[&](R b,float fs) {
            if(cp && cp->choices.size()==2) {
                bool on=val>.5f;
                auto track=centered(b,44,21);
                skin::panel(g,track,10,true);
                g.setColour(on?tint.withAlpha(.82f):C(0xff303033));
                g.fillRoundedRectangle(track.reduced(2),9);
                auto dot=R(15,15).withCentre({track.getCentreX()+(on?11:-11),track.getCentreY()});
                g.setGradientFill(ColourGradient(on?ivory:dim,dot.getTopLeft(),on?tint.brighter(.7f):C(0xff717173),dot.getBottomLeft(),false));
                g.fillEllipse(dot);
                return;
            }
            skin::button(g,b,Colours::transparentBlack,false,over);
            auto v=b.removeFromRight(18);
            text(g,b.reduced(3,0),value,fs,col);
            auto pt=v.getCentre().translated(-2.f,0.f);
            g.setColour(dim);
            g.drawLine(pt.x-4,pt.y-2,pt.x,pt.y+2,1.3f);
            g.drawLine(pt.x,pt.y+2,pt.x+4,pt.y-2,1.3f);
        };
        if(face==Tempo) {
            auto box=r.reduced(2,2);
            inset(box,16,clocked?brass:col);
        } else if(face==Main || face==Mix) {
            const bool global=face==Mix;
            text(g,r.removeFromTop(global?17.f:size+3),label,global?15.f:size,col,Justification::centred,true,.04f);
            const float bh=global?20.f:std::clamp(h*.16f,20.f,26.f);
            auto valueRow=r.removeFromBottom(bh);
            const float d=std::min(r.getHeight()+4,w*.75f);
            if(cp && clocked) {
                const auto seconds=60.f*beats(int(val))/clock;
                auto rate=syncTime ? String(std::min(4000.f,seconds*1000),1)+" ms" : String(1.f/seconds,2)+" Hz";
                drop(centered(r,std::min(w-12,112.f),32),18);
                text(g,valueRow,rate,15,tint);
            } else if(cp) {
                auto centre=r.getCentre();
                const float y=centre.y-24;
                const int n=cp->choices.size();
                for(int i=0;i<n;++i) skin::led(g,R(13,13).withCentre({centre.x+(i-(n-1)*.5f)*22,y}),tint,i==int(val));
                drop(centered(r.translated(0,10),std::min(140.f,w-8),32),16);
            } else {
                skin::knob(g,centered(r,d,d),p->getValue(),tint);
                if(!global && h>122) {
                    auto line=r.withTop(r.getBottom()-17).reduced(3,0);
                    const auto range=p->getNormalisableRange();
                    const auto space=std::min(62.f,w*.36f);
                    text(g,line.removeFromLeft(space),formatted(range.start),12,dim);
                    text(g,line.removeFromRight(space),formatted(range.end),12,dim);
                }
                inset(centered(valueRow,global?64.f:std::min(w-4,90.f),bh-1),global?15.f:std::min(17.f,bh*.76f),col);
            }
        } else if(face==Small) {
            const float font=std::clamp(w*.1f,12.f,14.f);
            if(cp) {
                if(cp->choices.size()==2 && (label=="POLARITY" || label=="SPEED")) {
                    text(g,r.removeFromTop(h*.38f),label,font,dim);
                    skin::button(g,centered(r,w-8,28),tint,val>.5f,over);
                    text(g,r,value,font+1,val>.5f?Colours::black:ivory);
                } else if(w>=140 || (cp->choices.size()==2 && w>=100.f)) {
                    auto field=r.removeFromRight(w*.565f).reduced(1,0);
                    text(g,r.reduced(2,0),label,font,dim,Justification::centredLeft);
                    drop(centered(field,field.getWidth(),std::min(29.f,h-5)),font+1);
                } else {
                    text(g,r.removeFromTop(h*.4f),label,font,dim);
                    drop(centered(r,w-6,std::min(28.f,r.getHeight()-2)),font+1);
                }
            } else {
                const float d=std::min({h-3.f,w*.4f,60.f});
                auto dial=r.removeFromRight(d+1.f);
                skin::knob(g,centered(dial,d,d),p->getValue(),tint);
                text(g,r.withHeight(h*.44f),label,font,dim);
                inset(centered(r.withTop(h*.44f),r.getWidth()-3,std::min(22.f,h*.47f)),font+1,col);
            }
        } else {
            const float d=std::min({h-1,face==Blend?56.f:72.f,w*.35f});
            if(face==Blend) {
                auto k=r.removeFromLeft(d);
                skin::knob(g,centered(k,d,d),p->getValue(),tint);
                text(g,r.removeFromTop(h*.45f),label,13,dim);
                text(g,r,value,16,col);
            } else {
                auto v=r.removeFromRight(std::min(78.f,w*.32f));
                auto k=r.removeFromRight(d+2.f);
                text(g,r,label,14,col);
                skin::knob(g,centered(k,d,d),p->getValue(),tint);
                inset(centered(v,v.getWidth()-4,25),15,col);
            }
        }
        if(hasKeyboardFocus(true)) {
            g.setColour(tint.withAlpha(.72f)); g.drawRoundedRectangle(full.reduced(1),5,1);
        }
    }
};
}
