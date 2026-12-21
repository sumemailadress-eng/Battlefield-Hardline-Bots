typedef struct ServiceTrip {
    void *helper,*patient,*body,*vehicle;
    ULONGLONG until,check;
    int kind,used;
} ServiceTrip;
static ServiceTrip service[MAX_BOTS];
typedef struct ReviveFollowup {
    void *patient, *body;
    ULONGLONG at, movingSince, next;
    float origin[3],site[3];
} ReviveFollowup;
static ReviveFollowup revives[MAX_BOTS];
typedef struct NativeRevive {
    void *player,*medic;
    ULONGLONG offered,accepted,credited;
} NativeRevive;
static NativeRevive nativeAid[MAX_BOTS];
static CallHook aidObservers[3];

// Observe the same gameplay notifications consumed by the Hardline scorer.
static void aid_notice(void *msg,unsigned type,const char *name)
{
    typedef void (*Notice)(void*,unsigned,const char*);
    ((Notice)(H->image+0xb0d800))(msg,type,name);
    void *patient=NULL,*medic=NULL;
    if(type==0x69596737u){
        patient=FIELD(msg,0x28,void*);
        medic=FIELD(msg,0x38,void*);
    }else if(type==0x25b72903u || type==0x942685a2u){
        void *gc=*(void**)(H->image+RVA_SERVER_GAME_CONTEXT);
        void *pm=gc?FIELD(gc,OFF_GC_PLAYER_MANAGER,void*):NULL;
        unsigned id=FIELD(msg,0x30,unsigned);
        if(!pm || id>=FIELD(pm,0x10,unsigned))return;
        void **players=FIELD(pm,0x928,void**);
        patient=players?players[id]:NULL;
    }
    if(!patient)return;
    for(int i=0;i<H->botCount;i++)if(H->bots[i]==patient){
        NativeRevive *r=nativeAid+i;
        if(r->player!=patient)*r=(NativeRevive){patient};
        if(type==0x69596737u){r->credited=now_ms();r->medic=medic;}
        else if(type==0x25b72903u)r->offered=now_ms();
        else r->accepted=now_ms();
        H->log("native aid: %s team %d patient %s",name,FIELD(patient,OFF_PLAYER_TEAM,int),(char*)patient+OFF_PLAYER_NAME);
        break;
    }
}
static void aid_start(void)
{
    static const unsigned eventSite[]={0x3f88cf,0x3f8ba9,0x3f8d79};
    int installed=0;
    for(int k=0;k<3;k++)
        if(hook_call(aidObservers+k,eventSite[k],0xb0d800,(void*)aid_notice,32+k))installed++;
    H->log("native aid: %d/3 notifications active",installed);
}

// A fallen player can be detached immediately. The old body is an identity
// token only. Never read it unless the game currently attaches that soldier.
typedef struct Casualty {
    void *player,*body;
    int team;
    float pos[3];
    ULONGLONG seen,down;
} Casualty;
static Casualty casualties[128];

static void sample_casualties(ULONGLONG now)
{
    static ULONGLONG next;
    if(now<next)return;
    next=now+100;
    for(int j=0;j<g_playerCount;j++){
        void *pl=g_players[j]; Casualty *c=casualties+j;
        int team=FIELD(pl,OFF_PLAYER_TEAM,int);
        if(c->player!=pl || c->team!=team)*c=(Casualty){pl,NULL,team};
        void *s=bot_soldier_raw(pl);
        if(player_in_vehicle(pl)){c->body=NULL;c->down=0;continue;}
        if(s && soldier_up(s)){
            c->body=s;c->seen=now;c->down=0;memcpy(c->pos,soldier_pos(s),12);
        }else if(c->body && !c->down && now-c->seen<500)c->down=now;
    }
}

static Casualty *casualty_for(void *pl,ULONGLONG t)
{
    if(bot_soldier_raw(pl))return NULL;
    for(int j=0;j<g_playerCount;j++){
        Casualty *c=casualties+j;
        if(c->player==pl && c->down && t-c->down<10000 && c->team==FIELD(pl,OFF_PLAYER_TEAM,int))return c;
    }
    return NULL;
}

