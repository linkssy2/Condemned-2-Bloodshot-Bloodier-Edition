namespace fixture {
constexpr uint32_t walk_model=0x64000,walk_shape=0x65000,walk_handle=0x66000,walk_native=0x67000,walk_timer=0x68000;
constexpr uint32_t walk_property=0x69000;
unsigned walk_shapes=0,walk_handles=0,walk_creates=0,walk_removes=0,walk_keys=0;
bool walk_fail_shape=false,walk_fail_body=false,walk_skip_registration=false,walk_fail_key=false;
bool walk_bad_descriptor=false,walk_critical_creation=false;
uint8_t native_pair_result=0;
float walk_delta=1.f/60,walk_last_delta=0;
Vec walk_last_position;
bool WalkNativeCall(PPCContext& ctx,uint32_t fn,const uint32_t* a,size_t count,uint64_t& result) {
    result=0;
    using namespace kernel;
    if(fn==0x826B49F0){Check(count==0,"native SimulationTimer singleton ABI");result=walk_timer;return true;}
    if(fn==0x822D0C18){Check(count==1&&a[0]==walk_timer,"native timer elapsed float ABI");ctx.f[1]=walk_delta;return true;}
    if(fn==0x822087A0) {
        Check(count==2&&a[0]==kServerPhysics,"native box shape belongs to authoritative server physics");
        Check(Same(Vector(a[1]),Vector(walk_model+100)),"native current crouch/standing half extents passed without rescale");
        Check(ctx.f[1]==1&&ctx.f[2]==1000&&ctx.f[3]==0,"box mass density radius exact floating argument order");
        if(!walk_fail_shape){++walk_shapes;result=walk_shape;}return true;
    }
    if(fn==0x82208AF8) {
        Check(count==6&&a[0]==kServerPhysics&&a[1]==walk_shape&&a[3]==1&&a[4]==31&&a[5]==0,"native pinned helper create ABI");
        Check(ctx.f[1]==0&&ctx.f[2]==0,"native helper friction/restitution cannot add sticky or bouncing material");
        Check(walk_creation&&walk_creation->shape==walk_shape,"creation isolation request installed before native add");
        if(walk_fail_body)return true;
        ++walk_creates;++walk_handles;
        std::memset(HostPtr(walk_handle),0,24);W32(walk_handle+12,1);W32(walk_handle+16,walk_native);
        std::memset(HostPtr(walk_native),0,0x1C0);W8(walk_native+0xD8,4);
        const uint32_t descriptor=uint32_t(ctx.r[1])-0x50-0xE0+0x50;std::memset(HostPtr(descriptor),0,64);
        W32(descriptor+8,walk_shape);W8(descriptor+40,1);W8(descriptor+41,1);W32(descriptor+44,31);W32(descriptor+52,serversim);
        Check(descriptor==walk_creation->descriptor,"registration descriptor accounts for real CallGuest linkage and native frame");
        if(walk_bad_descriptor)W32(descriptor+44,30);
        if(walk_critical_creation)W32(serverworld+0x84,1);
        const bool skip_add=!walk_skip_registration&&RegisterWalkBody(walk_handle,descriptor);
        Check(skip_add==(walk_bad_descriptor||walk_critical_creation),"failed own registration bypasses only native world-add");
        if(!walk_skip_registration&&!skip_add)Check(walk_raw==walk_native&&walk_creation->body==walk_handle,"exact helper published before broadphase insertion");
        W32(walk_native+8,skip_add?0:serverworld);W32(walk_native+44,31);
        if(!walk_skip_registration&&!skip_add) {
            Check(WalkPair(walk_native+16,serverraws[0]+16)==(fail_bounds?0:1),"creation pair filter reenters without physics mutex deadlock and admits only tracked native corpse");
            Check(WalkPair(walk_native+16,raws[0]+16)==0,"creation never admits client mirror or foreign world");
        }
        if(walk_critical_creation)W32(serverworld+0x84,0);
        W32(walk_handle+4,walk_shape);W8(walk_handle+1,17);W8(walk_native+0xD8,6);
        ++walk_shapes;result=walk_handle;return true;
    }
    if(fn==0x82206DB8&&a[1]==walk_shape){Check(walk_shapes>0,"shape reference balanced");--walk_shapes;return true;}
    if(fn==0x82207590&&a[1]==walk_handle) {
        Check(count==2&&a[0]==kServerPhysics&&walk_handles==1,"remove only retained helper from server world");
        Check(!walk_enabled,"stop admission before native body removal");
        if(walk_raw)Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"native removal can reenter filter safely with admission disabled");
        W32(walk_native+8,0);++walk_removes;return true;
    }
    if(fn==0x82206F88&&a[1]==walk_handle) {
        Check(count==2&&a[0]==kServerPhysics&&walk_handles==1&&!R32(walk_native+8),"release helper only after native removal");
        --walk_handles;--walk_shapes;W32(walk_handle+12,0);return true;
    }
    if(fn==0x822075D8&&a[1]==walk_handle) {
        Check(count==3&&a[0]==kServerPhysics&&walk_handles==1,"keyframe exact owned server helper");
        Check(Near(float(ctx.f[1]),walk_delta),"keyframe interval uses native simulation delta, never host wall clock");
        Check(Near(Float(a[2]+24),1)&&Same(Vector(a[2]+12),{}),"walking hull remains axis aligned");
        walk_last_delta=float(ctx.f[1]);walk_last_position=Vector(a[2]);++walk_keys;result=walk_fail_key?60:0;return true;
    }
    return false;
}
void WalkSetup() {
    Check(!walk_body.body&&!walk_handles&&!walk_shapes,"prior walking case fully released all ownership");
    Reset();ServerPair();walk_creates=walk_removes=walk_keys=0;
    walk_fail_shape=walk_fail_body=walk_skip_registration=walk_fail_key=walk_bad_descriptor=walk_critical_creation=false;
    walk_delta=1.f/60;native_pair_result=0;
    kernel::W32(move,0x82020CF8);kernel::W32(move+4,player);kernel::W32(move+320,walk_model);
    kernel::W32(walk_model,0x820054D0);kernel::W8(walk_model+16,1);kernel::W16(walk_model+18,UINT16_MAX);
    kernel::W16(walk_model+70,0x400);kernel::W32(walk_model+60,0x20021);
    Put(walk_model+20,Vec{0,0,0});Put(walk_model+100,Vec{40,95,40});
    for(unsigned i=0;i<2;++i) {
        const uint32_t entry=walk_property+i*16;
        kernel::W32(serverraws[i]+116,entry);kernel::W32(serverraws[i]+120,1);kernel::W32(serverraws[i]+124,0x80000001);
        kernel::W32(entry,0);kernel::W32(entry+8,0);kernel::W32(entry+12,serverbodies[i]);
        kernel::W32(serverraws[i]+44,2);
    }
}
void WalkTick(){auto c=Context(),before=c;Native n(c);TickWalk(n,player,active);Check(std::memcmp(&c,&before,sizeof c)==0,"walking update preserves original CPU registers");}
void WalkEnd(){active=false;WalkTick();Check(!walk_body.body&&!walk_raw&&!walk_handles&&!walk_shapes,"walking helper body and shape references balanced");End();}
void WalkingContacts() {
    WalkSetup();WalkTick();Check(walk_creates==1&&walk_keys==1&&walk_body.body==walk_handle,"native current player hull creates one contact helper");
    Check(WalkPair(serverraws[1]+16,walk_native+16)==1,"reverse-order pair admits same eligible authoritative corpse");
    Check(WalkPair(serverraws[0]+16,serverraws[1]+16)==-1,"all original non-helper physics pairs remain untouched");
    Check(WalkPair(walk_native+16,walk_native+16)==0,"helper never collides with itself");
    for(uint8_t native:{uint8_t(0),uint8_t(1)}) {
        native_pair_result=native;auto c=Context();c.r[3]=walk_property+128;c.r[5]=walk_native+16;c.r[6]=serverraws[0]+16;
        auto expected=c;expected.r[11]=0x12345678;sub_821FE740(c,nullptr);
        Check(kernel::R8(walk_property+128)==1&&std::memcmp(&c,&expected,sizeof c)==0,"wrapper changes only native output bool and preserves original native register effects");
        c=Context();c.r[3]=walk_property+128;c.r[6]=walk_native+16;sub_821FE8B8(c,nullptr);
        Check(kernel::R8(walk_property+128)==0,"owned helper excluded from Havok ray queries");
        c=Context();c.r[3]=walk_property+128;c.r[6]=serverraws[0]+16;sub_821FE8B8(c,nullptr);
        Check(kernel::R8(walk_property+128)==native,"ordinary ray filter result unchanged");
    }
    for(float dt:{1.f/30,1.f/60,1.f/144}){walk_delta=dt;Put(walk_model+20,Vec{10,0,0});WalkTick();Check(Near(walk_last_delta,dt)&&walk_creates==1&&Near(walk_last_position.x,10),"walking follows native simulation time across supported frame rates");}
    Check(!impulses&&!activations&&!unpins&&Near(BodyMass(serverbodies[0]),10),"walking never applies synthetic impulses or changes corpse motion or mass");WalkEnd();
    for(unsigned offset:{40u,69u,176u}){WalkSetup();WalkTick();kernel::W8(fx+offset,1);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"removed/player/local player excluded from walking contact");WalkEnd();}
    WalkSetup();WalkTick();kernel::W8(fx+70,0);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"revived actor immediately excluded");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(fx+3912,bodies[0]);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"scripted held limb prevents contact override");WalkEnd();
    WalkSetup();WalkTick();kernel::W8(serverbodies[1]+1,16);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"partially pinned articulation excluded");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(serverobject+332,0);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"partial weightset excluded");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(walk_property+12,serverbodies[1]);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"stale raw ownership property rejected");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(serverraws[0]+120,65);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"native property enumeration remains bounded");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(serverarray,serverbodies[1]);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"recycled body index rejected");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(walk_native+44,0x2001F);kernel::W32(serverraws[0]+44,0x20002);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"original same system self-collision veto preserved");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(walk_native+44,0x3F);kernel::W32(serverraws[0]+44,0x22);Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"original both non-solid veto preserved");WalkEnd();
    WalkSetup();WalkTick();Put(walk_model+100,Vec{40,50,40});WalkTick();Check(walk_creates==2&&walk_removes==1,"crouch hull resize recreates exact native shape");WalkEnd();
    WalkSetup();WalkTick();Put(walk_model+20,Vec{1000,0,0});WalkTick();Check(walk_creates==2&&walk_removes==1,"teleport recreates at destination without sweeping bodies across level");WalkEnd();
    for(float dt:{0.f,-1.f,.2f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){WalkSetup();WalkTick();walk_delta=dt;WalkTick();Check(!walk_body.body&&walk_removes==1,"invalid or discontinuous simulation interval detaches helper");WalkEnd();}
    WalkSetup();walk_fail_shape=true;WalkTick();Check(!walk_body.body&&!walk_handles&&!walk_shapes,"shape creation failure keeps native scene unchanged");WalkEnd();
    WalkSetup();walk_fail_body=true;WalkTick();Check(!walk_body.body&&!walk_handles&&!walk_shapes,"body creation failure releases caller shape");WalkEnd();
    WalkSetup();walk_skip_registration=true;WalkTick();Check(!walk_body.body&&!walk_handles&&!walk_shapes,"missing creation registration refuses feature and unwinds ownership");WalkEnd();
    WalkSetup();walk_bad_descriptor=true;WalkTick();Check(!walk_body.body&&!walk_handles&&!walk_shapes&&!walk_raw,"invalid descriptor never inserts an unfiltered helper and unwinds detached native body");WalkEnd();
    WalkSetup();walk_critical_creation=true;WalkTick();Check(!walk_body.body&&!walk_handles&&!walk_shapes,"critical world during creation cannot queue an unsafe late add");WalkEnd();
    WalkSetup();WalkTick();kernel::W32(serverworld+0x84,1);active=false;WalkTick();Check(walk_body.body&&!walk_enabled&&!walk_removes,"critical native world defers removal while immediately disabling all helper contacts");kernel::W32(serverworld+0x84,0);WalkTick();Check(!walk_body.body&&walk_removes==1,"deferred cleanup completes once native world is safe");WalkEnd();
    WalkSetup();fail_bounds=true;WalkTick();Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"corpse with unavailable interaction tracking cannot be pushed into stale proxy state");WalkEnd();
    WalkSetup();walk_fail_key=true;WalkTick();Check(!walk_body.body&&walk_removes==1,"native keyframe failure detaches and releases helper");WalkEnd();
    WalkSetup();WalkTick();auto c=Context();c.r[3]=sim;BeforeCorpseContactSimulationReset(c,nullptr);Check(walk_body.body==walk_handle,"unrelated client simulation reset leaves server helper alone");c.r[3]=serversim;auto before=c;BeforeCorpseContactSimulationReset(c,nullptr);Check(!walk_body.body&&!walk_handles&&!walk_shapes&&std::memcmp(&c,&before,sizeof c)==0,"server teardown releases helper before native world destruction and preserves registers");WalkEnd();
    WalkSetup();WalkTick();kernel::W8(player+552,1);WalkTick();Check(!walk_body.body,"special animation context removes walking helper");WalkEnd();
}
}
