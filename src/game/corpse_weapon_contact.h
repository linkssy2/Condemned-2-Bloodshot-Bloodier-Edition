// Native weapon bodies retain their original shapes, callbacks and materials.
// This registry changes only their collision admission against verified corpses.
struct WeaponCorpseSupport {
    Character character;
    uint32_t object=0,body=0,raw=0,index=0;
};
struct WeaponContactRecord {
    uint32_t owner=0,object=0,body=0,raw=0,world=0,notifier=0;
    CorpseWeaponKind kind=CorpseWeaponKind::Thrown;
    bool ready=false,refreshing=false;
    std::array<WeaponCorpseSupport,4> support{};
    unsigned support_next=0;
};
std::mutex weapon_contact_mutex;
std::array<WeaponContactRecord,128> weapon_contacts{};

bool WeaponPickup(uint32_t projectile) {
    if(!Range(projectile,516))return false;
    const uint32_t object=kernel::R32(projectile+512);
    if(!Range(object,72)||(kernel::R16(object+70)&0x400))return false;
    const uint32_t metadata=kernel::R32(object+56);
    if(!Range(metadata,16))return false;
    const uint32_t item=kernel::R32(metadata+12);
    return Range(item,328)&&kernel::R32(item)==0x820354CC&&kernel::R32(item+4)==object;
}

