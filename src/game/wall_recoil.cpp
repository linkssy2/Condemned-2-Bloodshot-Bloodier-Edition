#include "wall_recoil.h"
#include "melee_post_clip.h"
#include "melee_trace.h"
#include "common/input.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace {
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
bool TraceAllowed() {
    static const bool enabled=diag::Requested("C2_MELEE_TRACE");
    static std::atomic<unsigned> count{0};
    return enabled&&count.fetch_add(1)<512;
}
void Report(const char* reason,uint32_t body,uint32_t type=0,uint32_t clip=0) {
    if(TraceAllowed())LOGR("wall recoil: %s body=%08X type=%u clip=%u",reason,body,type,clip);
}
struct Event {uint32_t body=0,model=0;uint8_t tracker=255;uint64_t serial=0;bool used=false;uint32_t type=0,weapon_record=0;bool early_fx=false;};
void Trace(const char* reason,const Event& e,uint32_t context=0,uint32_t a=0,uint32_t b=0) {
    if(!TraceAllowed())return;
    const bool valid=Range(context,990);
    LOGR("wall recoil: %s body=%08X model=%08X tracker=%u serial=%llu context=%08X state=%u disabled=%u detail=%08X/%08X",
         reason,e.body,e.model,unsigned(e.tracker),static_cast<unsigned long long>(e.serial),context,
         valid?kernel::R32(context+632):UINT32_MAX,valid?unsigned(kernel::R8(context+989)):255u,a,b);
}
thread_local std::array<Event,3> attacks{};
thread_local Event impact;
thread_local uint64_t serial=0;
struct Withdrawal {Event event;uint32_t weapon=0,context=0,clip=UINT32_MAX;};
thread_local Withdrawal withdrawal;
struct ConditionalContact {
    Withdrawal hit;
    uint32_t manager=0,descriptor=0,stage=0,category=0,start_hi=0,start_lo=0;
};
thread_local ConditionalContact conditional_contact;
struct EarlyQuery {
    Event event, previous_impact;
    uint32_t frame;
    bool approved=false, dispatching=false, completed=false;
};
thread_local EarlyQuery* early_query=nullptr;
bool ConditionalState(uint32_t manager,uint32_t player,uint32_t context,ConditionalContact& out) {
    if(!Range(manager,84)||kernel::R32(manager+4)!=player||kernel::R32(manager+16)||
       kernel::R32(manager+24)!=848||kernel::R32(manager+32)!=848||
       kernel::R32(manager+36)!=14||kernel::R8(manager+44)||kernel::R32(manager+52)!=context||
       (kernel::R32(manager+40)!=0&&kernel::R32(manager+40)!=2))return false;
    const uint32_t descriptor=kernel::R32(manager+8),stage=kernel::R32(manager+12);
    if(!Range(descriptor,32))return false;
    const uint32_t rows=kernel::R32(descriptor+24),count=kernel::R32(descriptor+28);
    if(!count||count>64||!Range(rows,count*44)||stage<rows||(stage-rows)%44||
       (stage-rows)/44>=count||kernel::R32(stage)!=848||kernel::R8(stage+4))return false;
    const uint32_t category=kernel::R32(manager+28);
    if(category<=1||kernel::R32(descriptor+12)!=category)return false;
    bool post=false;
    for(uint32_t i=0;i<count;++i)if(kernel::R32(rows+i*44)==849) {
        // Native difficulty selection may choose any matching Post row. Every
        // candidate must use the ordinary body interface; native chooses it.
        if(kernel::R8(rows+i*44+4))return false;
        post=true;
    }
    if(!post)return false;
    out.manager=manager;out.descriptor=descriptor;out.stage=stage;out.category=category;
    out.start_hi=kernel::R32(manager+64);out.start_lo=kernel::R32(manager+68);
    return true;
}
bool EventAt(const PPCContext& ctx,Event& e) {
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Range(sp,1644))return false;
    e.body=kernel::R32(sp+1620);e.model=kernel::R32(sp+1628);e.tracker=kernel::R8(sp+1639);
    return e.body&&e.model&&e.tracker!=255;
}
bool Same(const Event& a,const Event& b) {return a.body==b.body&&a.model==b.model&&a.tracker==b.tracker;}
struct EarlyScope {
    EarlyQuery probe;
    EarlyScope(const Event& event,uint32_t frame):probe{event,impact,frame} {early_query=&probe;impact=event;}
    ~EarlyScope() {
        if(!probe.completed) {
            // An unwound probe cannot consume the later authored key or leave
            // a queued animation transition behind.
            if(conditional_contact.hit.event.serial==probe.event.serial)conditional_contact={};
            for(auto& event:attacks)if(Same(event,probe.event)&&event.serial==probe.event.serial)event=probe.event;
        }
        impact=probe.previous_impact;early_query=nullptr;
    }
};
void ApproveEarlyContact(const Event& event,const PPCContext& ctx) {
    if(early_query&&uint32_t(ctx.r[1])==early_query->frame&&Same(early_query->event,event)&&
       early_query->event.serial==event.serial)early_query->approved=true;
}
bool String(uint32_t at) {
    if(!at||!Range(at,1)||!kernel::R8(at))return false;
    for(uint32_t i=0;i<256;++i)if(!Range(at+i,1))return false;else if(!kernel::R8(at+i))return true;
    return false;
}

