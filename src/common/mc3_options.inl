#include "kernel/memory.h"
#include <cstring>
#include "app/app.h"
#include "core/input.h"
#include <string>
namespace mc3 {
static std::atomic_bool inside{false};
static std::atomic_int pending{0};
static std::atomic_bool onGraphics{false};
static unsigned builtBank=0;
static uint32_t list=0,owner=0,first=0;
static constexpr uint32_t action=0x6d4300;
static uint32_t codes[20];
static std::u16string texts[20];
static int page=0,rows=0;
static void changeClock(TimeOfDay::Action key){
    if (!style) return;
    timeOfDay.adjust(key);
    ApplyStyle();
}
static std::string clockOption(int index,int dir){
    using T=TimeOfDay;
    static constexpr T::Action step[][2]={{T::PreviousMode,T::NextMode},{T::HourBack,T::HourForward},
        {T::MinuteBack,T::MinuteForward},{T::ShorterDay,T::LongerDay},{T::Noon,T::Noon}};
    if(dir){
        changeClock(step[index-38][dir>0]);
        app::Save();
    }
    const auto now=timeOfDay.displayedMinutes();
    auto digits=[](uint32_t n){return (n<10?"0":"")+std::to_string(n);};
    switch(index){
        case 38:
            if(!style && timeOfDay.mode!=T::Original) return "Clock   Inactive";
            return timeOfDay.mode==T::Original?"Clock   Original":timeOfDay.mode==T::Fixed?"Clock   Fixed":"Clock   Cycle 24h";
        case 39: return "Hour   "+digits(now/60);
        case 40: return "Minute   "+digits(now%60);
        case 41:
            if(timeOfDay.periodMinutes==1440) return "Day   Real time";
            return "Day   "+std::to_string(timeOfDay.periodMinutes)+" min";
        default: return "Set noon   12:00";
    }
}
static std::string option(int index,int dir=0){
    if(index>=38 && index<=42)return clockOption(index,dir);
    if(index==43){
        if(dir){
            vignette=uint32_t(std::clamp(int(vignette)+5*dir,0,100));
            vignetteStrength.store(vignette,std::memory_order_relaxed);
            app::Save();
        }
        if(!style)return "Vignette   Inactive";
        return vignette ? "Vignette   "+std::to_string(vignette)+"%" : "Vignette   Off";
    }
    if(index==37){
        if(dir){
            style = style ? 0u : 1u;
            ApplyStyle();
            app::Save();
        }
        return style ? "Style   Remaster" : "Style   Original";
    }
    if(index==30){
        if(dir){cruisePolice=!cruisePolice;app::Save();}
        return cruisePolice?"Cruise police   On":"Cruise police   Off";
    }
    if(index==36){
        if(dir){distance=std::clamp(int(std::min(distance,200u))+dir*25,50,200);app::Save();}
        return "Draw distance   "+std::to_string(distance)+"%";
    }
    if(index==21){
        int value=std::clamp(aiDifficulty,10u,300u);
        if(dir){value=std::clamp(value+dir*5,10,300);aiDifficulty=value;app::Save();}
        return "AI difficulty   "+std::to_string(value)+"%";
    }
    if(index==23 || index==24){
        auto& value=index==23?engineFire:shaderCache;
        if(dir){value=!value;app::Save();}
        return std::string(index==23?"Damage fire   ": "Disk shader cache   ")+(value?"On":"Off");
    }
    if(index==17 || index==18){
        auto& param=index==17?fov:speedFov;
        int limit=index==17?60:300;
        int value=std::min(param,uint32_t(limit));
        if(dir){
            value=std::clamp(value+dir*(index==17?1:10),0,limit);
            param=value;
            app::Save();
        }
        return index==17?"FOV offset   "+std::to_string(value-20)+" deg":
                         "Speed FOV   "+std::to_string(value)+"%";
    }
    if(index==19){
        if(dir){wheel=!wheel;app::Save();}
        return wheel?"Wheel LOD 0   On":"Wheel LOD 0   Off";
    }
    if(index==15 || index==16){
        auto& disabled=index==15?noArcade:noDamage;
        if(dir){disabled=!disabled;app::Save();}
        return std::string(index==15?"Arcade handling   ":"Car damage   ")+(disabled?"Off":"On");
    }
    if(index==12){
        if(dir){variable=!variable;app::Save();}
        return variable?"Logic   Variable":"Logic   Fixed";
    }
    if(index==11){
        auto& o=app::Get();
        int q=(aa==0 && texture==0 && reflection==0 && o.aniso==0)?0:
              (aa==1 && texture==1 && reflection==1 && o.aniso==4)?1:
              (aa==2 && texture==2 && reflection==2 && o.aniso==16)?2:-1;
        if(dir){
            q=q<0?1:(q+3+dir)%3;
            aa=texture=reflection=q;
            o.aniso=q==2?16:q==1?4:0;
            app::Save();
        }
        return std::string("Quality   ")+(q==0?"Low":q==1?"Medium":q==2?"High":"Custom");
    }
    int row=index;
    auto& o=app::Get();
    auto cycle=[&](int i,uint32_t& v,std::initializer_list<uint32_t> vals){
        if(!dir||row!=i)return;
        auto at=std::find(vals.begin(),vals.end(),v)-vals.begin();
        int len=int(vals.size());
        v=vals.begin()[(int(at)+len+dir)%len];
    };
    uint32_t mode=uint32_t(o.display_mode);
    cycle(0,mode,{0,1,2});
    o.display_mode=app::DisplayMode(mode);
    cycle(1,o.width,{0,1280,1600,1920,2560,3840});
    if(dir && row==1)o.height=o.width*9/16;
    cycle(2,o.render_percent,{50,75,100,125,150,175,200});
    cycle(3,texture,{0,1,2});
    cycle(4,reflection,{0,1,2});
    cycle(5,aa,{0,1,2});
    cycle(6,o.aniso,{0,2,4,8,16});
    auto& styleBlur=style ? blur : originalBlur;
    auto& styleStreak=style ? streak : originalStreak;
    cycle(7,styleBlur,{0,10,20,30,40,50,60,70,80,90,100});
    if(style && row==7 && dir) shutterStrength.store(blur,std::memory_order_relaxed);
    cycle(8,styleStreak,{0,10,20,30,40,50,60,70,80,90,100});
    cycle(9,o.fps_cap,{1,30,60,75,90,120,144,165,180,240,300,360,0});
    if(dir && row==10)o.vsync=!o.vsync;
    if(dir){app::Save();if(row<2)app::ApplyDisplay();}

    using std::to_string;
    const char* names[]={"Display","Resolution","Scale","Textures","Reflections","Edge AA","Anisotropy","Motion blur","Light streaks","FPS","VSync"};
    std::string values[]={mode==0?"Fullscreen":mode==1?"Borderless":"Window",
        o.width?to_string(o.width)+"x"+to_string(o.height):"Desktop",
        to_string(o.render_percent)+"%",texture==0?"Low":texture==1?"Normal":"Sharp",
        reflection==0?"Low":reflection==1?"Normal":"HD",aa==0?"Off":aa==1?"Soft":"High",
        o.aniso?to_string(o.aniso)+"x":"Normal",to_string(styleBlur)+"%",to_string(styleStreak)+"%",
        !o.fps_cap?"Max":o.fps_cap==1?"Monitor":to_string(o.fps_cap),o.vsync?"On":"Off"};
    return std::string(names[index])+"   "+values[index];
}
void Pad(int port,input::Pad& p){
    if(port)return;
    static unsigned held=0;
    unsigned keys=p.buttons|(p.analog[0]?256:0)|(p.analog[1]?512:0)|(p.analog[2]?1024:0)|(p.analog[3]?2048:0);
    unsigned press=keys&~held;
    held=keys;
    if(!paused)pausePressed=false;
    if(press){
        if(paused)pausePressed=true;
        else pressed=true;
    }
    static bool drain=false,drainB=false;
    if(!p.analog[1])drainB=false;
    if(drainB)p.analog[1]=0;
    if(!(keys&256))drain=false;
    if((inside||onGraphics) && (press&256)){pending=3;drain=true;}
    if(drain)p.analog[0]=0;
    if(!inside)return;
    static auto nextRepeat=std::chrono::steady_clock::now();
    const auto now=std::chrono::steady_clock::now();
    if(press&12)nextRepeat=now+std::chrono::milliseconds(400);
    if(press&512){pending=2;drainB=true;}
    else if(press&4)pending=-1;
    else if(press&8)pending=1;
    else if((keys&12) && now>=nextRepeat && !pending){
        pending=(keys&4)?-1:1;
        nextRepeat=now+std::chrono::milliseconds(135);
    }
    p.buttons&=~12;
    p.analog[1]=0;
}
// The guest list uses three banks, 16-byte rows and 12-byte column
// descriptors. Disabled columns have no string buffer (Xbox 0x348CC3).
static bool menuRange(uint64_t addr,uint64_t bytes){
    if(addr<mem::kUserLow || addr>UINT32_MAX || !bytes || bytes-1>UINT32_MAX-addr)return false;
    const auto last=addr+bytes-1;
    for(auto at=addr;at<=last;at=(at|uint64_t(mem::kPage-1))+1)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return true;
}
static uint32_t menuRoot(uint8_t* base){
    const auto manager=X86_MEM32(0x50f148);
    if(!menuRange(manager,16))return 0;
    const auto root=X86_MEM32(manager+12);
    return menuRange(root,0x100)?root:0;
}
static bool sameMenu(uint8_t* base){
    const auto root=menuRoot(base);
    return root && owner==X86_MEM32(root+12) && list==X86_MEM32(root+0xfc) &&
        menuRange(owner,0xdc) && menuRange(list,0x28c) && builtBank<3 &&
        X86_MEM32(list+0x248)+16ull*X86_MEM32(list+0x230)*builtBank==first;
}
struct MenuText { uint32_t dst,limit; };
static bool textBuffer(uint8_t* base,int slot,MenuText& out){
    if(slot<0 || slot>=rows || !menuRange(first,16ull*rows))return false;
    const auto columns=X86_MEM32(list+0x244);
    if(X86_MEM32(list+0x234)<3 || !menuRange(columns,36) || !X86_MEM16(columns+24))return false;
    const auto data=X86_MEM32(first+slot*16+8);
    if(!menuRange(data,20))return false;
    out={X86_MEM32(data+16),X86_MEM32(columns+28)};
    return out.limit && out.limit<=4096 && !(out.dst&1) && menuRange(out.dst,2ull*(out.limit+1));
}
static void label(uint8_t* base,int slot,const std::string& str){
    MenuText text;
    if(!textBuffer(base,slot,text))return;
    unsigned i=0;
    for(char c:str){if(i>=text.limit)break; X86_MEM16(text.dst+2*i)=uint8_t(c);++i;}
    X86_MEM16(text.dst+2*i)=0;
}
// The list rotates three banks on a dirty refresh. Keep the options
// bank and its column buffers, while preserving the native selection.
static void refresh(uint8_t* base){
    if(X86_MEM32(list+0x25c)!=builtBank)return;
    auto spare=X86_MEM32(list+0x258);
    if(spare>2 || spare==builtBank)return;
    X86_MEM32(list+0x25c)=spare;
    X86_MEM32(list+0x258)=builtBank;
    X86_MEM8(list+0x265)=1;
    X86_MEM8(list+0x264)=1;
}
static bool backupRows(uint8_t* base,bool save){
    static uint32_t destinations[20]{};
    MenuText targets[20];
    if(!sameMenu(base) || rows<2 || rows>20)return false;
    // Preflight every destination before changing any text or callback.
    for(int i=0;i<rows;i++){
        if(!textBuffer(base,i,targets[i]))return false;
        if(!save && (destinations[i]!=targets[i].dst || texts[i].size()>targets[i].limit))return false;
    }
    for(int i=0;i<rows;i++){
        auto dst=targets[i].dst;
        auto arg=list+0xec+16*i+8;
        if(save){
            destinations[i]=dst;
            auto text=reinterpret_cast<char16_t*>(base+dst);
            unsigned len=0;
            while(len<targets[i].limit && text[len])++len;
            texts[i].assign(text,len);
            codes[i]=X86_MEM32(arg);
        }else{
            std::memcpy(base+dst,texts[i].c_str(),2*(texts[i].size()+1));
            X86_MEM32(arg)=codes[i];
        }
    }
    inside=save;
    if(!save)refresh(base);
    return true;
}
static void update(uint8_t* base,int slot,int dir){
    // The guest owns the row count. Keep the page selector in the last slot.
    static constexpr int order[][5]={
        {37,0,1,9,10},{11,2,3,5,6},{4,36,19,7,8},{17,18,12,24,43},
        {15,16,21,30,23},{38,39,40,41,42}
    };
    static constexpr const char* section[]={"Display","Quality","World","Camera & time","Driving","Time of day"};
    constexpr int pages=sizeof(order)/sizeof(*order);
    const int nav=rows-1;
    auto item=[&](int i){return i>=0 && i<5?order[page][i]:-1;};
    if(dir && slot==nav)page=(page+pages+dir)%pages;
    else if(dir && slot==5)page=(page+pages-1)%pages;
    else if(dir && slot==6)page=0;
    else if(dir && slot==7)page=1;
    else if(dir && item(slot)<0){backupRows(base,false);return;}
    else if(dir)option(item(slot),dir);
    for(int i=0;i<rows;i++){
        const int index=item(i);
        label(base,i,i==nav?std::string(section[page])+"   < "+std::to_string(page+1)+" / "+std::to_string(pages)+" >":
              i==5?"Previous page":i==6?"Go to Display":i==7?"Go to Quality":
              index<0?"Back":option(index));
        X86_MEM32(list+0xec+16*i+8)=action+1+i;
    }
    refresh(base);
}
}
X86_EXTERN_FUNC(__imp__sub_0018D610);
X86_EXTERN_FUNC(__imp__sub_00348BE0);
X86_EXTERN_FUNC(__imp__sub_00163830);
X86_FUNC(sub_0018D610){
    using namespace mc3;
    inside=false;pending=0;onGraphics=false;rows=0;
    __imp__sub_0018D610(ctx,base);
    auto root=menuRoot(base);
    if(!root)return;
    owner=X86_MEM32(root+12);
    list=X86_MEM32(root+0xfc);
    if(!menuRange(owner,0xdc) || !menuRange(list,0x28c))return;
    unsigned bank=X86_MEM32(list+0x258);
    builtBank=bank;
    if(bank>2)return;
    int n=X86_MEM32(list+0x238+bank*4);
    int cap=X86_MEM32(list+0x230);
    // Tune Your Vehicle adds one row. The front end can append two more.
    if(n<5 || n>8 || n>=cap)return;
    const auto table=X86_MEM32(list+0x248);
    const auto columns=X86_MEM32(list+0x244);
    const auto count=X86_MEM32(list+0x234);
    const auto cells=X86_MEM32(list+0x24c);
    const auto index=uint64_t(cap)*bank+n;
    if(count<3 || count>4096 || !menuRange(columns,12ull*count) ||
       !X86_MEM16(columns+24) || !menuRange(table,16ull*(index+1)) ||
       !menuRange(uint64_t(cells)+8*index*count,8ull*count) || !menuRange(cells,8))return;
    // Validate the cell addresses written by the guest row constructor.
    for(unsigned i=0;i<count;i++){
        auto col=columns+12*i;
        if(!X86_MEM16(col))continue;
        const auto limit=X86_MEM32(col+4);
        const auto buffer=X86_MEM32(col+8);
        if(limit>4096 || !menuRange(buffer,2) ||
           !menuRange(buffer+2ull*(limit+1)*index,2ull*(limit+1)))return;
    }
    first=uint32_t(table+16ull*cap*bank);
    auto save=ctx;
    ctx.ecx=list;
    X86_PUSH32(2);X86_PUSH32(action);X86_PUSH32(0x163830);X86_PUSH32(owner);
    X86_PUSH32(0);X86_PUSH32(0);X86_PUSH32(n);X86_PUSH32(0x18da7b);
    __imp__sub_00348BE0(ctx,base);
    ctx=save;
    rows=n+1;
    label(base,n,"Graphics");
}
X86_FUNC(sub_00163830){
    using namespace mc3;
    auto arg=X86_MEM32(ctx.esp+4);
    if(rows && ctx.ecx==owner && arg>=action && arg<=action+rows){
        if(arg==action && !inside){pending=0;page=0;if(backupRows(base,true))update(base,0,0);}
        else if(arg!=action && inside && sameMenu(base)){pending=0;int i=int(arg-action-1);update(base,i,1);}
        ctx.esp+=8;
        return;
    }
    inside=false;
    __imp__sub_00163830(ctx,base);
}
namespace mc3 {
void MenuTick(uint8_t* base){
    timeOfDay.advance(TimeOfDay::Timer::now(),style && active && !paused && !inside);
    auto keys=timeHotkeys.exchange(0,std::memory_order_relaxed);
    const bool clockEdited=keys!=0;
    for(;keys;keys>>=4)changeClock(TimeOfDay::Action(keys&15));
    static bool clockLabelPending=false;
    if(clockEdited){
        app::Save();
        clockLabelPending=inside.load();
    }
    solarSample.store(timeOfDay.sample(style!=0),std::memory_order_relaxed);
    graphicsActive=false;
    if(!owner||!rows)return;
    if(!sameMenu(base)){
        inside=false;onGraphics=false;pending=0;owner=0;rows=0;return;
    }
    const auto slot=X86_MEM32(list+0x268+16*builtBank);
    const bool options=X86_MEM32(owner+0xd8)==7 &&
        X86_MEM32(list+0x238+4*builtBank)==uint32_t(rows);
    if(!options){
        if(inside)backupRows(base,false);
        inside=false;onGraphics=false;pending=0;return;
    }
    graphicsActive=true;
    // refresh() temporarily rotates the list away from builtBank. Do not
    // discard the input or exit graphics until the next bank is visible.
    if(X86_MEM32(list+0x25c)!=builtBank || slot>=unsigned(rows))return;
    onGraphics=slot==rows-1;
    const int d=pending.exchange(0);
    const bool redrawClock=clockLabelPending;
    clockLabelPending=false;
    if(!d){
        if(redrawClock && inside)update(base,slot,0);
        return;
    }
    if(!inside){
        if(d==3 && onGraphics){page=0;if(backupRows(base,true))update(base,0,0);}
        return;
    }
    if(d==2)backupRows(base,false);
    else update(base,slot,d==3?1:d);
}
}