bool WeaponOwnerFields(uint32_t owner,CorpseWeaponKind kind,uint32_t& object,
                       uint32_t& body,uint32_t& notifier) {
    if(kind==CorpseWeaponKind::Thrown) {
        if(!Range(owner,560)||kernel::R32(owner)!=0x820327AC||kernel::R8(owner+556)||kernel::R8(owner+244))return false;
        object=kernel::R32(owner+4);body=kernel::R32(owner+480);notifier=kernel::R32(owner+448);
    } else if(kind==CorpseWeaponKind::Dropped) {
        if(!Range(owner,32)||kernel::R32(owner)!=0x8203560C)return false;
        object=kernel::R32(owner+28);body=kernel::R32(owner+8);notifier=kernel::R32(owner+12);
        if(!Range(object,60))return false;
        const uint32_t metadata=kernel::R32(object+56);
        if(!Range(metadata,16))return false;
        const uint32_t item=kernel::R32(metadata+12);
        if(!Range(item,328)||kernel::R32(item)!=0x820354CC||kernel::R32(item+4)!=object||kernel::R32(item+324)!=owner)return false;
    } else return false;
    return Range(object,72)&&!(kernel::R16(object+70)&0x400);
}
bool WeaponIdentity(const WeaponContactRecord& r) {
    uint32_t object=0,body=0,notifier=0;
    if(!r.owner||!WeaponOwnerFields(r.owner,r.kind,object,body,notifier)||
       object!=r.object||body!=r.body||notifier!=r.notifier||!r.world||ServerWorld()!=r.world||
       !Range(body,24)||kernel::R32(body+8)||!kernel::R32(body+12)||
       (kernel::R8(body+1)&16)||!(kernel::R8(body+1)&1)||kernel::R32(body+16)!=r.raw||
       !Range(r.raw,0x1C0)||kernel::R32(r.raw+8)!=r.world||WalkRawOwner(r.raw)!=body)return false;
    const auto type=kernel::R8(r.raw+0xD8);const float inverse_mass=Float(r.raw+0x19C);
    return (type==2||type==4)&&std::isfinite(inverse_mass)&&inverse_mass>0&&
        Range(notifier,20)&&kernel::R32(notifier)==0x82009340&&
        kernel::R32(notifier+8)==r.raw&&kernel::R32(notifier+12)==
          (r.kind==CorpseWeaponKind::Thrown?0x824C3CF0u:0x824E7708u)&&kernel::R32(notifier+16)==r.owner;
}
bool WeaponRecord(uint32_t owner,CorpseWeaponKind kind,WeaponContactRecord& out) {
    {std::lock_guard lock(weapon_contact_mutex);for(const auto& r:weapon_contacts)
        if(r.owner==owner&&r.kind==kind){out=r;break;}}
    return out.owner&&WeaponIdentity(out);
}
bool WeaponCorpse(uint32_t body,uint32_t world,WeaponCorpseSupport& result) {
    if(!Range(body,24))return false;
    const uint32_t object=kernel::R32(body+8),raw=kernel::R32(body+16);
    if(!Range(object,360)||!DynamicBody(body,object,world)||WalkRawOwner(raw)!=body)return false;
    std::array<ProxyFollow,256> list;{std::lock_guard lock(state_mutex);list=proxies;}
    for(const auto& p:list) {
        const auto c=p.character;
        if(p.object!=object||p.world!=world||p.client_world!=World()||!c.fx||p.proxy!=Hitbox(c)||ServerObject(c)!=object)continue;
        const uint32_t index=kernel::R16(body+2),count=kernel::R32(kernel::R32(object+236)+8),array=kernel::R32(object+312);
        if(index>=count||kernel::R32(array+index*4)!=body)return false;
        for(uint32_t i=0;i<count;++i) {
            const uint32_t limb=kernel::R32(array+i*4);
            if(!DynamicBody(limb,object,world)||kernel::R16(limb+2)!=i)return false;
        }
        result={c,object,body,raw,index};return true;
    }
    return false;
}
bool SameWeapon(const WeaponContactRecord& a,const WeaponContactRecord& b) {
    return a.owner==b.owner&&a.kind==b.kind&&a.object==b.object&&a.body==b.body&&
        a.raw==b.raw&&a.world==b.world&&a.notifier==b.notifier;
}
bool CurrentWeaponRecord(const WeaponContactRecord& record) {
    std::lock_guard lock(weapon_contact_mutex);
    return std::any_of(weapon_contacts.begin(),weapon_contacts.end(),[&](const auto& r){return SameWeapon(r,record);});
}
struct WeaponBodyReference {
    Native& native;uint32_t body=0;
    ~WeaponBodyReference(){if(body)native.Call(0x82206F88,{kServerPhysics,body});}
};
bool RetainWeaponBody(Native& n,const WeaponContactRecord& record,WeaponBodyReference& reference) {
    std::lock_guard lock(weapon_contact_mutex);
    if(!std::any_of(weapon_contacts.begin(),weapon_contacts.end(),[&](const auto& r){return SameWeapon(r,record);})||!WeaponIdentity(record))return false;
    // Exact82206F60 only increments wrapper+12. It cannot invoke callbacks;
    // holding the registry lock prevents owner cleanup racing this acquisition.
    if(kernel::R32(record.body+12)==UINT32_MAX||n.Call(0x82206F60,{kServerPhysics,record.body})!=0)return false;
    reference.body=record.body;return true;
}
int WeaponCorpsePair(uint32_t a,uint32_t b) {
    if(!condemned2::RagdollChangesEnabled())return -1;
    if(a==b||a<16||b<16||!Range(a,32)||!Range(b,32))return -1;
    const uint32_t fa=kernel::R32(a+28),fb=kernel::R32(b+28);
    // Native system-ID and pinned-vs-pinned vetoes remain authoritative.
    if(((fa&0xFFFF0000)&&(fa&0xFFFF0000)==(fb&0xFFFF0000))||(fa&fb&0x20))return -1;
    WeaponContactRecord weapon;
    {std::lock_guard lock(weapon_contact_mutex);for(const auto& r:weapon_contacts)
        if(r.owner&&(r.ready||r.refreshing)&&(r.raw==a-16||r.raw==b-16)){weapon=r;break;}}
    if(!weapon.owner||!WeaponIdentity(weapon))return -1;
    const uint32_t raw=weapon.raw==a-16?b-16:a-16;
    const uint32_t body=WalkRawOwner(raw);WeaponCorpseSupport corpse;
    if(!body||!WeaponCorpse(body,weapon.world,corpse))return -1;
    static std::atomic<unsigned> reports{0};
    if(Trace()&&reports.fetch_add(1)<64)LOGR("weapon corpse: native pair admitted owner=%08X kind=%u weapon=%08X corpse=%08X limb=%08X",weapon.owner,unsigned(weapon.kind),weapon.body,corpse.object,corpse.body);
    return 1;
}
void PrepareWeaponCorpseTracking(Native& n,uint32_t world) {
    std::array<Character,256> list;{std::lock_guard lock(state_mutex);list=characters;}
    for(const auto c:list)if(c.fx)if(const uint32_t object=ServerObject(c)) {
        Grab g;g.character=c;g.object=object;g.world=world;g.client_world=World();g.physics=kServerPhysics;
        TrackProxy(n,g);
    }
}
bool RefreshWeaponContact(Native& n,const WeaponContactRecord& record) {
    if(!WeaponIdentity(record)||!Range(record.world,0x88)||kernel::R32(record.world+0x84))return false;
    if(condemned2::RagdollChangesEnabled())PrepareWeaponCorpseTracking(n,record.world);
    WeaponBodyReference retained{n};if(!RetainWeaponBody(n,record,retained))return false;
    struct RefreshScope {
        const WeaponContactRecord& record;bool finished=false;
        ~RefreshScope(){std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(SameWeapon(r,record)){if(finished)r.refreshing=false;else r={};break;}}
    } scope{record};
    {std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(SameWeapon(r,record)){r.refreshing=true;break;}}
    // Exact native per-entity update used by821E8430 after collision-info change.
    // No global group masks or other bodies' collision flags are modified.
    n.Call(0x82588F60,{record.world,record.raw,0,1});
    bool valid=CurrentWeaponRecord(record)&&WeaponIdentity(record)&&!kernel::R32(record.world+0x84);
    if(valid)n.Call(0x8258F050,{record.raw});
    valid=valid&&CurrentWeaponRecord(record)&&WeaponIdentity(record)&&!kernel::R32(record.world+0x84);
    {std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(SameWeapon(r,record)){r.refreshing=false;r.ready=valid;break;}}
    scope.finished=true;
    return valid;
}
void TickWeaponContacts(Native& n) {
    std::lock_guard physics_lock(physics_mutex);
    std::array<WeaponContactRecord,128> list;{std::lock_guard lock(weapon_contact_mutex);list=weapon_contacts;}
    for(const auto& r:list)if(r.owner) {
        if(!WeaponIdentity(r)) {
            std::lock_guard lock(weapon_contact_mutex);for(auto& current:weapon_contacts)if(SameWeapon(current,r)){current={};break;}
        } else if(!r.ready)RefreshWeaponContact(n,r);
    }
}
void ResetWeaponContacts(uint32_t world) {
    std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(r.world==world)r={};
}