// Preserve the entire original guest stack window as well as the caller CPU.
// Data is above our call frame; even the larger lookup frame retains >13KB of
// validated native-callee headroom below it.
struct Native {
    PPCContext original;
    uint32_t low=0,frame=0,data=0;
    std::array<uint8_t,0x4050> saved{};
    explicit Native(const PPCContext& ctx,uint32_t extra=0):original(ctx) {
        const uint32_t sp=uint32_t(ctx.r[1]);
        if(extra<=0x800&&sp>=0x5000&&Range(sp-0x4050,0x4050)) {
            low=sp-0x4050;frame=(sp-0x400-extra)&~15u;data=frame+0x100;
            std::memcpy(saved.data(),kernel::g_base+low,saved.size());
        }
    }
    ~Native(){if(low)std::memcpy(kernel::g_base+low,saved.data(),saved.size());}
    explicit operator bool()const{return frame!=0;}
    uint32_t Call(uint32_t fn,std::initializer_list<uint32_t> args,double* fp=nullptr) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        const auto result=kernel::CallGuest(q,fn,args);if(fp)*fp=q.f[1];return uint32_t(result);
    }
};
bool Local(const Event& e,uint32_t& player,uint32_t& weapon,uint32_t& recoil,uint32_t& context,const char*& reason,bool hands=true) {
    reason="gate host input";
    if(!condemned2::InteractContextActive(false))return false;
    reason="gate game/body model";
    if(!Range(0x82936328,4)||!Range(0x829363E4,1)||
       kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4)||!Range(e.body,336)||
       kernel::R32(e.body+320)!=e.model)return false;
    player=kernel::R32(e.body+4);
    reason="gate player lifecycle";
    if(!Range(player,0xF74)||kernel::R32(player+216)!=e.body||kernel::R32(player+320)!=1||
       kernel::R32(player+376)||kernel::R32(player+0xF70)||kernel::R8(player+371)||kernel::R8(player+552))return false;
    reason="gate primary player";
    if(!Range(0x829343AC,4))return false;
    const uint32_t manager=kernel::R32(0x829343AC);
    if(!Range(manager,620))return false;
    uint32_t primary=0;for(unsigned off=604;off<620&&!primary;off+=4)primary=kernel::R32(manager+off);
    if(primary!=player)return false;
    const uint32_t camera=kernel::R32(player+208),input=kernel::R32(player+260),inventory=kernel::R32(player+200);
    reason="gate camera/input/inventory";
    if(!Range(camera,608)||kernel::R32(camera+604)||!Range(input,64)||kernel::R32(input+4)!=player||
       !kernel::R8(input+60)||!Range(inventory,476)||kernel::R32(inventory+464)==UINT32_MAX)return false;
    weapon=kernel::R32(inventory+472);
    reason="gate weapon ownership/hands";
    // 823B27D0 initializes these ownership links and caches AnimationProperty.
    if(!Range(weapon,584)||kernel::R32(weapon+20)!=player||kernel::R32(weapon+24)!=inventory||
       (hands&&kernel::R32(weapon+580)!=14))return false; // exact WEAP_Hands enum
    recoil=kernel::R32(player+268);
    reason="gate recoil ownership";
    if(!Range(recoil,168)||kernel::R32(recoil)!=0x8201EC04||kernel::R32(recoil+4)!=player||
       kernel::R32(recoil+40)!=e.model||!Range(kernel::R32(recoil+44),4))return false;
    context=0;
    for(unsigned off:{296u,304u,300u}) {
        const uint32_t c=kernel::R32(e.body+off);
        if(!Range(c,990)||kernel::R8(c+836)!=e.tracker)continue;
        reason="gate duplicate tracker";
        if(context)return false; // Never guess between duplicate tracker owners.
        context=c;reason="gate context state/model";
        if(kernel::R32(c+12)!=e.model||kernel::R32(c+632)>=14||kernel::R8(c+989)==2)return false;
    }
    reason="gate missing tracker";
    return context!=0;
}
void ResolveAttack(PPCContext& ctx,Event& e) {
    // The native server collider reads the MELEEATTACK key's named record Type.
    // Generic animation properties can legitimately report MAT_None for fists.
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Range(sp,1648))return;
    const uint32_t args=kernel::R32(sp+1644);
    if(!Range(args,20)||kernel::R32(args)<2||kernel::R32(args)>64){Trace("attack missing authored argument",e);return;}
    const uint32_t name=kernel::R32(args+16);
    if(!String(name)){Trace("attack invalid authored name",e);return;}
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason,false)){Trace(reason,e,context);return;}
    if(!Range(0x82967140,4)||!Range(0x82966CA8,4))return;
    const uint32_t arsenal=kernel::R32(0x82967140),db=kernel::R32(0x82966CA8);
    if(!Range(arsenal,4)||!Range(db,4))return;
    const uint32_t vt=kernel::R32(db);
    if(!Range(vt,256)||!Range(kernel::R32(vt+176),4))return;
    Native n(ctx);if(!n)return;
    e.weapon_record=kernel::R32(weapon+524);
    uint32_t record=n.Call(0x826C3450,{arsenal,name});
    if(!record) {
        if(!Range(kernel::R32(vt+112),4)||!Range(kernel::R32(vt+252),4))return;
        const uint32_t data=n.Call(0x826C2EC0,{arsenal,e.weapon_record,0});
        if(!Range(data,4))return;
        const uint32_t handle=n.Call(kernel::R32(vt+112),{n.data,db,data,name});
        if(!Range(handle,8))return;
        // Preserve the native returned attribute handle before the next call.
        const uint32_t a=kernel::R32(handle),b=kernel::R32(handle+4);
        kernel::W32(n.data+16,a);kernel::W32(n.data+20,b);
        record=n.Call(kernel::R32(vt+252),{db,n.data+16,0,0});
    }
    if(!Range(record,4)){Trace("attack authored record missing",e,context);return;}
    const uint32_t text=n.Call(kernel::R32(vt+176),{db,record,0x82094F7C,0,0x82091AD3});
    if(!String(text)){Trace("attack authored Type missing",e,context);return;}
    e.type=n.Call(0x826B7D90,{text});
    Trace("attack authored Type",e,context,e.type,record);
}
}