static void service_reset(void)
{
    memset(casualties,0,sizeof casualties);
    memset(service,0,sizeof service);
    memset(revives,0,sizeof revives);
    memset(nativeAid,0,sizeof nativeAid);
}

static void revive_attempt(int i, ULONGLONG now)
{
    ServiceTrip *trip=service+i;
    if (trip->kind!=KIT_REVIVE || trip->until<=now || !trip->body || !player_present(trip->patient) ||
        (bot_soldier_raw(trip->patient) && (bot_soldier_raw(trip->patient)!=trip->body || soldier_up(trip->body)))) return;
    char name[128];
    H->log("revive: team %d %s assisting %s with %s slot %d",FIELD(trip->helper,OFF_PLAYER_TEAM,int),
        (char*)trip->helper+OFF_PLAYER_NAME,(char*)trip->patient+OFF_PLAYER_NAME,
        kit_asset_name(g_gear[i].asset,name,sizeof name),g_gear[i].slot);
    revives[i]=(ReviveFollowup){trip->patient,trip->body,now,0,now+250,{0}};
    memcpy(revives[i].site,g_gear[i].to,12);
    bot_outcome(i,"Revive attempt started",now);
}

static void revive_followup(int i, ULONGLONG now)
{
    ReviveFollowup *check=revives+i;
    if (!check->at || now<check->next) return;
    check->next=now+250;
    if (!player_present(check->patient)) { check->at=0;return; }
    void *body=bot_soldier_raw(check->patient);
    const char *result=NULL;
    if(body && body!=check->body && !player_vehicle(check->patient,NULL)){
        const float *q=soldier_pos(body);
        H->log("revive: new body after %llu ms, %.1f m from site",now-check->at,dist2d(q,check->site));
    }
    if (body && body!=check->body) result="Patient returned in a new body";
    else if (now-check->at>=10000) result="Revive unconfirmed";
    else if (body && soldier_health(body)>0 && soldier_takes_input(body) && !player_in_vehicle(check->patient)) {
        int j=0;
        while(j<H->botCount && H->bots[j]!=check->patient)j++;
        // Pseudo players can resume directly without a separate client acknowledgement.
        if(j==H->botCount || nativeAid[j].player!=check->patient || nativeAid[j].offered<check->at)return;
        const float *pos=soldier_pos(body);
        if (dist2d(pos,check->site)>5 || fabsf(pos[1]-check->site[1])>3) result="Patient returned away from revive site";
        else if (!check->movingSince) { check->movingSince=now;memcpy(check->origin,pos,12); }
        else if (dist2d(pos,check->origin)>=1.5f && dist2d(pos,check->origin)<20)
            result="Revive confirmed; patient moving";
    } else check->movingSince=0;
    if (result) { H->log("revive outcome: team %d %s %s",FIELD(check->patient,OFF_PLAYER_TEAM,int),(char*)check->patient+OFF_PLAYER_NAME,result); bot_outcome(i,result,now);check->at=0; }
}
// Only a bot receiving an active revive can acknowledge the prompt.
static unsigned revive_response(void *pl)
{
    if(!pl)return 0;
    for(int j=0;j<H->botCount;j++){
        ReviveFollowup *r=revives+j;
        if(!r->at || r->patient!=pl)continue;
        void *body=bot_soldier_raw(pl);
        if(body && (body!=r->body || soldier_up(body)))return 0;
        int i=0;while(i<H->botCount && H->bots[i]!=pl)i++;
        if(i==H->botCount || nativeAid[i].player!=pl || nativeAid[i].offered<r->at || nativeAid[i].accepted>=r->at)return 0;
        ULONGLONG elapsed=now_ms()-nativeAid[i].offered;
        if(elapsed<5000)return BTN_REVIVE_INPUT | ((elapsed%500)<200?BTN_REVIVE_ACCEPT:0);
    }
    return 0;
}

