#include "Widgets.h"
#include <map>

namespace mc::ui {
class Editor final:public AudioProcessorEditor, private Timer {
    Processor& proc;
    Settings state;
    std::map<String,std::unique_ptr<Key>> keys;
    std::map<String,std::unique_ptr<Dial>> dials;
    TooltipWindow tips{this,600};
    LookAndFeel_V4 style;
    Image grain;
    Box top,foot,layers,flow,edit,meters,graph,legend,tempoTitle,qualityTitle,signature,status;
    std::array<Box,4> groupsBoxes{};
    std::array<Box,8> rows{},nodes{};
    std::array<float,4> meterValues{};
    int chosen=0, bar=44,pad=10;
    bool pendingLayout{},compact{},graphOnly{},fold{},adv{},sync{},playing{},clockValid{};

    C tint=ivory;
    int pos() const { return int(std::find(state.order.begin(),state.order.end(),chosen)-state.order.begin()); }
    static String index(int s) { return String(s+1).paddedLeft('0',2); }
    void select(int s) {
        proc.selected=s; graphOnly=false; pendingLayout=true;
        proc.updateHostDisplay(AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
    }
    void move(int delta) {
        auto o=state.order;
        int from=pos(),to=from+delta;
        if(to>=0 && to<8) {std::swap(o[from],o[to]); setValue(proc.order,float(encode(o)));}
    }
    Key& hit(String id,Box box,String title,std::function<void()> fn) {
        auto& k=keys[id];
        if(!k) {
            k=std::make_unique<Key>(); addChildComponent(*k);
            k->setComponentID(id);
        }
        k->setBounds(box); k->setVisible(true); k->setEnabled(true);
        k->setTitle(title); k->setTooltip(title); k->setName(title);
        k->setMouseCursor(MouseCursor::PointingHandCursor);
        k->onClick=std::move(fn);
        k->render={};
        return *k;
    }
    Key& button(String id,Box box,String caption,String title,std::function<void()> fn,bool lit=false,C accent=brass) {
        auto& b=hit(id,box,title,std::move(fn));
        b.render=[caption,lit,accent](G& g,R r,bool over,bool down) {
            skin::button(g,r.reduced(1),lit?accent:Colours::transparentBlack,lit||down,over);
            auto ink=lit?C(0xff211d1a):ivory;
            const bool sym=caption.length()==1;
            if(sym && caption=="*") {
                auto centre=r.getCentre();
                g.setColour(ink);
                for(int i=0;i<8;++i) {
                    const auto a=i*MathConstants<float>::twoPi/8;
                    g.drawLine({centre.getPointOnCircumference(6.f,a),centre.getPointOnCircumference(9.5f,a)},3.f);
                }
                g.drawEllipse(centered(r,12,12),3);
            } else if(sym && (caption=="<"||caption==">"||caption=="^"||caption=="v")) {
                auto pt=r.getCentre();
                Path arrow;
                arrow.startNewSubPath(-4,2);arrow.lineTo(0,-2);arrow.lineTo(4,2);
                float turn=caption=="^"?0.f:caption=="v"?2.f:caption==">"?1.f:-1.f;
                arrow.applyTransform(AffineTransform::rotation(turn*MathConstants<float>::halfPi).translated(pt));
                g.setColour(ink);g.strokePath(arrow,PathStrokeType(1.7f));
            } else text(g,r.reduced(4,0),caption,sym?16:14,ink,Justification::centred,lit);
        };
        return b;
    }
    Dial& dial(String id,Box box,Param* param,String label,Face kind,C accent) {
        auto& d=dials[id];
        if(!d) {
            d=std::make_unique<Dial>(); addChildComponent(*d); d->setComponentID(id);
        }
        if(d->p!=param) d->finish();
        d->p=param; d->face=kind; d->label=label; d->tint=accent;
        d->setTitle(param->getName(80));d->setName(param->getName(80));
        d->setTooltip(param->getName(80)+(param->isDiscrete()?String():String::fromUTF8("  ·  Shift: fine  /  Double-click: reset")));
        d->setMouseCursor(dynamic_cast<AudioParameterChoice*>(param)?MouseCursor::PointingHandCursor:MouseCursor::UpDownResizeCursor);
        d->setBounds(box); d->setVisible(true); d->setEnabled(true);
        d->setAlpha(1.f);d->clocked=false;
        return *d;
    }
    void options() {
        PopupMenu menu;
        menu.addSectionHeader("LAB-MC MULTICOLOUR   /   0.1.0");
        menu.addItem(1,String::fromUTF8("Compact    960 × 650"));
        menu.addItem(2,String::fromUTF8("Studio     1280 × 800"));
        menu.addItem(3,String::fromUTF8("Full       1440 × 900"));
        menu.addSeparator();
        menu.addItem(4,"Signal flow",true,compact?graphOnly:!fold);
        menu.addItem(5,"Advanced controls",true,adv);
        menu.addSeparator();
        menu.addItem(6,"Activate selected layer only");
        menu.addItem(7,"Bypass all layers");
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(keys.at("settings").get()).withDeletionCheck(*this),
            [safe=Component::SafePointer<Editor>(this)](int id){
                if(!safe) return;
                if(id==1) safe->setSize(960,650);
                if(id==2) safe->setSize(1280,800);
                if(id==3) safe->setSize(1440,900);
                if(id==4) safe->toggleFlow();
                if(id==5) safe->proc.advanced=!safe->adv;
                if(id==6||id==7) for(int i=0;i<8;++i)
                    setValue(safe->proc.banks[i].active,float(id==6 && i==safe->chosen));
            });
    }
    void toggleFlow() {
        if(compact) graphOnly=!graphOnly;
        else proc.folded=!fold;
        layout();
    }
    void globalLayout() {
        auto r=top.reduced(compact?18:30,4);

        auto take=[&](int w,int h) {return r.removeFromRight(w).withSizeKeepingCentre(w,h);};
        button("settings",take(41,36),"*","Settings and layer actions",[this]{ options(); });
        take(9,0);
        button("bypass",take(74,36),"BYPASS","Bypass all processing",[this]{ toggle(proc.bypass); },state.bypass,red);
        dial("mix",take(compact?85:121,r.getHeight()),proc.mix,"MIX",Mix,ivory);
        meters=take(compact?165:std::clamp(getWidth()/6,198,272),top.getHeight()*2/3);
        take(compact?8:22,0);
        button("host",take(60,34).translated(0,6),"SYNC","Follow host tempo",[this]{toggle(proc.host);},sync);
        take(6,0);
        auto box=take(115,34).translated(0,6);
        auto& clock=dial("tempo",box,proc.tempo,"BPM",Tempo,brass);
        clock.clocked=sync && clockValid;
        clock.clock=state.bpm;
        if(clock.clocked) {
            clock.setEnabled(false);clock.setTooltip("Host clock. Switch off SYNC to set the local tempo.");
            clock.setMouseCursor(MouseCursor::NormalCursor);
        }
        tempoTitle=box.translated(2,-23).withHeight(23).withWidth(185);
        r=foot.reduced(compact?20:30,3);
        signature=take(compact?140:165,r.getHeight());
        status=take(compact?160:std::clamp(getWidth()/6,185,276),r.getHeight());
        const int gap=compact?5:12;
        r.removeFromLeft(compact?0:std::max(85,getWidth()/12));
        int part=r.getWidth()/3;
        auto widthBox=r.removeFromLeft(part).reduced(gap,3);
        dial("width",widthBox,proc.width,compact?"WIDTH":"STEREO WIDTH",Strip,ivory);
        auto q=r.removeFromLeft(part).reduced(gap,0);
        qualityTitle=q.removeFromLeft(compact?60:76);
        button("high",q.withSizeKeepingCentre(q.getWidth(),34),state.high?(compact?"CUBIC":"HIGH   /   CUBIC"):(compact?"LINEAR":"STD   /   LINEAR"),
               "Delay interpolation quality",[this]{toggle(proc.high);});
        dial("trim",r.reduced(gap,3),proc.trim,compact?"TRIM":"OUTPUT TRIM",Strip,ivory);
    }
    void layerLayout() {

        auto tools=layers.withHeight(bar).reduced(6,(bar-30)/2);
        button("down",tools.removeFromRight(29),"v","Move selected layer down",[this]{move(1);}).setEnabled(pos()<7);
        button("up",tools.removeFromRight(29),"^","Move selected layer up",[this]{move(-1);}).setEnabled(pos()>0);
        if(compact || fold)
            button("flow",tools.removeFromRight(57).reduced(2,0),graphOnly?"EDIT":"FLOW","Toggle signal flow",[this]{toggleFlow();});
        auto list=layers.withTrimmedTop(bar+5).reduced(5,3);
        for(int i=0;i<8;++i) {
            const int s=state.order[i];
            auto row=list.withTop(list.getY()+i*list.getHeight()/8).withBottom(list.getY()+(i+1)*list.getHeight()/8);
            rows[s]=row.reduced(0,std::clamp(row.getHeight()/12,3,7));
            auto inside=rows[s].reduced(5,0);
            auto& slot=state.slots[s];
            auto activeBox=inside.removeFromLeft(compact?50:65);
            auto& key=hit("power"+index(s),activeBox,"Layer "+index(s)+" on / off",[this,s]{toggle(proc.banks[s].active);});
            key.render=[this,s](G& g,R r,bool over,bool) {
                auto no=r.removeFromLeft(compact?25:34);
                text(g,no,index(s),compact?13:15,over?ivory:dim);
                skin::led(g,centered(r,16,16),green,state.slots[s].active);
            };
            if(state.parallel) {
                auto tag=inside.removeFromRight(30);
                button("path"+index(s),tag.withSizeKeepingCentre(27,27),slot.branchB?"B":"A",
                       "Switch layer "+index(s)+" between paths A and B",[this,s]{toggle(proc.banks[s].branch);});
            }
            auto& selectKey=hit("row"+index(s),inside,"Select "+String(names[slot.family]),[this,s]{select(s);});
            selectKey.render=[this,s](G& g,R r,bool over,bool) {
                auto f=state.slots[s].family;
                text(g,r.reduced(3,0),String(compact?shortNames[f]:names[f]).toUpperCase(),compact?14:15,
                     over?accents[f]:ivory,Justification::centredLeft,s==chosen);
            };
        }
    }
    void moduleLayout() {
        const auto f=state.slots[chosen].family;
        auto& bank=proc.banks[chosen];
        auto& controls=bank.controls[f];
        auto r=edit.reduced(9,1);
        auto h=r.removeFromTop(bar).withSizeKeepingCentre(r.getWidth(),29);
        button("family",h.removeFromRight(92),String::fromUTF8("EFFECT  ▾"),"Assign a family to layer "+index(chosen),
               [this]{choice(*keys.at("family"),proc.banks[chosen].family);});
        h.removeFromRight(10);
        button("next",h.removeFromRight(37),">","Next layer",[this]{select(state.order[(pos()+1)%8]);});
        button("prev",h.removeFromRight(37),"<","Previous layer",[this]{select(state.order[(pos()+7)%8]);});
        r=r.reduced(5,6);
        const int ah=adv?std::clamp(int(r.getHeight()*.36),147,275):0;
        auto advanced=r.removeFromBottom(ah);
        auto toggleArea=r.removeFromBottom(r.getHeight()>300?32:25);
        auto& advancedKey=hit("advanced",toggleArea,"Show / hide advanced controls",[this]{proc.advanced=!adv;});
        advancedKey.render=[this](G& g,R area,bool over,bool) {
            separator(g,area.getX(),1,area.getRight(),false);
            text(g,area.reduced(5,0),adv?String::fromUTF8("▾   ADVANCED"):String::fromUTF8("▸   ADVANCED"),14,over?tint:ivory,Justification::centredLeft,true,.03f);
        };
        r=r.reduced(5,2);
        int cw=r.getWidth()/3, ch=r.getHeight()/2;
        for(int i=0;i<6;++i) {
            auto box=Box{r.getX()+cw*(i%3),r.getY()+ch*(i/3),cw,ch}.reduced(3,3);
            auto& d=dial("param"+String(i),box,controls[i],String(specs[f][i].name).toUpperCase(),Main,tint);
            if(f!=6 && state.slots[chosen].p[14]>.5f && i==(f==4?2:0)) {
                d.p=controls[15]; d.clocked=true; d.clock=state.bpm; d.syncTime=f==5;
                d.label+=String::fromUTF8(" · SYNC");
                d.setTitle(d.p->getName(80));d.setName(d.p->getName(80));
                d.setMouseCursor(MouseCursor::PointingHandCursor);
                d.setTooltip("Choose the tempo division or switch to Free.");
            }
        }
        if(!adv) return;
        std::array<std::vector<int>,4> sections;
        for(int i=6;i<16;++i) if(controls[i]) sections[specs[f][i].group].push_back(i);
        int n=0;
        for(auto& col:sections) if(!col.empty()) ++n;
        int col=0;
        for(int j=0;j<4;++j) if(!sections[j].empty()) {
            auto& list=sections[j];
            int count=int(list.size());
            const int w=advanced.getWidth()/n;
            auto cell=Box{advanced.getX()+col*w,advanced.getY(),w,advanced.getHeight()}.reduced(3,2);
            groupsBoxes[j]=cell;
            auto well=cell.withTrimmedTop(26).reduced(5,2);
            const int across=n==1?count:1;
            int itemW=well.getWidth()/across,itemH=well.getHeight()/(count/across);
            for(int k=0;k<count;++k) {
                int i=list[k];
                auto box=Box{well.getX()+k%across*itemW,well.getY()+k/across*itemH,itemW,itemH};
                auto& d=dial("param"+String(i),box,controls[i],String(specs[f][i].name).toUpperCase(),
                             n==1 && box.getHeight()>120 ? Main:Small,tint);
                if(i==15 && state.slots[chosen].p[14]<.5f) {
                    d.setAlpha(.6f); d.setTooltip("Division used when Sync is enabled");
                }
            }
            ++col;
        }
    }
    std::array<std::vector<int>,2> paths;
    struct Edge {Point<float> a,b; bool arrow{};};
    std::vector<Edge> edges;
    R input,output,sum;
    void graphLayout() {
        auto body=flow.reduced(7,1);
        auto h=body.removeFromTop(bar).withSizeKeepingCentre(body.getWidth(),30);
        button("hide",h.removeFromRight(32),graphOnly?">":"<","Fold signal flow",[this]{toggleFlow();});
        h.removeFromRight(5);
        button("routing",h.removeFromRight(135),state.parallel?String::fromUTF8("PARALLEL   ▾"):String::fromUTF8("SERIES   ▾"),"Signal routing",
               [this]{ choice(*keys.at("routing"),proc.parallel); });
        legend=body.removeFromBottom(std::min(105,flow.getHeight()/6)).reduced(7,9);
        if(state.parallel) {
            dial("balance",legend.withTrimmedLeft(legend.getWidth()*2/3).reduced(5,6),proc.balance,"BLEND  A : B",Blend,ivory);
        }
        graph=body.reduced(2,3);
        paths={};edges.clear();
        for(int s:state.order) paths[state.parallel && state.slots[s].branchB?1:0].push_back(s);
        const auto bounds=graph.toFloat();
        const float mid=bounds.getCentreY();
        const float left=bounds.getX()+46, right=bounds.getRight()-(state.parallel?83:54);
        const float space=right-left;
        int split=state.parallel?2:1;
        const float lane=(bounds.getHeight()-42)/split;
        auto link=[this](float x,float y,float a,float b,bool arrow=false){
            edges.push_back({{x,y},{a,b},arrow});
        };
        sum=state.parallel?R(30,30).withCentre({right+19,mid}):R();
        float inY{},outY{};
        for(int row=0;row<split;++row) {
            auto& seq=paths[row];
            const int n=int(seq.size()), lines=n>4?2:1;
            const float cy=mid+(state.parallel?(row?.41f:-.41f)*lane:0);
            const float dy=lines==2?std::min(lane*.44f,132.f):0.f;
            const float first=cy-dy*.5f, last=cy+dy*.5f;
            inY=state.parallel?mid:first;
            outY=state.parallel?mid:last;
            if(state.parallel) {
                link(left,mid,left,first);
                link(right,last,right,mid);
            }
            if(!n) {link(left,first,right,first,true); continue;}
            const int cols=(n+lines-1)/lines;
            const float distance=std::min(130.f,space/cols);
            const float cellW=std::min(86.f,distance-18.f);
            const float cellH=std::min({84.f,cellW+5,lines==2?dy-16:lane*.62f});
            float before=left;
            for(int i=0;i<n;++i) {
                const int s=seq[i],col=i%cols;
                const float y=i<cols?first:last;
                const float x=left+space*.5f+(col-(cols-1)*.5f)*distance;
                const auto rect=R(cellW,cellH).withCentre({x,y});
                if(i==cols) {
                    const float from=right-5,to=left+5;
                    link(before,first,from,first);link(from,first,from,cy);
                    link(from,cy,to,cy);link(to,cy,to,last);
                    before=to;
                }
                link(before,y,rect.getX(),y,true);
                before=rect.getRight();
                nodes[s]=rect.toNearestInt();
                auto& node=hit("node"+index(s),nodes[s],"Edit "+String(names[state.slots[s].family]),[this,s]{select(s);});
                node.render=[this,s](G& g,R r,bool over,bool) {
                    auto& slot=state.slots[s];
                    auto colour=accents[slot.family];
                    const bool on=slot.active, selected=chosen==s;
                    r=r.reduced(1);
                    skin::panel(g,r,6,false);
                    const auto ink=on?colour:colour.withMultipliedSaturation(.44f);
                    auto topInk=ink.withAlpha(on?.33f:.07f);
                    g.setGradientFill(ColourGradient(topInk,r.getTopLeft(),ink.withAlpha(.025f),r.getBottomLeft(),false));
                    g.fillRoundedRectangle(r,6);
                    g.setColour(ink.withAlpha(selected||over?1.f:on?.8f:.53f));
                    g.drawRoundedRectangle(r.reduced(1),5,selected||over?2:1);
                    g.setColour(colour.withAlpha(on?1.f:.61f));
                    g.fillRoundedRectangle(r.reduced(3,0).withHeight(4),2);
                    auto area=r.reduced(3,5);
                    float font=std::min(14.f,r.getWidth()*.2f);
                    if(area.getHeight()>34) {
                        auto head=area.removeFromTop(area.getHeight()*.42f);
                        text(g,head,index(s),15,on?ivory:dim,Justification::centred,true);
                        skin::led(g,R(9,9).withCentre({r.getRight()-11,head.getCentreY()}),colour,on);
                    }
                    String name=String(shortNames[slot.family]).toUpperCase();
                    if(name.containsChar(' ') && area.getHeight()>=28) {
                        text(g,area.removeFromTop(area.getHeight()*.5f),name.upToFirstOccurrenceOf(" ",false,false),font,on?ivory:dim);
                        name=name.fromFirstOccurrenceOf(" ",false,false);
                    }
                    text(g,area,name,font,on?ivory:dim);
                };
            }
            link(before,last,right,last,!state.parallel);
        }
        input=R(35,30).withCentre({bounds.getX()+20,inY});
        output=R(40,30).withCentre({bounds.getRight()-23,outY});
        link(input.getRight(),inY,left,inY);
        if(state.parallel) {
            link(right,mid,sum.getX(),mid);
            link(sum.getRight(),mid,output.getX(),mid,true);
        } else link(right,outY,output.getX(),outY);
    }
    void layout() {
        pendingLayout=false;
        for(auto& [id,k]:keys) k->setVisible(false);
        for(auto& [id,d]:dials) d->setVisible(false);
        state=proc.snapshot();
        sync=read(proc.host)>.5f; clockValid=proc.hostTempo>0;
        playing=proc.ready; chosen=proc.selected; fold=proc.folded; adv=proc.advanced;
        tint=accents[state.slots[chosen].family];
        int w=getWidth(), h=getHeight();
        compact=w<1240;
        if(!compact) graphOnly=false;
        pad=h<760?7:12;
        bar=h<760?37:46;
        auto r=getLocalBounds();
        top=r.removeFromTop(std::clamp(h/8,86,125));
        foot=r.removeFromBottom(std::clamp(h/9,73,109));
        r=r.reduced(8,pad);
        layers=r.removeFromLeft(compact?182:std::clamp(w/6,204,256));
        r.removeFromLeft(10);
        flow=edit={};groupsBoxes={};
        if(compact && graphOnly) flow=r;
        else {
            if(!compact && !fold) {flow=r.removeFromLeft(int(r.getWidth()*.48));r.removeFromLeft(11);}
            edit=r;
        }
        globalLayout(); layerLayout();
        if(!flow.isEmpty()) graphLayout();
        if(!edit.isEmpty()) moduleLayout();
        repaint();
    }
    void timerCallback() override {
        const auto now=proc.snapshot();
        bool changed=pendingLayout || chosen!=proc.selected || fold!=proc.folded || adv!=proc.advanced || playing!=proc.ready ||
            sync!=(read(proc.host)>.5f) || clockValid!=(proc.hostTempo>0) ||
            now.order!=state.order || now.parallel!=state.parallel || now.high!=state.high || now.bypass!=state.bypass;
        for(int i=0;i<8;++i) {
            auto& a=now.slots[i];auto& b=state.slots[i];
            changed|=a.family!=b.family || a.active!=b.active || a.branchB!=b.branchB || a.p[14]!=b.p[14];
        }
        if(changed) layout();
        else {
            if(now.bpm!=state.bpm)
                for(auto& [id,d]:dials) if(d->clocked) { d->clock=now.bpm; d->repaint(); }
            for(auto& [id,d]:dials) if(d->isVisible()) {
                auto v=d->p->getValue();
                if(d->last!=v) {d->last=v;d->repaint();}
            }
            state=now;
        }
        bool redraw=false;
        for(int i=0;i<4;++i) {
            float v=std::max(proc.peaks[i].exchange(0.f),meterValues[i]*.85f);
            if(v<.0005f) v=0;
            redraw|=v!=meterValues[i];meterValues[i]=v;
        }
        if(redraw) repaint(meters);
    }
    void drawMeters(G& g) {
        auto m=meters.toFloat().reduced(2,0);
        const int steps=std::max(16,int((m.getWidth()-88)/4));
        for(int i=0;i<2;++i) {
            auto row=m.removeFromTop(meters.getHeight()*.5f);
            text(g,row.removeFromLeft(32),i?"OUT":"IN",13);
            auto display=row.removeFromRight(51);
            float peak=std::max(meterValues[2*i],meterValues[2*i+1]);
            auto label=peak>0?String(Decibels::gainToDecibels(peak),1):String::fromUTF8("−∞");
            text(g,display,label+" dB",12,peak>=1.f?red:dim);
            auto box=centered(row,row.getWidth()-5,std::min(row.getHeight()-4,22.f));
            skin::panel(g,box,3,true);box=box.reduced(3);
            float w=box.getWidth()/steps;
            for(int ch=0;ch<2;++ch) {
                const float db=Decibels::gainToDecibels(meterValues[2*i+ch]);
                for(int j=0;j<steps;++j) {
                    float threshold=-54.f+54.f*(j+1)/steps;
                    auto c=threshold>=0?red:threshold>-10?C(0xfffada30):C(0xff92ed1b);
                    g.setColour(c.withAlpha(db>=threshold?1.f:.095f));
                    g.fillRect(box.getX()+w*j,box.getY()+ch*box.getHeight()*.5f,w-1,box.getHeight()*.5f-1);
                }
            }
        }
    }
    void drawBrand(G& g) {
        auto header=top.toFloat();
        const float cy=header.getCentreY();
        const float w=compact?152:std::clamp(header.getWidth()*.15f,185.f,245.f);
        const float tw=compact?151:std::clamp(header.getWidth()*.15f,188.f,250.f);
        float start=compact?25:37;
        auto brand=R(start,cy-24,w-start-9,48);
        auto symbol=brand.removeFromLeft(compact?37:54);
        skin::logo(g,symbol);
        brand.removeFromLeft(6);
        text(g,brand.removeFromTop(24),"VITALAB",compact?16:21,ivory,Justification::centredLeft,true,.05f);
        text(g,brand.withTrimmedBottom(5),"AUDIO PRO",compact?13:17,dim,Justification::centredLeft,false,.055f);
        auto title=R(w+15,cy-41,tw-31,82);
        text(g,title.removeFromTop(40),"LAB-MC",compact?29:38,C(0xffd5d4d3),Justification::centredLeft,true,.105f);
        text(g,title.removeFromTop(24),"MULTICOLOUR",compact?14:20,C(0xffcecccc),Justification::centredLeft,true,.115f);
        auto strip=title.withY(title.getY()+8).withHeight(5);
        for(int i=0;i<8;++i) {
            g.setColour(accents[i].darker(.2f));
            g.fillRoundedRectangle(strip.withX(strip.getX()+strip.getWidth()*i/8).withWidth(strip.getWidth()/8-2),1.5f);
        }
        float div1=tempoTitle.getX()-17;
        auto banner=R(w+tw,cy-17,div1-w-tw,34);
        if(banner.getWidth()>146) {
            text(g,banner,"MULTI EFFECT LAB",15,dim,Justification::centred,false,.1f);
            if(banner.getWidth()>225) {
                g.setColour(dim.darker(.5f));float len=(banner.getWidth()-186)/2;
                g.drawHorizontalLine(int(cy),banner.getX()+14,banner.getX()+len);
                g.drawHorizontalLine(int(cy),banner.getRight()-len,banner.getRight()-14);
            }
        }
        for(float x:{w,div1,meters.getX()-3.f,meters.getRight()+3.f}) separator(g,x,cy*.4f,cy*1.6f);
        if(banner.getWidth()>146) separator(g,w+tw,cy*.4f,cy*1.6f);
        text(g,tempoTitle.toFloat(),sync?(clockValid?String::fromUTF8("TEMPO  ·  HOST"):String::fromUTF8("TEMPO  ·  LOCAL")):String::fromUTF8("TEMPO  ·  MANUAL"),12.5f,dim,Justification::centredLeft,true,.035f);
        drawMeters(g);
    }
    void drawFoot(G& g) {
        auto r=foot.toFloat();
        if(!compact) text(g,r.withX(19).withWidth(getWidth()/12.f),"GLOBAL",16,ivory,Justification::centred,true,.04f);
        auto cy=r.getCentreY();
        for(int x:{dials.at("width")->getX(),qualityTitle.getX(),dials.at("trim")->getX(),status.getX(),signature.getX()})
            if(x>40) separator(g,x-(compact?4:9),cy-r.getHeight()*.27f,cy+r.getHeight()*.27f);
        text(g,qualityTitle.toFloat(),"QUALITY",compact?12:14);
        auto area=status.toFloat();
        for(int i=0;i<3;++i) {
            auto slot=area.removeFromLeft(status.getWidth()*(i==2?.4f:.3f));
            auto light=slot.removeFromLeft(compact?14:20);
            skin::led(g,centered(light,14,14),i==2?red:green,i==0?(sync&&clockValid):i==1?playing&&!state.bypass:state.bypass);
            text(g,slot,i==0?"SYNC":i==1?"DSP":"BYPASS",compact?11.8f:13,ivory,Justification::centredLeft);
        }
        text(g,signature.toFloat(),"Designed by SerxDev",compact?13:15,ivory,Justification::centred,false,.012f,true);
    }
    void drawGraph(G& g) {
        text(g,flow.withHeight(bar).reduced(15,0).withTrimmedRight(174).toFloat(),"SIGNAL FLOW  /  ROUTING",
             16,ivory,Justification::centredLeft,true,.03f);
        g.setColour(C(0xffbebbbf));
        for(auto& line:edges) {
            g.drawLine({line.a,line.b},1.6f);
            if(line.arrow) {
                auto p=line.b;
                Path arrow;
                arrow.addTriangle(p.x,p.y,p.x-7,p.y-4,p.x-7,p.y+4);
                g.fillPath(arrow);
            }
        }
        for(auto r:{input,output}) {
            skin::panel(g,r,5,false);g.setColour(dim);g.drawRoundedRectangle(r,4,1);
            text(g,r,r==input?"IN":"OUT",14);
        }
        if(state.parallel) {
            g.setColour(dim); g.drawEllipse(sum,2);
            text(g,sum,"+",22,ivory,Justification::centred,true);
        }
        auto l=legend.toFloat().reduced(7,3);
        for(int i=0;i<(state.parallel?2:1);++i) {
            auto row=l.removeFromLeft(legend.getWidth()/(state.parallel?3.f:1.f)-3);
            int y=int(row.getCentreY());
            auto title=row.withHeight(24).withY(y-23.f);
            StringArray seq;
            for(int s:paths[i]) seq.add(String(s+1));
            String label=state.parallel?(i?"PATH B":"PATH A"):"SERIES";
            if(!paths[i].empty()) {
                auto mark=title.removeFromLeft(32);
                g.setColour(accents[state.slots[paths[i].front()].family]);
                g.fillRoundedRectangle(centered(mark,22,4),2);
            }
            text(g,title.reduced(5,0),label,14,ivory,Justification::centredLeft,true,.03f);
            text(g,row.withTop(float(y)).withHeight(23).reduced(6,0),
                seq.isEmpty()?"DRY":seq.joinIntoString(String::fromUTF8(state.parallel && seq.size()>5?"→":" → ")),14,dim,Justification::centredLeft);
            if(state.parallel) separator(g,row.getRight(),row.getY()+6,row.getBottom()-6);
        }
    }
public:
    explicit Editor(Processor& p):AudioProcessorEditor(p),proc(p) {
        setOpaque(true);
        setLookAndFeel(&style);
        // The constrainer can immediately invoke resized(). Keep the saved dimensions first.
        auto w=proc.editorWidth.load(),h=proc.editorHeight.load();
        setResizable(true,true);
        setResizeLimits(960,650,1920,1200);
        if(auto* display=Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
            w=jlimit(960,w,int(display->userBounds.getWidth())-32);
            h=jlimit(650,h,int(display->userBounds.getHeight())-100);
        }
        setSize(w,h);
        startTimerHz(30);
    }
    ~Editor() override { stopTimer();setLookAndFeel(nullptr); }
    void resized() override {
        if(getWidth()<960 || getHeight()<650) return;
        proc.editorWidth=getWidth();proc.editorHeight=getHeight();
        if(grain.getWidth()<getWidth() || grain.getHeight()<getHeight()) grain=skin::texture(1920,1200);
        layout();
    }
    void paint(G& g) override {
        g.fillAll(C(0xff0a090b));
        for(auto box:{top,foot,layers,flow,edit}) if(!box.isEmpty()) skin::panel(g,box.toFloat().reduced(1),7,false);
        if(!flow.isEmpty()) {
            skin::panel(g,graph.toFloat(),8,true);
            skin::panel(g,legend.toFloat(),7,false);
        }
        if(!edit.isEmpty()) {
            auto r=edit.toFloat().reduced(2);
            auto header=r.withHeight(bar-1.f);
            auto c=tint.interpolatedWith(C(0xff171419),.52f);
            auto grad=ColourGradient(c.darker(.55f),header.getTopLeft(),c.darker(.65f),header.getTopRight(),false);
            grad.addColour(.37,c);
            g.setGradientFill(grad);g.fillRoundedRectangle(header,5);
            g.setColour(tint.withAlpha(.83f));g.fillRoundedRectangle(r.withWidth(6),3);
            for(auto& cell:groupsBoxes) if(!cell.isEmpty()) {
                auto a=cell.toFloat();
                skin::panel(g,a,8,true);
                g.setGradientFill(ColourGradient(c.withAlpha(.55f),a.getTopLeft(),c.withAlpha(.25f),a.getTopRight(),false));
                g.fillRoundedRectangle(a.withHeight(26),5);
            }
        }
        g.setOpacity(1);g.drawImageAt(grain,0,0);
        for(auto b:{top,foot}) for(int x:{13,getWidth()-14}) for(int y:{b.getY()+13,b.getBottom()-13})
            if(x<getWidth()-20 || y<getHeight()-20) skin::screw(g,R(15,15).withCentre({float(x),float(y)}));
        drawBrand(g);drawFoot(g);
        text(g,layers.withHeight(bar).withTrimmedLeft(12).withTrimmedRight(compact||fold?122:68).toFloat(),
             compact||fold?"LAYERS":"LAYERS  (8)",16,ivory,Justification::centredLeft,true,.035f);
        separator(g,layers.getX()+3,layers.getY()+bar,layers.getRight()-4,false);
        for(int i=0;i<8;++i) {
            auto r=rows[i].toFloat();
            auto colour=accents[state.slots[i].family];
            skin::panel(g,r,6,false);
            if(i==chosen) {
                for(int n=4;n>0;--n) {
                    g.setColour(colour.withAlpha(.052f*n));g.drawRoundedRectangle(r.expanded(n*.7f),6,1.5f);
                }
                g.setColour(colour.withAlpha(.12f));g.fillRoundedRectangle(r,6);
                g.setColour(colour);g.drawRoundedRectangle(r,6,1.25f);
            }
            auto stripe=r.withWidth(6);
            g.setGradientFill(ColourGradient(colour.brighter(.35f),stripe.getTopLeft(),colour.darker(.42f),stripe.getBottomLeft(),false));
            g.fillRoundedRectangle(stripe,2.5f);
        }
        if(!flow.isEmpty()) drawGraph(g);
        if(!edit.isEmpty()) {
            auto name=String(names[state.slots[chosen].family]).toUpperCase();
            auto r=edit.withHeight(bar).withTrimmedLeft(21).withTrimmedRight(184).toFloat();
            text(g,r,name+String::fromUTF8("  ·  LAYER ")+index(chosen),20,ivory,Justification::centredLeft,true,.05f);
            for(int i=0;i<4;++i) if(!groupsBoxes[i].isEmpty())
                text(g,groupsBoxes[i].withHeight(26).reduced(9,0).toFloat(),String(groups[i]).toUpperCase(),14,ivory,Justification::centredLeft,true,.03f);
        }
    }
};
}
namespace mc {
juce::AudioProcessorEditor* Processor::createEditor(){ return new ui::Editor(*this); }
}