void BeginWallRecoilAttack(PPCContext& ctx,uint8_t*) {
    impact={};Event e;if(!EventAt(ctx,e))return;
    if(withdrawal.event.body==e.body)withdrawal={};
    if(conditional_contact.hit.event.body==e.body)conditional_contact={};
    ResolveAttack(ctx,e);
    Event* slot=nullptr;
    for(auto& a:attacks)if(Same(a,e)){slot=&a;break;}
    if(!slot)for(auto& a:attacks)if(!a.body){slot=&a;break;}
    if(!slot)slot=&attacks[serial%attacks.size()];
    e.serial=++serial;if(!e.serial)e.serial=++serial;*slot=e;
    // Query at the authored attack-start key, before the later impact FX key.
    // Reuse the game's complete camera/range/filter construction, and keep
    // damage/collider dispatch in the original callback that follows this hook.
    if(early_query||e.type<118||e.type>129||!e.weapon_record)return;
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason)||!Range(player+256,4))return;
    ConditionalContact state;
    if(!ConditionalState(kernel::R32(player+256),player,context,state)||
       kernel::R32(context+632)!=5||!kernel::R8(context+46))return;
    Native n(ctx);if(!n||!Range(0x82967140,4)||!Range(kernel::R32(0x82967140),4))return;
    if(n.Call(0x826C2D38,{kernel::R32(0x82967140),0x820208D0})!=e.weapon_record)return;
    // CallGuest supplies its 0x50 link area before the native 0x120 prologue.
    EarlyScope scope(e,n.frame-0x50-0x120);
    Trace("early native camera query",e,context,e.type);
    n.Call(0x823A62E0,{e.body});
}
bool CaptureWallRecoilAttack(PPCContext& ctx,uint8_t*) {
    impact={};Event e;if(!EventAt(ctx,e)||e.body!=uint32_t(ctx.r[3])){Trace("capture invalid event",e,0,uint32_t(ctx.r[1]),uint32_t(ctx.r[3]));return false;}
    for(const auto& a:attacks)if(Same(a,e)) {
        if(a.early_fx)return true;
        if(!a.used)impact=a;
        break;
    }
    Trace(impact.serial?"capture matched":"capture no matching episode",impact.serial?impact:e,0,uint32_t(serial),uint32_t(ctx.r[1]));
    return false;
}
void EndWallRecoilImpact(PPCContext& ctx) {
    if(early_query&&!early_query->completed&&uint32_t(ctx.r[1])==early_query->frame) {
        if(early_query->dispatching)for(auto& event:attacks)
            if(Same(event,early_query->event)&&event.serial==early_query->event.serial) {
                event.early_fx=true;
                if(TraceAllowed())LOGR("wall recoil: early impact FX completed body=%08X type=%u serial=%llu",
                    event.body,event.type,static_cast<unsigned long long>(event.serial));
            }
        early_query->completed=true;
    }
    impact={};
}
bool SkipEarlyWallMeleeEffect(PPCContext& ctx,uint8_t* base) {
    if(early_query&&uint32_t(ctx.r[1])==early_query->frame&&uint32_t(ctx.r[30])==early_query->event.body) {
        if(!early_query->approved)return true;
        bool current=false;
        for(const auto& event:attacks)if(Same(event,early_query->event)&&event.serial==early_query->event.serial&&event.used)current=true;
        if(!current)return true;
        early_query->dispatching=true;
    }
    TraceMeleeImpactEffect(ctx,base);
    return false;
}
bool MeleeImpactAttackEligible(PPCContext& ctx,uint8_t*,uint32_t body) {
    if(!impact.serial||impact.body!=body)return false;
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(impact,player,weapon,recoil,context,reason,false))return false;
    if(!impact.weapon_record||impact.weapon_record!=kernel::R32(weapon+524)||
       impact.type<118||impact.type>129)return false;
    Native n(ctx);if(!n)return false;
    // Exact title predicate reads the current record's MeleeWeapon bool.
    if(!n.Call(0x82302DB0,{weapon}))return false;
    n.Call(0x826E3430,{context,n.data});
    for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+i*8)!=i)return false;
    const uint32_t property=kernel::R32(weapon+580);
    return property>1&&kernel::R32(n.data+13*8+4)==property;
}
bool WallRecoilAttackEligible(PPCContext& ctx,uint8_t*,uint32_t body) {
    if(!impact.serial||impact.body!=body){Trace("gate missing captured episode",impact,0,body);return false;}
    uint32_t player=0,weapon=0,recoil=0,context=0;
    const char* reason="";
    if(!Local(impact,player,weapon,recoil,context,reason)){Trace(reason,impact,context);return false;}
    if(!Range(0x82967140,4)){Trace("gate arsenal global",impact,context);return false;}
    Native n(ctx);const uint32_t arsenal=kernel::R32(0x82967140);
    if(!n||!Range(arsenal,4)){Trace("gate native stack/arsenal",impact,context,uint32_t(ctx.r[1]),arsenal);return false;}
    const uint32_t unarmed=n.Call(0x826C2D38,{arsenal,0x820208D0});
    if(!unarmed||unarmed!=kernel::R32(weapon+524)){Trace("gate Unarmed record",impact,context,unarmed,kernel::R32(weapon+524));return false;}
    if(impact.weapon_record!=unarmed||impact.type<118||impact.type>129){Trace("gate authored attack Type",impact,context,impact.type,impact.weapon_record);return false;}
    n.Call(0x826E3430,{context,n.data});
    for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+i*8)!=i){Trace("gate native property layout",impact,context,i,kernel::R32(n.data+i*8));return false;}
    const uint32_t type=kernel::R32(n.data+9*8+4);
    Trace("gate current properties",impact,context,type,kernel::R32(n.data+13*8+4));
    return kernel::R32(n.data+13*8+4)==14;
}
static bool TryBlockedWallRecoil(PPCContext& ctx,uint8_t*,uint32_t body) {
    const Event e=impact;impact={}; // A captured impact is consumed even on rejection.
    if(!e.serial||e.body!=body)return false;
    Event* episode=nullptr;
    for(auto& a:attacks)if(Same(a,e)&&a.serial==e.serial&&!a.used){episode=&a;break;}
    if(!episode)return false;
    uint32_t player=0,weapon=0,recoil=0,context=0;
    const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason)){*episode={};Trace(reason,e,context);Report("ineligible",body);return false;}
    Native n(ctx);if(!n)return false;
    if(!Range(0x82967140,4)||!Range(0x829644D4,4)||!Range(0x829644F0,4))return false;
    const uint32_t arsenal=kernel::R32(0x82967140),models=kernel::R32(0x829644D4),model_api=kernel::R32(0x829644F0);
    if(!Range(arsenal,4)||!Range(models,4)||!Range(model_api,4))return false;
    const uint32_t unarmed=n.Call(0x826C2D38,{arsenal,0x820208D0});
    if(!unarmed||unarmed!=kernel::R32(weapon+524))return false;
    if(e.weapon_record!=unarmed||e.type<118||e.type>129)return false;
    // Do not interrupt any native recoil or its still-running cleanup timer.
    if(n.Call(0x82708310,{recoil+28})||n.Call(0x82382E80,{recoil})!=UINT32_MAX){Report("native recoil already active",body);return false;}
    const uint32_t vt=kernel::R32(model_api);
    if(!Range(vt,176)||!Range(kernel::R32(vt+172),4))return false;
    kernel::W32(n.data+160,UINT32_MAX);
    if(n.Call(kernel::R32(vt+172),{model_api,e.model,e.tracker,n.data+160})||kernel::R32(n.data+160)==UINT32_MAX)return false;
    n.Call(0x826E3430,{context,n.data});
    for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+i*8)!=i)return false;
    const uint32_t type=e.type,weapon_property=kernel::R32(n.data+13*8+4);
    // Native MAT_Backhand through MAT_RightUpperCut; excludes kick/block/taser.
    if(type<118||type>129||weapon_property!=14)return false;
    const uint32_t record=n.Call(0x826A5E70,{models,0x8203013C});
    if(!Range(record,4))return false;
    // Reproduce the four native selector groups; no hard-coded hand/clip index.
    n.Call(0x826E1458,{n.data});
    for(auto [group,value]:std::array<std::pair<uint32_t,uint32_t>,4>{{{0,632},{9,type},{13,weapon_property},{4,109}}})
        n.Call(0x826E16E8,{n.data,group,value});
    const uint32_t clip=n.Call(0x827083B0,{recoil+28,n.data});
    if(clip==UINT32_MAX){Report("native clip lookup failed",body,type,clip);return false;}
    double duration=0;n.Call(0x827084A0,{recoil+28,clip},&duration);
    if(!std::isfinite(duration)||duration<=0){Report("invalid native clip duration",body,type,clip);return false;}
    // Native forward wall contact selects DDIR_Front (109). This helper is
    // deliberately not a general collision/side/back recoil entry.
    episode->used=true;
    n.Call(0x82382B28,{recoil,record,clip});
    Report("native local BlockedRecoil",body,type,clip);
    return true;
}

