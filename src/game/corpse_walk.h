// Included beside the corpse registry: the added native body belongs only to
// this feature, while all contacted limbs remain owned by the original game.
struct WalkBody {
    uint32_t body=0,raw=0,world=0,client_world=0,player=0,model=0,simulation=0;
    Vec half,position;
};
struct WalkCreation {uint32_t shape=0,world=0,simulation=0,descriptor=0,body=0,raw=0;};
WalkBody walk_body;
std::atomic<uint32_t> walk_raw{0},walk_world{0};
std::atomic<bool> walk_enabled{false};
thread_local WalkCreation* walk_creation=nullptr;

// Exact pre-add point in native rigid-body creation. The body is identifiable
// before Havok inserts its broadphase proxy; group31 is NOT globally disabled.
bool RegisterWalkBody(uint32_t body,uint32_t descriptor) {
    auto* request=walk_creation;
    if(!request||descriptor!=request->descriptor)return false;
    // True skips ONLY the failed helper's world-add, letting native shape
    // ownership and pinned-body setup finish so normal removal can unwind it.
    if(request->body||!Range(body,24)||!Range(descriptor,64)||
       kernel::R32(descriptor)||kernel::R32(descriptor+8)!=request->shape||
       kernel::R8(descriptor+40)!=1||kernel::R8(descriptor+41)!=1||
       kernel::R32(descriptor+44)!=31||kernel::R32(descriptor+48)!=0)return true;
    const uint32_t simulation=kernel::R32(descriptor+52),raw=kernel::R32(body+16);
    if(simulation!=request->simulation||!Range(simulation,36)||kernel::R32(simulation+32)!=request->world||
       !Range(raw,0x1C0)||kernel::R32(body+8)||kernel::R32(body+12)!=1||
       !Range(request->world,0x88)||kernel::R32(request->world+0x84))return true;
    request->body=body;request->raw=raw;
    walk_world.store(request->world,std::memory_order_relaxed);
    walk_raw.store(raw,std::memory_order_release);
    return false;
}
uint32_t WalkRawOwner(uint32_t raw) {
    if(!Range(raw,0x1C0))return 0;
    const uint32_t entries=kernel::R32(raw+116),count=kernel::R32(raw+120),capacity=kernel::R32(raw+124)&0x3FFFFFFF;
    if(!count||count>64||count>capacity||!Range(entries,count*16))return 0;
    uint32_t owner=0;
    for(uint32_t i=0;i<count;++i)if(kernel::R32(entries+i*16)==0) {
        if(owner||kernel::R32(entries+i*16+8))return 0;
        owner=kernel::R32(entries+i*16+12);
    }
    return Range(owner,24)&&kernel::R32(owner+16)==raw?owner:0;
}
// No physics_mutex or native calls: this is invoked while Havok is filtering
// pairs, including reentrant calls made while TickWalk holds that mutex.
int WalkPair(uint32_t a,uint32_t b) {
    const uint32_t helper=walk_raw.load(std::memory_order_acquire);
    if(!helper||(a!=helper+16&&b!=helper+16))return -1;
    if(a==b||!condemned2::RagdollChangesEnabled()||!walk_enabled.load(std::memory_order_relaxed)||!Range(a,32)||!Range(b,32))return 0;
    const uint32_t world=walk_world.load(std::memory_order_relaxed),other=(a==helper+16?b:a)-16;
    if(!world||ServerWorld()!=world||!Range(helper,0x1C0)||kernel::R32(helper+8)!=world||
       !Range(other,0x1C0)||kernel::R32(other+8)!=world)return 0;
    const uint32_t fa=kernel::R32(a+28),fb=kernel::R32(b+28);
    if(((fa&0xFFFF0000)&&(fa&0xFFFF0000)==(fb&0xFFFF0000))||(fa&fb&0x20))return 0;
    const uint32_t body=WalkRawOwner(other),object=Range(body,24)?kernel::R32(body+8):0;
    if(!Range(object,360)||!DynamicBody(body,object,world))return 0;
    std::array<ProxyFollow,256> list;{std::lock_guard lock(state_mutex);list=proxies;}
    for(const auto& tracking:list) {
        const auto c=tracking.character;
        if(tracking.object!=object||tracking.world!=world||tracking.client_world!=World()||tracking.proxy!=Hitbox(c))continue;
        if(!c.fx||!Range(c.object,20)||kernel::R16(c.object+18)!=kernel::R16(object+18)||ServerObject(c)!=object)continue;
        const uint32_t index=kernel::R16(body+2),count=kernel::R32(kernel::R32(object+236)+8),array=kernel::R32(object+312);
        if(index>=count||kernel::R32(array+index*4)!=body)return 0;
        for(uint32_t i=0;i<count;++i) {
            const uint32_t limb=kernel::R32(array+i*4);
            if(!DynamicBody(limb,object,world)||kernel::R16(limb+2)!=i)return 0;
        }
        static std::atomic<unsigned> reports{0};
        if(Trace()&&reports.fetch_add(1)<32)LOGR("corpse walk: native pair admitted object=%08X body=%08X helper=%08X",object,body,helper);
        return 1;
    }
    return 0;
}
bool ReleaseWalk(Native& n) {
    walk_enabled=false;
    const WalkBody old=walk_body;
    if(old.body) {
        if(!Range(old.body,24)||kernel::R32(old.body+16)!=old.raw||!Range(old.raw,0x1C0))return false;
        const uint32_t attached=kernel::R32(old.raw+8);
        if(attached&&(!Range(attached,0x88)||kernel::R32(attached+0x84)))return false;
        // Native Remove handles an already-detached retained body as well.
        n.Call(0x82207590,{kServerPhysics,old.body});
        if(kernel::R32(old.raw+8))return false;
        walk_raw.store(0,std::memory_order_release);walk_world=0;
        walk_body={};
        n.Call(0x82206F88,{kServerPhysics,old.body});
    } else {walk_raw.store(0,std::memory_order_release);walk_world=0;}
    return true;
}
float WalkElapsed(Native& n) {
    const uint32_t timer=n.Call(0x826B49F0,{});
    if(!Range(timer,8))return 0;
    PPCContext q=n.original;q.r[1]=n.frame;kernel::W32(n.frame,uint32_t(n.original.r[1]));
    kernel::CallGuest(q,0x822D0C18,{timer});
    return float(q.f[1]);
}
bool WalkHull(uint32_t player,uint32_t& model,Vec& position,Vec& half) {
    if(!PlayerReady(player))return false;
    const uint32_t body=kernel::R32(player+216);
    if(!Range(body,324)||kernel::R32(body)!=0x82020CF8||kernel::R32(body+4)!=player)return false;
    model=kernel::R32(body+320);
    if(!Range(model,112)||kernel::R32(model)!=0x820054D0||kernel::R8(model+16)!=1||
       kernel::R16(model+18)!=UINT16_MAX||!(kernel::R16(model+70)&0x400)||!(kernel::R32(model+60)&0x20))return false;
    position=Vector(model+20);
    // 82206588 GetObjectDims reads these exact current half extents. Native
    // walking/crouching uses this model through 82307448 and collision resize.
    half=Vector(model+100);
    return Finite(position)&&Finite(half)&&half.x>0&&half.y>0&&half.z>0&&
        half.x<=250&&half.y<=250&&half.z<=250;
}
void WalkPose(uint32_t data,Vec position) {
    Put(data,position);Put(data+12,Vec{});Put(data+24,1.f);
}
void TickWalk(Native& n,uint32_t player,bool active) {
    std::lock_guard physics_lock(physics_mutex);
    active=active&&condemned2::RagdollChangesEnabled();
    if(walk_body.body&&!walk_enabled&&!ReleaseWalk(n))return;
    const uint32_t world=ServerWorld(),client_world=World();uint32_t model=0;Vec position,half;
    if(!active||!world||!client_world||!Range(world,0x88)||!WalkHull(player,model,position,half)) {
        ReleaseWalk(n);return;
    }
    if(kernel::R32(world+0x84))return;
    const float dt=WalkElapsed(n);
    if(!(dt>0&&dt<=.1f)||!std::isfinite(dt)){ReleaseWalk(n);return;}
    const Vec delta=position-walk_body.position;
    if(walk_body.body&&(walk_body.world!=world||walk_body.client_world!=client_world||
       walk_body.player!=player||walk_body.model!=model||!Same(walk_body.half,half)||
       Dot(delta,delta)>4*std::min(half.x,half.z)*std::min(half.x,half.z)))if(!ReleaseWalk(n))return;
    // Start tracking each admitted native corpse's authored interaction proxy
    // before the first push; rendering and later grabs then share its new pose.
    std::array<Character,256> list;{std::lock_guard lock(state_mutex);list=characters;}
    for(const auto c:list)if(c.fx)if(const uint32_t object=ServerObject(c)) {
        Grab candidate;candidate.character=c;candidate.object=object;candidate.world=world;
        candidate.client_world=client_world;candidate.physics=kServerPhysics;
        TrackProxy(n,candidate);
    }
    if(!walk_body.body) {
        Put(n.data,half);
        // The helper is keyframed (infinite motion mass); these finite shape
        // values do not alter any authored corpse's mass or collision material.
        const uint32_t shape=n.CallFloats(0x822087A0,{kServerPhysics,n.data},1.f,1000.f,0.f);
        if(!shape)return;
        WalkPose(n.data,position);
        const uint32_t simulation=kernel::R32(kernel::R32(0x82930764)+448);
        // CallGuest's0x50 linkage, native0xE0 frame, then descriptor+0x50.
        WalkCreation request{shape,world,simulation,n.frame-0xE0};walk_enabled=true;
        uint32_t body=0;
        {
            struct CreationScope {
                WalkCreation* old=walk_creation;
                explicit CreationScope(WalkCreation& request){walk_creation=&request;}
                ~CreationScope(){walk_creation=old;}
            } scope(request);
            body=n.CallFloats(0x82208AF8,{kServerPhysics,shape,n.data,1,31,0},0.f,0.f);
        }
        n.Call(0x82206DB8,{kServerPhysics,shape});
        if(!body||body!=request.body||!Range(body,24)||kernel::R32(body+16)!=request.raw||
           kernel::R32(request.raw+8)!=world||!(kernel::R8(body+1)&16)||kernel::R8(request.raw+0xD8)!=6) {
            walk_enabled=false;
            if(body){n.Call(0x82207590,{kServerPhysics,body});n.Call(0x82206F88,{kServerPhysics,body});}
            walk_raw=0;walk_world=0;return;
        }
        walk_body={body,request.raw,world,client_world,player,model,simulation,half,position};
        Report("native walking contact body created",model,body);
    }
    if(!Range(walk_body.body,24)||kernel::R32(walk_body.body+16)!=walk_body.raw||
       !Range(walk_body.raw,0x1C0)||kernel::R32(walk_body.raw+8)!=world){ReleaseWalk(n);return;}
    WalkPose(n.data,position);
    if(n.CallFloats(0x822075D8,{kServerPhysics,walk_body.body,n.data},dt)!=0){ReleaseWalk(n);return;}
    walk_body.position=position;
}
