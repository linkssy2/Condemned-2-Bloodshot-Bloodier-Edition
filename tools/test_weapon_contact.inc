namespace fixture {
constexpr uint32_t weapon_owner=0x6A000,weapon_model=0x6B000,weapon_body=0x6C000,weapon_raw=0x6D000,weapon_notifier=0x6E000;
constexpr uint32_t weapon_metadata=0x6F000,weapon_item=0x6F100,weapon_state=0x6F300,weapon_pickup=0x6F500;
constexpr uint32_t weapon_collision_input=0x6F800,weapon_property=0x6F900;
unsigned weapon_refreshes=0,weapon_wakes=0,weapon_closest=0;
bool weapon_refresh_critical=false,weapon_query_fail=false,weapon_query_recycle=false;
bool weapon_forget_refresh=false,weapon_throw_refresh=false,weapon_forget_query=false;
bool weapon_forget_wake=false,weapon_throw_query=false;
float weapon_distance=.25f;
std::array<float,3> weapon_point{0,0,0};
std::array<float,2> weapon_limb_distance{.25f,.25f};
CorpseWeaponKind weapon_kind=CorpseWeaponKind::Thrown;
uint32_t WeaponOwner(){return weapon_kind==CorpseWeaponKind::Thrown?weapon_owner:weapon_state;}
bool WeaponNativeCall(PPCContext&,uint32_t fn,const uint32_t* a,size_t count,uint64_t& result) {
    using namespace kernel;result=0;
    if(fn==0x82206F60) {
        Check(count==2&&a[0]==kServerPhysics,"native body references use authoritative physics API");
        if(a[1]==weapon_body)W32(weapon_body+12,R32(weapon_body+12)+1);
        else {const unsigned i=a[1]==serverbodies[0]?0:1;Check(a[1]==serverbodies[i],"query retains exact contacted limb");W32(serverbodies[i]+12,++refs[i+2]);}
        return true;
    }
    if(fn==0x82206F88&&a[1]==weapon_body){Check(R32(weapon_body+12)>1,"query/refresh weapon reference has no underflow");W32(weapon_body+12,R32(weapon_body+12)-1);return true;}
    if(fn==0x82588F60) {
        Check(count==4&&a[0]==serverworld&&a[1]==weapon_raw&&a[2]==0&&a[3]==1,"refresh only registered native weapon entity, original native filter update arguments");
        ++weapon_refreshes;
        Check(!IsRegisteredCorpseWeapon(WeaponOwner(),weapon_kind),"fallback remains enabled until targeted filter refresh completes");
        Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==(fail_bounds||!condemned2::RagdollChangesEnabled()?-1:1),"filter refresh reenters pure admission without physics lock recursion");
        if(weapon_refresh_critical)W32(serverworld+0x84,1);
        if(weapon_forget_refresh)ForgetCorpseWeaponBody(WeaponOwner(),weapon_kind);
        if(weapon_throw_refresh)throw std::runtime_error("native refresh fixture unwind");
        return true;
    }
    if(fn==0x8258F050) {
        Check(count==1&&a[0]==weapon_raw&&!R32(serverworld+0x84),"wake only refreshed registered weapon in safe world");
        ++weapon_wakes;if(weapon_forget_wake)ForgetCorpseWeaponBody(WeaponOwner(),weapon_kind);return true;
    }
    if(fn==0x82209468) {
        Check(count==5&&a[0]==kServerPhysics&&a[1]==weapon_body&&(a[2]==serverbodies[0]||a[2]==serverbodies[1]),"native closest shape query uses registered weapon and previously contacted authoritative limb");
        ++weapon_closest;
        for(unsigned i=0;i<3;++i)F(a[3]+i*4,weapon_point[i]);
        F(a[4],weapon_limb_distance[a[2]==serverbodies[0]?0:1]);
        if(weapon_query_recycle)W32(serverarray,serverbodies[1]);
        if(weapon_forget_query)ForgetCorpseWeaponBody(WeaponOwner(),weapon_kind);
        if(weapon_throw_query)throw std::runtime_error("native closest query fixture unwind");
        result=weapon_query_fail?1:0;return true;
    }
    return false;
}
void WeaponSetup(CorpseWeaponKind kind=CorpseWeaponKind::Thrown) {
    Check(std::none_of(weapon_contacts.begin(),weapon_contacts.end(),[](const auto& r){return r.owner!=0;}),"previous weapon registry cleaned up");
    WalkSetup();weapon_kind=kind;kernel::W32(walk_model+60,0); // No walking helper needed in these registry cases.
    weapon_refreshes=weapon_wakes=weapon_closest=0;weapon_refresh_critical=weapon_query_fail=weapon_query_recycle=false;
    weapon_forget_refresh=weapon_throw_refresh=weapon_forget_query=false;
    weapon_forget_wake=weapon_throw_query=false;
    weapon_distance=.25f;weapon_limb_distance={.25f,.25f};weapon_point={0,0,0};
    kernel::W32(weapon_owner,0x820327AC);kernel::W32(weapon_owner+4,weapon_model);
    kernel::W32(weapon_owner+448,weapon_notifier);kernel::W32(weapon_owner+480,weapon_body);kernel::W32(weapon_owner+512,weapon_pickup);
    kernel::W32(weapon_state,0x8203560C);kernel::W32(weapon_state+8,weapon_body);kernel::W32(weapon_state+12,weapon_notifier);kernel::W32(weapon_state+28,weapon_model);
    kernel::W32(weapon_model,0x820054D0);kernel::W8(weapon_model+16,1);kernel::W32(weapon_model+56,weapon_metadata);
    kernel::W32(weapon_metadata+12,weapon_item);kernel::W32(weapon_item,0x820354CC);
    kernel::W32(weapon_item+4,kind==CorpseWeaponKind::Thrown?weapon_pickup:weapon_model);kernel::W32(weapon_item+324,weapon_state);
    kernel::W32(weapon_pickup,0x820054D0);kernel::W8(weapon_pickup+16,1);kernel::W32(weapon_pickup+56,weapon_metadata);
    kernel::W8(weapon_body+1,1);kernel::W32(weapon_body+4,shapes[0]);kernel::W32(weapon_body+12,1);kernel::W32(weapon_body+16,weapon_raw);
    kernel::W32(weapon_raw+8,serverworld);kernel::W8(weapon_raw+0xD8,4);F(weapon_raw+0x19C,1.f);
    kernel::W32(weapon_raw+44,3);kernel::W32(weapon_raw+116,weapon_property);kernel::W32(weapon_raw+120,1);kernel::W32(weapon_raw+124,0x80000001);
    kernel::W32(weapon_property,0);kernel::W32(weapon_property+8,0);kernel::W32(weapon_property+12,weapon_body);
    kernel::W32(weapon_notifier,0x82009340);kernel::W32(weapon_notifier+4,0x8200932C);kernel::W32(weapon_notifier+8,weapon_raw);
    kernel::W32(weapon_notifier+12,kind==CorpseWeaponKind::Thrown?0x824C3CF0:0x824E7708);kernel::W32(weapon_notifier+16,WeaponOwner());
    kernel::W32(serverworld+108,weapon_collision_input);F(weapon_collision_input+4,.01f); // Native metres:1cm contact tolerance.
}
bool WeaponRegister(){auto c=Context(),before=c;const bool result=RegisterCorpseWeaponBody(c,WeaponOwner(),weapon_kind);Check(std::memcmp(&c,&before,sizeof c)==0,"registration preserves complete native caller context");return result;}
bool WeaponSupport(){auto c=Context(),before=c;const bool result=HasCorpseWeaponSupport(c,WeaponOwner(),weapon_kind);Check(std::memcmp(&c,&before,sizeof c)==0,"support shape query preserves complete native caller context");return result;}
void WeaponTouch(unsigned limb=0,bool ignored=false,bool reverse=false,const float* normal=nullptr){const float side[]{1,0,0};ObserveCorpseWeaponContact(WeaponOwner(),weapon_kind,reverse?serverbodies[limb]:weapon_body,reverse?weapon_body:serverbodies[limb],normal?normal:side,ignored);}
void WeaponEnd(){ForgetCorpseWeaponBody(WeaponOwner(),weapon_kind);Check(!IsRegisteredCorpseWeapon(WeaponOwner(),weapon_kind)&&!weapon_contacts[0].owner,"forget clears owner registration before native release");Check(kernel::R32(weapon_body+12)==1&&refs==std::array<unsigned,4>{1,1,1,1},"registry never owns extra native body references");End();}
void WeaponContacts() {
    for(const auto kind:{CorpseWeaponKind::Thrown,CorpseWeaponKind::Dropped}) {
        WeaponSetup(kind);Check(WeaponRegister(),"exact current weapon/notifier/body registers and refreshes");
        Check(IsRegisteredCorpseWeapon(WeaponOwner(),kind)&&weapon_refreshes==1&&weapon_wakes==1,"native solver becomes enabled only after refresh");
        Check(CorpseWeaponSolverHandlesBody(WeaponOwner(),kind,serverbodies[0])&&!CorpseWeaponSolverHandlesBody(WeaponOwner(),kind,bodies[0]),"accepted sweep bypass is specific to the authoritative target actually admitted by native solver");
        Check(WeaponRegister()&&weapon_refreshes==1,"repeated registration does not reapply callbacks or wake body");
        Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==1&&WeaponCorpsePair(serverraws[1]+16,weapon_raw+16)==1,"either native pair order admits verified dynamic corpse");
        Check(WeaponCorpsePair(raws[0]+16,weapon_raw+16)==-1&&WeaponCorpsePair(serverraws[0]+16,serverraws[1]+16)==-1,"client mirrors and unrelated original pairs are untouched");
        Check(!WeaponSupport()&&!weapon_closest,"broadphase admission alone never establishes support");
        WeaponTouch(0,true);Check(!WeaponSupport(),"native ignored contact cannot establish support");
        WeaponTouch();Check(WeaponSupport()&&weapon_closest==1,"actual side contact plus current shape distance preserves angled resting body");
        weapon_limb_distance[0]=1.f;Check(WeaponSupport(),"native contact tolerance metre-to-centimetre boundary accepted");
        weapon_limb_distance[0]=1.01f;Check(!WeaponSupport(),"separated shape returns normal native retirement");
        weapon_limb_distance[1]=.2f;WeaponTouch(1,false,true);Check(WeaponSupport(),"several native limb contacts retain remaining support when one separates");
        Check(!impulses&&!activations&&!unpins&&Near(Float(weapon_raw+0x19C),1.f),"resting admission does not alter mass, force, pinned mode or collision material");
        WeaponEnd();
    }
    WeaponSetup();kernel::W32(weapon_owner,0x820354CC);Check(!WeaponRegister()&&!weapon_refreshes,"wrong native owner class never registers");WeaponEnd();
    WeaponSetup(CorpseWeaponKind::Dropped);kernel::W32(weapon_item+324,0);Check(!WeaponRegister(),"dropped state requires exact item backlink");WeaponEnd();
    for(unsigned field:{0u,8u,12u,16u}){WeaponSetup();kernel::W32(weapon_notifier+field,0);Check(!WeaponRegister()&&!weapon_refreshes,"missing or foreign notifier keeps accepted fallback path");WeaponEnd();}
    WeaponSetup();kernel::W32(weapon_property+12,serverbodies[0]);Check(!WeaponRegister(),"raw native ownership backlink rejects recycled body");WeaponEnd();
    WeaponSetup();kernel::W32(weapon_body+8,weapon_model);Check(!WeaponRegister(),"model body cannot masquerade as standalone weapon body");WeaponEnd();
    WeaponSetup();kernel::W8(weapon_body+1,17);Check(!WeaponRegister(),"pinned weapon cannot gain dynamic solver exception");WeaponEnd();
    WeaponSetup();F(weapon_raw+0x19C,0);Check(!WeaponRegister(),"invalid motion mass rejected");WeaponEnd();
    WeaponSetup();kernel::W32(weapon_raw+8,world);Check(!WeaponRegister(),"foreign client world rejected");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before retirement transition");kernel::W8(weapon_owner+244,1);Check(!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind)&&WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"native retired projectile is immediately ineligible");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before body slot changes");kernel::W32(weapon_owner+480,serverbodies[0]);Check(!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"reused current body slot disables solver bypass");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before pickup removal");WeaponTouch();kernel::W32(weapon_owner+512,0);Check(!WeaponSupport(),"missing pickup cannot keep projectile alive");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before wrong pickup class");WeaponTouch();kernel::W32(weapon_item,0);Check(!WeaponSupport(),"foreign pickup class cannot prolong thrown lifetime");WeaponEnd();
    for(unsigned offset:{40u,69u,176u}){WeaponSetup();Check(WeaponRegister(),"register eligible weapon");kernel::W8(fx+offset,1);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"removed/player/local owner retains original weapon filtering");WeaponEnd();}
    WeaponSetup();Check(WeaponRegister(),"register before revival");WeaponTouch();kernel::W8(fx+70,0);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1&&!WeaponSupport(),"revived corpse loses admission and support");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before script hold");kernel::W32(fx+3912,bodies[0]);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"script-owned ragdoll preserves native filtering");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before partial pin");kernel::W8(serverbodies[1]+1,16);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"partial pinned articulation excluded");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register native self-filter case");kernel::W32(weapon_raw+44,0x20003);kernel::W32(serverraws[0]+44,0x20002);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"same nonzero native system ID veto preserved");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register native pinned filter case");kernel::W32(weapon_raw+44,0x23);kernel::W32(serverraws[0]+44,0x22);Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"both pinned native bit veto preserved");WeaponEnd();
    WeaponSetup();kernel::W32(serverworld+0x84,1);Check(!WeaponRegister()&&!weapon_refreshes&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"critical world queues host refresh, never a native deferred filter job");kernel::W32(serverworld+0x84,0);{auto c=Context();Native n(c);TickWeaponContacts(n);}Check(IsRegisteredCorpseWeapon(weapon_owner,weapon_kind)&&weapon_refreshes==1,"next safe frame completes pending exact refresh");WeaponEnd();
    WeaponSetup();weapon_refresh_critical=true;Check(!WeaponRegister()&&!weapon_wakes&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"world becoming critical prevents solver-enabled publication");kernel::W32(serverworld+0x84,0);weapon_refresh_critical=false;WeaponEnd();
    WeaponSetup();weapon_forget_refresh=true;Check(!WeaponRegister()&&!weapon_wakes&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"synchronous owner cleanup during native refresh cannot deadlock or republish registry");WeaponEnd();
    WeaponSetup();weapon_forget_wake=true;Check(!WeaponRegister()&&weapon_wakes==1&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"cleanup during native activation cannot publish readiness after retirement");WeaponEnd();
    WeaponSetup();weapon_throw_refresh=true;{bool threw=false;try{WeaponRegister();}catch(const std::runtime_error&){threw=true;}Check(threw&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind)&&WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1,"native refresh exception removes refreshing admission and balances owned reference");}WeaponEnd();
    WeaponSetup();fail_bounds=true;Check(WeaponRegister(),"body registry can register while corpse tracking unavailable");Check(WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1&&!CorpseWeaponSolverHandlesBody(WeaponOwner(),weapon_kind,serverbodies[0]),"untracked corpse keeps accepted sweep fallback and cannot receive physical motion with stale interaction proxy");WeaponEnd();
    for(float separation:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){WeaponSetup();Check(WeaponRegister(),"register malformed closest result");WeaponTouch();weapon_limb_distance[0]=separation;Check(!WeaponSupport(),"nonfinite native closest distance cannot prolong support");WeaponEnd();}
    WeaponSetup();Check(WeaponRegister(),"register closest query failure");WeaponTouch();weapon_query_fail=true;Check(!WeaponSupport(),"native no-point result returns original lifetime behavior");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register closest pose failure");WeaponTouch();weapon_point[1]=std::numeric_limits<float>::quiet_NaN();Check(!WeaponSupport(),"nonfinite closest point rejected");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register closest lifetime recheck");WeaponTouch();weapon_query_recycle=true;Check(!WeaponSupport(),"corpse body reuse during native query rejected after call");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register query cleanup reentry");WeaponTouch();weapon_forget_query=true;Check(!WeaponSupport()&&!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"synchronous owner cleanup during native query invalidates support without deadlock");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register query unwind");WeaponTouch();weapon_throw_query=true;{bool threw=false;try{WeaponSupport();}catch(const std::runtime_error&){threw=true;}Check(threw&&kernel::R32(weapon_body+12)==1&&refs==std::array<unsigned,4>{1,1,1,1},"query exception balances both native weapon and corpse references");}WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register malformed contact normal");const float invalid[]{0,0,0};WeaponTouch(0,false,false,invalid);Check(!WeaponSupport(),"malformed native contact cannot become support");WeaponEnd();
    WeaponSetup();Check(WeaponRegister(),"register before exact world reset");auto c=Context();c.r[3]=sim;BeforeCorpseContactSimulationReset(c,nullptr);Check(IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"unrelated world reset preserves weapon registration");c.r[3]=serversim;BeforeCorpseContactSimulationReset(c,nullptr);Check(!IsRegisteredCorpseWeapon(weapon_owner,weapon_kind),"exact native simulation teardown clears registry before body release");WeaponEnd();
}
}