static int repair_exit(int i,void *vehicle,ULONGLONG t)
{
    ServiceTrip *s=service+i;
    return vehicle && s->vehicle==vehicle && s->helper==H->bots[i] && t<s->until && !s->used &&
           player_present(s->patient) && player_in_vehicle(s->patient)==vehicle;
}
static int repair_halt(int i,Bot *driver,void *vehicle,ULONGLONG t)
{
    static ULONGLONG scan[MAX_BOTS];
    if(!g_set.supplies)return 0;
    for(int j=0;j<H->botCount;j++) {
        ServiceTrip *s=service+j;
        if(s->vehicle!=vehicle || s->patient!=driver->player || s->until<=t || H->bots[j]!=s->helper) continue;
        if(s->used==2 && player_in_vehicle(s->helper)==vehicle) {
            bot_outcome(j,"Mechanic returned to crew vehicle",t);
            s->until=0;s->used=0;continue;
        }
        if (!bot_soldier(s->helper) && player_in_vehicle(s->helper)!=vehicle) {
            s->until=0;continue;
        }
        return 1;
    }
    if(t<scan[i] || g_drv[i].speed>1.5f)return 0;
    scan[i]=t+3000;
    float health=veh_hp_frac(vehicle);
    if(health<0.25f || health>0.82f)return 0;
    for(int j=0;j<H->botCount;j++){
        void *mate=H->bots[j];int slot;
        if(j==i || !mate || FIELD(mate,OFF_PLAYER_TEAM,int)!=FIELD(driver->player,OFF_PLAYER_TEAM,int) ||
           service[j].check>t || service[j].until>t || player_in_vehicle(mate)!=vehicle ||
           !kit_find_gadget(mate,KIT_REPAIR,&slot))continue;
        service[j]=(ServiceTrip){mate,driver->player,NULL,vehicle,t+15000,t+45000,KIT_REPAIR,0};
        return 1;
    }
    return 0;
}
static int field_service(int i,Bot *b,void *soldier,const float *pos,int team,ULONGLONG t)
{
    ServiceTrip *s=service+i; GearUse *gear=g_gear+i;
    if(help_busy(i,t) || b->doorId || b->openingUntil){
        if(s->kind==KIT_REVIVE && s->used && gear->kind==GS_GADGET && gear->support==KIT_REVIVE)
            gear->cancelled=1;
        return 0;
    }
    if(s->helper!=b->player || t>=s->until || !player_present(s->patient) ||
       FIELD(s->patient,OFF_PLAYER_TEAM,int)!=team)s->until=0;
    Casualty *lost=s->until && s->kind==KIT_REVIVE?casualty_for(s->patient,t):NULL;
    if(s->until && !s->vehicle && (lost ? lost->body!=s->body :
       (bot_soldier_raw(s->patient)!=s->body || (s->kind==KIT_REVIVE && soldier_up(s->body)))))s->until=0;
    if(s->until && s->vehicle && player_in_vehicle(s->patient)!=s->vehicle)s->until=0;
    if(!s->until && s->used){
        if(s->used==1 && gear->kind==GS_GADGET && gear->support==s->kind)gear->cancelled=1;
        s->used=0;
    }
    if(s->until && s->used==2)return 0;
    if(!s->until){
        if(t<s->check || gear->kind!=GS_NONE)return 0;
        s->check=t+550+(i%7)*50;
        if(soldier_health(soldier)<55)radio_line(b,"I'm hurt. Anyone nearby with first aid?");
        else if(g_fight[i].supplyBursts>=6)radio_line(b,"Could use an ammo can on my route.");
        int slot,revive=kit_find_gadget(b->player,KIT_REVIVE,&slot)!=NULL;
        int med=kit_find_gadget(b->player,KIT_MED,&slot)!=NULL,ammo=kit_find_gadget(b->player,KIT_AMMO,&slot)!=NULL;
        if(!g_set.supplies || t<gear->supplyNext || g_fight[i].state!=CS_IDLE)med=ammo=0;
        if(!revive && !med && !ammo)return 0;
        float best=1000;
        for(int j=0;j<g_playerCount;j++){
            void *pl=g_players[j];
            if(!pl || pl==b->player || FIELD(pl,OFF_PLAYER_TEAM,int)!=team || player_in_vehicle(pl))continue;
            void *body=bot_soldier_raw(pl);
            Casualty *fallen=!body && revive?casualty_for(pl,t):NULL;
            if(!body && !fallen)continue;
            float hp=body?soldier_health(body):0;int kind=0;
            if(revive && (fallen || !soldier_up(body)))kind=KIT_REVIVE;
            else if(hp>0 && hp<60 && med)kind=KIT_MED;
            else if(ammo && soldier_up(body)){
                for(int k=0;k<H->botCount;k++)if(H->bots[k]==pl && g_fight[k].supplyBursts>=6){kind=KIT_AMMO;break;}
            }
            if(!kind)continue;
            const float *q=fallen?fallen->pos:soldier_pos(body);float d=dist2d(pos,q),cost=d+(kind==KIT_REVIVE?0:32);
            if(d>18 || fabsf(pos[1]-q[1])>1.8f || cost>=best)continue;
            if(b->enemy && (kind!=KIT_REVIVE || d>.85f || fabsf(pos[1]-q[1])>.65f))continue;
            int claimed=0;
            for(int k=0;k<H->botCount;k++)if(k!=i && service[k].until>t && service[k].patient==pl)claimed=1;
            // A casualty can be next to a wall where the grid has no node.
            // At gadget range the body itself need not be walkable.
            int inReviveRange=kind==KIT_REVIVE && d<=.85f && fabsf(pos[1]-q[1])<.65f;
            if(claimed || (!inReviveRange && !foot_connector(pos,q)) ||
               (kind!=KIT_REVIVE && supply_near(team,kind,q,t)))continue;
            lost=fallen;best=cost;*s=(ServiceTrip){b->player,pl,lost?lost->body:body,NULL,t+9000,t+(kind==KIT_REVIVE?3500:13000),kind,0};
        }
        if(!s->until)return 0;
        char reply[96];
        snprintf(reply,sizeof reply,"%.32s, %s",(char*)s->patient+OFF_PLAYER_NAME,
                 s->kind==KIT_REVIVE?"I'm coming with my revive kit.":s->kind==KIT_MED?"bringing you first aid.":"bringing you an ammo can.");
        radio_line(b,reply);
    }
    const float *q=s->vehicle?veh_pos(s->vehicle):lost?lost->pos:soldier_pos(s->body);
    if (!q || dist2d(q,pos)>22 || fabsf(q[1]-pos[1])>2.6f || (b->enemy && !s->used && (s->kind!=KIT_REVIVE || dist2d(q,pos)>.85f))) {
        if (s->used==1 && gear->kind==GS_GADGET && gear->support==s->kind) gear->cancelled=1;
        s->until=0;return 0;
    }
    if(s->used && gear->kind==GS_NONE){
        if(s->vehicle){
            g_getIn[i].v=s->vehicle;g_getIn[i].by=s->patient;g_getIn[i].until=t+9000;g_getIn[i].logged=0;
            s->used=2;s->until=t+9000;
        }else {s->used=0;s->until=0;}
        return 0;
    }
    float reach=s->kind==KIT_REVIVE?0.85f:s->vehicle?3.2f:2.8f;
    if(!s->used && dist2d(pos,q)>reach){
        if(s->kind==KIT_REVIVE && !foot_connector(pos,q)){s->until=0;s->check=t+400;return 0;}
        steer_towards(b,soldier,q);
        if(s->kind==KIT_REVIVE && dist2d(pos,q)<3.0f){
            b->buttons&=~BTN_SPRINT;
            b->fwd*=0.55f;b->strafe*=0.55f;
        }
        b->why=s->vehicle?"approaching damaged vehicle":s->kind==KIT_REVIVE?"going to downed teammate":"bringing team supplies";return 1;
    }
    float point[3]={q[0],q[1]+(s->vehicle?0.7f:s->kind==KIT_REVIVE?0.25f:0),q[2]};
    if(!s->used)s->used=gear_support(i,b,pos,point,s->kind,t);
    if (s->used) {
        if (dist2d(q,pos)>reach+1.0f) gear->cancelled=1;
        memcpy(gear->to,point,12);gear_tick(i,b,soldier);return 1;
    }
    s->until=0;return 0;
}