bool TryWallRecoil(PPCContext& ctx,uint8_t* base,uint32_t body) {
    const Event e=impact;
    if(!e.serial||e.body!=body)return false;
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason,false)){impact={};return false;}
    // Preserve the complete authored fist recoil when the current model has it.
    if(kernel::R32(weapon+580)==14&&TryBlockedWallRecoil(ctx,base,body)){ApproveEarlyContact(e,ctx);return true;}
    impact={};
    Event* episode=nullptr;
    for(auto& a:attacks)if(Same(a,e)&&a.serial==e.serial&&!a.used){episode=&a;break;}
    if(!episode||e.type<118||e.type>129||!e.weapon_record||e.weapon_record!=kernel::R32(weapon+524))return false;
    Native n(ctx);if(!n)return false;
    if(!n.Call(0x82302DB0,{weapon}))return false;
    n.Call(0x826E3430,{context,n.data});
    for(unsigned i=0;i<18;++i)if(kernel::R32(n.data+i*8)!=i)return false;
    const uint32_t action=kernel::R32(n.data+4),category=kernel::R32(n.data+60),phase=kernel::R32(n.data+68);
    if(kernel::R32(n.data+108)!=kernel::R32(weapon+580))return false;
    const bool conditional=action==0&&kernel::R32(weapon+580)==14&&phase==848;
    if(action!=478&&!conditional)return false;
    if(!Range(0x829644F0,4))return false;
    const uint32_t api=kernel::R32(0x829644F0);if(!Range(api,4))return false;
    const uint32_t vt=kernel::R32(api);if(!Range(vt,176)||!Range(kernel::R32(vt+172),4))return false;
    kernel::W32(n.data+160,UINT32_MAX);
    if(n.Call(kernel::R32(vt+172),{api,e.model,e.tracker,n.data+160}))return false;
    const uint32_t clip=kernel::R32(n.data+160);if(clip==UINT32_MAX)return false;
    if(conditional) {
        ConditionalContact contact;
        if(!ConditionalState(kernel::R32(player+256),player,context,contact)||contact.category!=category)return false;
        if(early_query&&uint32_t(ctx.r[1])==early_query->frame) {
            // The early FX key must not be consumed for a Post that the current
            // model cannot actually play. The regular consumer rechecks later.
            Native proof(ctx,0x800);uint32_t post=UINT32_MAX,ms=0;
            if(!proof||proof.Call(0x82708310,{recoil+28})||proof.Call(0x82382E80,{recoil})!=UINT32_MAX||
               !ResolveMeleePostClip(proof,context,e.model,14,post,ms,clip)||kernel::R32(proof.data+60)!=category)return false;
        }
        contact.hit={e,weapon,context,clip};conditional_contact=contact;episode->used=true;
        ApproveEarlyContact(e,ctx);
        Report("queued conditional Main contact",body,e.type,clip);
        return true;
    }
    withdrawal={e,weapon,context,clip};episode->used=true;
    Report("queued native PostFire contact",body,e.type,clip);
    return true;
}

