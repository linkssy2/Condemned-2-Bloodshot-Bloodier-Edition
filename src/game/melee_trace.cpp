#include "melee_trace.h"
#include <atomic>
#include <array>
#include <bit>
#include <cstdlib>

namespace {
constexpr unsigned kMaxEvents=256;
std::atomic<unsigned> events{0};
thread_local unsigned event=0;
constexpr unsigned kMaxContacts=512;
std::atomic<unsigned> contacts{0};
thread_local unsigned contact=0;
std::atomic<unsigned> target_contacts{0};
struct Contact {uint32_t record=0,point=0;};
thread_local Contact pending_contact;
// Repeated physics callbacks for one stationary wall used the entire budget
// before the player reached the street props. Keep distinct target/attack
// identities instead of recording every solver iteration.
struct TargetKey {
    uint32_t owner=0,object=0,vtable=0,flags=0,clip=0,attack=0;
    uint16_t network=0;
    bool operator==(const TargetKey&)const=default;
};
thread_local std::array<TargetKey,64> recent_targets{};
thread_local unsigned recent_target_cursor=0;
bool Enabled() {
    static const bool enabled=diag::Requested("C2_MELEE_TRACE");
    return enabled;
}
bool Readable(uint32_t address,uint32_t size) {
    if(!address||!size||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
float Float(uint32_t address) { return std::bit_cast<float>(kernel::R32(address)); }
uint32_t CharacterProxyOwner(uint32_t object) {
    if(!Readable(0x829343AC,4))return 0;
    const uint32_t manager=kernel::R32(0x829343AC);
    if(!Readable(manager,5320))return 0;
    const uint32_t first=kernel::R32(manager+5116+196),last=kernel::R32(manager+5116+200);
    if(last<first||(last-first)%4||last-first>256*4||first==last||!Readable(first,last-first))return 0;
    for(uint32_t p=first;p<last;p+=4) {
        const uint32_t fx=kernel::R32(p);
        if(Readable(fx,2876)&&kernel::R32(fx)==0x82014E34&&kernel::R32(fx+2856)==object&&
           kernel::R32(fx+36)&&kernel::R32(fx+2872)==kernel::R32(fx+36))return kernel::R32(fx+36);
    }
    return 0;
}
uint32_t ServerInstance(uint32_t object) {
    if(!Readable(object,60))return 0;
    // Exact server conversion821C5F10: HOBJECT+56 -> metadata+12.
    const uint32_t metadata=kernel::R32(object+56);
    if(!Readable(metadata,16))return 0;
    const uint32_t instance=kernel::R32(metadata+12);
    return Readable(instance,8)&&kernel::R32(instance+4)==object?instance:0;
}
void TargetContact(PPCContext& ctx) {
    // Keep self contacts from exhausting observations before prop/corpse tests.
    if(target_contacts.load(std::memory_order_relaxed)>=kMaxContacts)return;
    const auto pending=pending_contact;pending_contact={};
    if(!Readable(pending.record,112))return;
    const uint32_t controller=kernel::R32(pending.record+108);
    if(controller<848||!Readable(controller-848,876)||kernel::R32(controller-848)!=0x82030FD4)return;
    const uint32_t owner=kernel::R32(controller+24),object=uint32_t(ctx.r[3]),sp=uint32_t(ctx.r[1]);
    if(!owner||kernel::R32(controller-844)!=owner||!object||object==owner||
       !Readable(sp,116)||!Readable(pending.point,12))return;
    const bool valid=Readable(object,240);
    const TargetKey key{owner,object,valid?kernel::R32(object):0,valid?kernel::R32(object+60):0,
        kernel::R32(pending.record+20),kernel::R32(pending.record+48),valid?kernel::R16(object+18):uint16_t(0)};
    for(const auto& old:recent_targets)if(old==key)return;
    recent_targets[recent_target_cursor++%recent_targets.size()]=key;
    const unsigned index=target_contacts.fetch_add(1,std::memory_order_relaxed);
    if(index>=kMaxContacts)return;
    const uint32_t instance=ServerInstance(object);
    LOGR("melee target: event=%u owner=%08X object=%08X vtable=%08X type=%u resource=%08X body=%08X group=%u tracker=%u clip=%u attack=%u point=(%.3f,%.3f,%.3f) normal=(%.3f,%.3f,%.3f) flags0=%08X net=%u instance=%08X class_vtable=%08X",
         index+1,owner,object,valid?kernel::R32(object):0,valid?unsigned(kernel::R8(object+16)):255u,
         valid&&kernel::R8(object+16)==1?kernel::R32(object+236):0,uint32_t(ctx.r[30]),kernel::R32(sp+100),
         unsigned(kernel::R8(pending.record+16)),kernel::R32(pending.record+20),kernel::R32(pending.record+48),
         Float(pending.point),Float(pending.point+4),Float(pending.point+8),Float(sp+104),Float(sp+108),Float(sp+112),
         key.flags,unsigned(key.network),instance,instance?kernel::R32(instance):0);
}
}

void TraceMeleeImpactEvent(PPCContext& ctx,uint8_t*) {
    if(!Enabled())return;
    const unsigned index=events.fetch_add(1,std::memory_order_relaxed);
    event=index<kMaxEvents?index+1:0;
    if(event)LOGR("melee trace: event=%u body=%08X native=MELEE_IMPACT_FX",event,uint32_t(ctx.r[3]));
}
void TraceMeleeImpactQuery(PPCContext& ctx,uint8_t*) {
    if(!Enabled()||!event)return;
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Readable(sp,0xF0)) {LOGR("melee trace: event=%u query stack unreadable",event);return;}
    const bool hit=(uint32_t(ctx.r[3])&255)!=0;
    LOGR("melee trace: event=%u query hit=%u flags=%08X start=(%.3f,%.3f,%.3f) end=(%.3f,%.3f,%.3f)",
        event,hit,kernel::R32(sp+0xD8),Float(sp+0xC0),Float(sp+0xC4),Float(sp+0xC8),Float(sp+0xCC),Float(sp+0xD0),Float(sp+0xD4));
    if(hit)LOGR("melee trace: event=%u contact object=%08X point=(%.3f,%.3f,%.3f) normal=(%.3f,%.3f,%.3f) polygon=(%08X,%08X)",
        event,kernel::R32(sp+0x7C),Float(sp+0x60),Float(sp+0x64),Float(sp+0x68),Float(sp+0x6C),Float(sp+0x70),Float(sp+0x74),kernel::R32(sp+0x80),kernel::R32(sp+0x84));
    const uint32_t object=hit?kernel::R32(sp+0x7C):0;
    if(Readable(object,240))LOGR("melee trace: event=%u object type=%u vtable=%08X flags=%04X/%04X resource=%08X flags0=%08X net=%u proxy_owner=%08X",
        event,unsigned(kernel::R8(object+16)),kernel::R32(object),unsigned(kernel::R16(object+68)),
        unsigned(kernel::R16(object+70)),kernel::R8(object+16)==1?kernel::R32(object+236):0,
        kernel::R32(object+60),unsigned(kernel::R16(object+18)),CharacterProxyOwner(object));
}
void TraceMeleeImpactSurface(PPCContext& ctx,uint8_t*) {
    if(Enabled()&&event)LOGR("melee trace: event=%u native surface=%u",event,uint32_t(ctx.r[3]));
}
void TraceMeleeImpactEffect(PPCContext& ctx,uint8_t*) {
    if(Enabled()&&event)LOGR("melee trace: event=%u impact FX dispatch weapon_record=%08X surface_record=%08X",event,uint32_t(ctx.r[3]),uint32_t(ctx.r[4]));
}

// Observe the actual native hand/weapon capsule independently of the camera's
// MELEE_IMPACT_FX ray. In particular, keep contacts whose world owner is null:
// the original callback subsequently rejects those before damage/FX handling.
void TraceMeleePhysicsContact(PPCContext& ctx,uint8_t*) {
    if(!Enabled())return;
    pending_contact=target_contacts.load(std::memory_order_relaxed)<kMaxContacts?
        Contact{uint32_t(ctx.r[9]),uint32_t(ctx.r[5])}:Contact{};
    const unsigned index=contacts.fetch_add(1,std::memory_order_relaxed);
    contact=index<kMaxContacts?index+1:0;
    if(!contact)return;
    const uint32_t record=uint32_t(ctx.r[9]);
    LOGR("melee contact: event=%u bodies=(%08X,%08X) record=%08X result=%08X",
         contact,uint32_t(ctx.r[3]),uint32_t(ctx.r[4]),record,uint32_t(ctx.r[8]));
    if(Readable(record,112)) {
        const uint32_t controller=kernel::R32(record+108);
        const uint32_t owner=Readable(controller,28)?kernel::R32(controller+24):0;
        const bool player=controller>=848&&Readable(controller-848,8)&&
            kernel::R32(controller-848)==0x82030FD4&&kernel::R32(controller-844)==owner;
        LOGR("melee contact: event=%u tracker=%u clip=%u attack=%u attacker_body=%08X controller=%08X owner=%08X server_player=%u",
             contact,unsigned(kernel::R8(record+16)),kernel::R32(record+20),kernel::R32(record+48),
             kernel::R32(record+76),controller,owner,unsigned(player));
    } else LOGR("melee contact: event=%u record unreadable",contact);
    const uint32_t point=uint32_t(ctx.r[5]),normal=uint32_t(ctx.r[6]);
    if(Readable(point,12)&&Readable(normal,12))
        LOGR("melee contact: event=%u point=(%.3f,%.3f,%.3f) input_normal=(%.3f,%.3f,%.3f)",
             contact,Float(point),Float(point+4),Float(point+8),Float(normal),Float(normal+4),Float(normal+8));
    else LOGR("melee contact: event=%u point/normal unreadable",contact);
}

void TraceMeleePhysicsResolved(PPCContext& ctx,uint8_t*) {
    if(!Enabled())return;
    TargetContact(ctx);
    if(!contact)return;
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Readable(sp,116)){LOGR("melee contact: event=%u resolved stack unreadable",contact);return;}
    LOGR("melee contact: event=%u resolved object=%08X other_body=%08X group=%u normal=(%.3f,%.3f,%.3f)",
         contact,uint32_t(ctx.r[3]),uint32_t(ctx.r[30]),kernel::R32(sp+100),Float(sp+104),Float(sp+108),Float(sp+112));
}
