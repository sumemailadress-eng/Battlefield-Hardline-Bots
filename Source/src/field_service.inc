typedef struct ServiceTrip {
    void *helper,*patient,*body,*vehicle;
    ULONGLONG until,check;
    int kind,used;
} ServiceTrip;
static ServiceTrip service[MAX_BOTS];
typedef struct ReviveFollowup {
    void *patient, *body;
    ULONGLONG at, movingSince, next;
    float origin[3];
} ReviveFollowup;
static ReviveFollowup revives[MAX_BOTS];

static void service_reset(void)
{
    memset(service,0,sizeof service);
    memset(revives,0,sizeof revives);
}

static void revive_attempt(int i, ULONGLONG now)
{
    ServiceTrip *trip=service+i;
    if (trip->kind!=KIT_REVIVE || trip->until<=now || !trip->body || !player_present(trip->patient) ||
        bot_soldier_raw(trip->patient)!=trip->body || soldier_up(trip->body)) return;
    revives[i]=(ReviveFollowup){trip->patient,trip->body,now,0,now+250,{0}};
    bot_outcome(i,"Revive gadget used",now);
}

static void revive_followup(int i, ULONGLONG now)
{
    ReviveFollowup *check=revives+i;
    if (!check->at || now<check->next) return;
    check->next=now+250;
    if (!player_present(check->patient)) { check->at=0;return; }
    void *body=bot_soldier_raw(check->patient);
    const char *result=NULL;
    if (body && body!=check->body) result="Patient respawned in a new body";
    else if (now-check->at>=10000) result="Revive unconfirmed";
    else if (body && soldier_health(body)>0 && soldier_takes_input(body) && !player_in_vehicle(check->patient)) {
        const float *pos=soldier_pos(body);
        if (!check->movingSince) { check->movingSince=now;memcpy(check->origin,pos,12); }
        else if (dist2d(pos,check->origin)>=1.5f && dist2d(pos,check->origin)<20)
            result="Revive confirmed; patient moving";
    } else check->movingSince=0;
    if (result) { bot_outcome(i,result,now);check->at=0; }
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
    if(!g_set.supplies || help_busy(i,t) || b->doorId || b->openingUntil)return 0;
    if(s->helper!=b->player || t>=s->until || !player_present(s->patient) ||
       FIELD(s->patient,OFF_PLAYER_TEAM,int)!=team)s->until=0;
    if(s->until && !s->vehicle && (bot_soldier_raw(s->patient)!=s->body ||
       (s->kind==KIT_REVIVE && soldier_up(s->body))))s->until=0;
    if(s->until && s->vehicle && player_in_vehicle(s->patient)!=s->vehicle)s->until=0;
    if(!s->until && s->used){
        if(s->used==1 && gear->kind==GS_GADGET && gear->support==s->kind)gear->cancelled=1;
        s->used=0;
    }
    if(s->until && s->used==2)return 0;
    if(!s->until){
        if(t<s->check || gear->kind!=GS_NONE || gear->supplyNext>t || g_fight[i].state!=CS_IDLE)return 0;
        s->check=t+1400+(i%7)*110;
        if(soldier_health(soldier)<55)radio_line(b,"I'm hurt. Anyone nearby with first aid?");
        else if(g_fight[i].supplyBursts>=6)radio_line(b,"Could use an ammo can on my route.");
        int slot,revive=kit_find_gadget(b->player,KIT_REVIVE,&slot)!=NULL;
        int med=kit_find_gadget(b->player,KIT_MED,&slot)!=NULL,ammo=kit_find_gadget(b->player,KIT_AMMO,&slot)!=NULL;
        if(!revive && !med && !ammo)return 0;
        float best=1000;
        for(int j=0;j<g_playerCount;j++){
            void *pl=g_players[j];
            if(!pl || pl==b->player || FIELD(pl,OFF_PLAYER_TEAM,int)!=team || player_in_vehicle(pl))continue;
            void *body=bot_soldier_raw(pl);if(!body)continue;
            float hp=soldier_health(body);int kind=0;
            if(!soldier_up(body) && revive)kind=KIT_REVIVE;
            else if(hp>0 && hp<60 && med)kind=KIT_MED;
            else if(ammo && soldier_up(body)){
                for(int k=0;k<H->botCount;k++)if(H->bots[k]==pl && g_fight[k].supplyBursts>=6){kind=KIT_AMMO;break;}
            }
            if(!kind)continue;
            const float *q=soldier_pos(body);float d=dist2d(pos,q),cost=d+(kind==KIT_REVIVE?0:32);
            if(d>18 || fabsf(pos[1]-q[1])>1.8f || cost>=best)continue;
            int claimed=0;
            for(int k=0;k<H->botCount;k++)if(k!=i && service[k].until>t && service[k].patient==pl)claimed=1;
            if(claimed || !foot_connector(pos,q) || (kind!=KIT_REVIVE && supply_near(team,kind,q,t)))continue;
            best=cost;*s=(ServiceTrip){b->player,pl,body,NULL,t+9000,t+13000,kind,0};
        }
        if(!s->until)return 0;
        char reply[96];
        snprintf(reply,sizeof reply,"%.32s, %s",(char*)s->patient+OFF_PLAYER_NAME,
                 s->kind==KIT_REVIVE?"I'm coming with my revive kit.":s->kind==KIT_MED?"bringing you first aid.":"bringing you an ammo can.");
        radio_line(b,reply);
    }
    const float *q=s->vehicle?veh_pos(s->vehicle):soldier_pos(s->body);
    if (!q || dist2d(q,pos)>22 || fabsf(q[1]-pos[1])>2.6f || (b->enemy && !s->used)) {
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
    float reach=s->kind==KIT_REVIVE?1.55f:s->vehicle?3.2f:2.8f;
    if(!s->used && dist2d(pos,q)>reach){
        steer_towards(b,soldier,q);b->why=s->vehicle?"approaching damaged vehicle":s->kind==KIT_REVIVE?"going to downed teammate":"bringing team supplies";return 1;
    }
    float point[3]={q[0],q[1]+(s->vehicle?0.7f:s->kind==KIT_REVIVE?0.25f:0),q[2]};
    if(!s->used)s->used=gear_support(i,b,pos,point,s->kind,t);
    if (s->used) {
        if (dist2d(q,pos)>reach+1.0f) gear->cancelled=1;
        memcpy(gear->to,point,12);gear_tick(i,b,soldier);return 1;
    }
    s->until=0;return 0;
}