bool BeginSolidConditionalPost(PPCContext& ctx,uint8_t*) {
    const ConditionalContact pending=conditional_contact;
    if(!pending.hit.event.serial||uint32_t(ctx.r[31])!=pending.manager)return false;
    conditional_contact={}; // Only this manager's native update consumes it.
    const Withdrawal& hit=pending.hit;const Event& e=hit.event;
    const auto reject=[&](const char* reason){Trace(reason,e,hit.context);return false;};
    bool current=false;
    for(const auto& a:attacks)if(Same(a,e)&&a.serial==e.serial&&a.used){current=true;break;}
    if(!current)return reject("conditional episode changed");
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason)||weapon!=hit.weapon||context!=hit.context||
       kernel::R32(weapon+524)!=e.weapon_record||kernel::R32(player+256)!=pending.manager)return reject("conditional owner changed");
    ConditionalContact now;
    if(!ConditionalState(pending.manager,player,context,now)||now.descriptor!=pending.descriptor||
       now.stage!=pending.stage||now.category!=pending.category||now.start_hi!=pending.start_hi||now.start_lo!=pending.start_lo)
        return reject("conditional stage changed");
    if(kernel::R32(context+632)!=5||!kernel::R8(context+46))return reject("conditional context not playing");
    Native n(ctx,0x800);if(!n)return reject("conditional native stack");
    if(!Range(0x82967140,4)||!Range(kernel::R32(0x82967140),4)||
       n.Call(0x826C2D38,{kernel::R32(0x82967140),0x820208D0})!=e.weapon_record||
       !n.Call(0x82302DB0,{weapon}))return reject("conditional unarmed record changed");
    if(n.Call(0x82708310,{recoil+28})||n.Call(0x82382E80,{recoil})!=UINT32_MAX)return reject("conditional recoil already active");
    if(!Range(0x829644F0,4))return false;
    const uint32_t api=kernel::R32(0x829644F0);if(!Range(api,4))return false;
    const uint32_t vt=kernel::R32(api);if(!Range(vt,176)||!Range(kernel::R32(vt+172),4))return false;
    kernel::W32(n.data+160,UINT32_MAX);
    if(n.Call(kernel::R32(vt+172),{api,e.model,e.tracker,n.data+160})||kernel::R32(n.data+160)!=hit.clip)
        return reject("conditional clip changed");
    uint32_t post=UINT32_MAX,milliseconds=0;
    if(!ResolveMeleePostClip(n,context,e.model,14,post,milliseconds,hit.clip)||kernel::R32(n.data+60)!=now.category)
        return reject("conditional Post family unavailable");
    // No direct property/animation writes. The original update advances through
    // 82375498 and retains its native stage timing, selection and completion.
    Report("native conditional Main to Post",e.body,e.type,post);
    return true;
}

bool BeginSolidMeleePostFire(PPCContext& ctx,uint8_t*) {
    const Withdrawal pending=withdrawal;
    if(!pending.event.serial)return false;
    withdrawal={}; // This native weapon update consumes the contact once.
    const Event& e=pending.event;
    const auto reject=[&](const char* reason,uint32_t a=0,uint32_t b=0) {
        Trace(reason,e,pending.context,a,b);return false;
    };
    if(uint32_t(ctx.r[27])!=e.body||uint32_t(ctx.r[28])!=pending.weapon||
       uint32_t(ctx.r[16])!=pending.context)return reject("PostFire caller changed",uint32_t(ctx.r[27]),uint32_t(ctx.r[16]));
    if(!uint8_t(ctx.r[25]))return reject("PostFire disabled by weapon");
    bool current=false;
    for(const auto& a:attacks)if(Same(a,e)&&a.serial==e.serial&&a.used){current=true;break;}
    if(!current)return reject("PostFire episode changed");
    uint32_t player=0,weapon=0,recoil=0,context=0;const char* reason="";
    if(!Local(e,player,weapon,recoil,context,reason,false))return reject(reason);
    if(weapon!=pending.weapon||context!=pending.context||kernel::R32(weapon+524)!=e.weapon_record||
       !Range(e.body,1484))return reject("PostFire owner changed",weapon,context);
    // State5 is the observed first-person Fire context; state3 is the native
    // weapon-cancel caller. Other transitions keep their own cancellation.
    const uint32_t state=kernel::R32(context+632);
    if((state!=3&&state!=5)||!kernel::R8(context+46))return reject("PostFire context not playing",state,kernel::R8(context+46));
    for(unsigned offset:{1048u,1192u,1336u}) {
        if(kernel::R32(e.body+offset)!=0)return reject("PostFire request layout",offset,kernel::R32(e.body+offset));
        const uint32_t action=kernel::R32(e.body+offset+4);
        if(action!=0&&action!=1&&action!=478)return reject("PostFire other action requested",offset,action);
    }
    Native n(ctx,0x800);if(!n)return reject("PostFire native stack");
    const uint32_t controller=kernel::R32(player+256);
    if(!Range(controller,4)||n.Call(0x82373098,{controller}))return reject("PostFire body locked",controller);
    if(!n.Call(0x82302DB0,{weapon}))return reject("PostFire weapon not melee");
    if(n.Call(0x82708310,{recoil+28})||n.Call(0x82382E80,{recoil})!=UINT32_MAX)return reject("PostFire native recoil active");
    if(!Range(0x829644F0,4))return reject("PostFire model API global");
    const uint32_t api=kernel::R32(0x829644F0);if(!Range(api,4))return reject("PostFire model API",api);
    const uint32_t vt=kernel::R32(api);if(!Range(vt,176)||!Range(kernel::R32(vt+172),4))return reject("PostFire model API table",vt);
    kernel::W32(n.data+160,UINT32_MAX);
    if(n.Call(kernel::R32(vt+172),{api,e.model,e.tracker,n.data+160})||
       kernel::R32(n.data+160)!=pending.clip)return reject("PostFire current clip changed",pending.clip,kernel::R32(n.data+160));
    uint32_t post=UINT32_MAX,milliseconds=0;
    if(!ResolveMeleePostClip(n,context,e.model,kernel::R32(weapon+580),post,milliseconds)) {
        Report("native PostFire clip unavailable",e.body,e.type,pending.clip);return false;
    }
    // Exact native cancellation pair823B301C/3024: release Action requests,
    // reset only this emitting context. State2 forces native reselection and
    // playback on the next regular update. The original branch then requests
    // PostFire and performs both weapon-channel FX cleanups.
    n.Call(0x823AECE0,{e.body,0});
    n.Call(0x826E3260,{context});
    Report("native PostFire withdrawal",e.body,e.type,post);
    return true;
}
