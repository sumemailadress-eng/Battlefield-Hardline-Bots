// Rescue uses the server's stationary hostage icons and per-player pickup awards.
// Track both rescuers independently until death, extraction, or a round reset.
#define MAX_HOSTAGES 4
static void *hostageIds[MAX_HOSTAGES];
static float g_hostage[MAX_HOSTAGES][3], g_hostageHome[MAX_HOSTAGES][3], g_extract[3];
static int g_hostageN, g_extractTeam, g_rescueSeen, g_extractVisible;
static ULONGLONG g_rescueAt;
static unsigned g_rescueCarries;

static int rescue_mode(void) { return strstr(g_levelKey, "Hostage") != NULL; }

typedef struct {
    void *life,*id;
    ULONGLONG since,sample,touch,awardUntil,coverReport;
    void *awardId;
    int carrier,score,kills;
    void *postId,*assigned,*escortId;
    ULONGLONG review,avoidPostUntil;
    float failedPost[3];
    int outer;
    float post[3],anchor[3],look;
    int stair,dir,street,roomDir,roomStep;
    int exitLane,exitStep,transfer;
    int lane,step,finished,guardRank,guardRoom;
    float approach[36][3],evacBest;
    int approachN,reverseStep;
    ULONGLONG evacProgress,reverseUntil;
    ULONGLONG evacPlan;int evacWp;
    int guideId,guideNext,failedGuide;float failedGuidePos[3];float guideGap;ULONGLONG guideAt;
    int inbound,corridor,indoor,roadStep;float bestGap;ULONGLONG advanceAt;
    float stance[3];void *stanceId;
    ULONGLONG stanceUntil;int stanceTry;
    int roomFailures;
    float failedRoom[3],entry[3],entryGoal[3];
    ULONGLONG entryUntil;
    int entryValid;
    ULONGLONG advanced;
    float remaining;
    ULONGLONG fenceSince,fenceRetry;
    float exitGap;
    ULONGLONG exitProgress,exitRetry;
    ULONGLONG roomUntil,roomRetry,landing;
    float roomGap;
    float gap;
    ULONGLONG progress,retry;
} RescueUse;
static RescueUse rescueUse[MAX_BOTS];
// A pickup award confirms an interaction side, even if the hostage
// indices are reordered next round. Forget observations on level change.
typedef struct {float home[3],point[3];int valid;} ReleaseSite;
static ReleaseSite releaseSites[8];
static unsigned releaseWrite;
static void remember_release(const float *home,const float *p){
    if(dist2d(home,p)>1.8f || fabsf(home[1]-p[1])>.8f)return;
    ReleaseSite *s=releaseSites+(releaseWrite++%8);
    memcpy(s->home,home,12);memcpy(s->point,p,12);s->valid=1;
}
typedef struct { void *id,*life; int bot; float last[3]; ULONGLONG dropped; } RescueRun;
static RescueRun rescueRun[MAX_HOSTAGES];
static ULONGLONG rescuePulse,rescueRead;
// Round wins change between Rescue lives even when the map never reloads.
static void *deployed[MAX_BOTS];
static int rescueWins=-1;
static ULONGLONG roundRead,roundFresh,rescueLoadedAt;
// Keep one-life deployment flags through a DLL replacement in this
// process only. Discard the handoff after one read or a round change.
static void rescue_save_lives(void){
    if(!rescue_mode() || rescueWins<0)return;
    char key[80],record[320],bits[MAX_BOTS+1];
    snprintf(key,sizeof key,"THUGBOT_LIVES_%lu_%d",(unsigned long)GetCurrentProcessId(),H->gamePort);
    for(int i=0;i<MAX_BOTS;i++)bits[i]=i<H->botCount && deployed[i] && deployed[i]==H->bots[i]?'1':'0';
    bits[MAX_BOTS]=0;
    snprintf(record,sizeof record,"%llu %d %s %s",(unsigned long long)now_ms(),rescueWins,g_levelKey,bits);
    SetEnvironmentVariableA(key,record);
}
static void rescue_load_lives(ULONGLONG t){
    char key[80],record[320],map[128],bits[129];
    unsigned long long saved;int wins;
    snprintf(key,sizeof key,"THUGBOT_LIVES_%lu_%d",(unsigned long)GetCurrentProcessId(),H->gamePort);
    DWORD len=GetEnvironmentVariableA(key,record,sizeof record);
    if(!len)return;
    SetEnvironmentVariableA(key,NULL);
    if(len>=sizeof record || sscanf(record,"%llu %d %127s %128s",&saved,&wins,map,bits)!=4 ||
       t<saved || t-saved>10000 || wins!=rescueWins || strcmp(map,g_levelKey) || strlen(bits)!=MAX_BOTS)return;
    int n=0;
    for(int i=0;i<H->botCount && i<MAX_BOTS;i++)if(bits[i]=='1' && H->bots[i]){
        deployed[i]=H->bots[i];n++;
    }
    H->log("rescue lives: restored %d deployments on reload",n);
}
static void rescue_round(ULONGLONG t){
    if(!rescue_mode() || t<roundRead)return;
    roundRead=t+200;
    char file[80];
    if(t>=rescuePulse){
        snprintf(file,sizeof file,"Thugbot_rescue.%d.watch",H->gamePort);
        FILE *w=fopen(file,"wb");
        if(w){fprintf(w,"%d",g_extractTeam?g_extractTeam:1);fclose(w);}
        rescuePulse=t+3000;
    }
    snprintf(file,sizeof file,"Thugbot_rescue.%d.round",H->gamePort);
    WIN32_FILE_ATTRIBUTE_DATA info;
    if(!GetFileAttributesExA(file,GetFileExInfoStandard,&info))return;
    FILETIME ft;GetSystemTimeAsFileTime(&ft);
    ULONGLONG stamp,clock;memcpy(&stamp,&info.ftLastWriteTime,8);memcpy(&clock,&ft,8);
    if(clock-stamp>40000000)return;
    FILE *f=fopen(file,"rb");if(!f)return;
    char key[128];int a,b;
    int ok=fscanf(f,"%127s%d%d",key,&a,&b);fclose(f);
    if(ok!=3 || _stricmp(key,g_levelKey) || a<0 || b<0 || a>100 || b>100)return;
    roundFresh=t+500;
    if(rescueWins!=a+b){
        // On a repeat of the same map the first score sample can still
        // belong to the previous match. The level reset already cleared
        // deployments. Preserve the lives spawned before the new 0-0 poll.
        int initialReset=rescueWins>0 && a+b==0 && t-rescueLoadedAt<5000;
        if(initialReset)H->log("rescue lives: initial score reset, keeping current deployments");
        if(rescueWins>=0 && !initialReset){
            memset(deployed,0,sizeof deployed);
            memset(rescueRun,0,sizeof rescueRun);
            memset(rescueUse,0,sizeof rescueUse);
        }
        int first=rescueWins<0;
        rescueWins=a+b;
        if(first)rescue_load_lives(t);
        H->log("rescue lives: score %d-%d",a,b);
    }
}
static void rescue_scores(ULONGLONG t){
    if(!g_extractTeam || !g_hostageN)return;
    char file[80];
    for(int h=0;h<g_hostageN;h++){
        RescueRun *r=rescueRun+h;
        if(r->id!=hostageIds[h])*r=(RescueRun){hostageIds[h]};
        if(r->bot){
            int k=r->bot-1;
            void *pl=k<H->botCount?H->bots[k]:NULL;
            const float *p=pl && bot_soldier(pl)==r->life && g_bot[k].alive &&
                FIELD(pl,OFF_PLAYER_TEAM,int)==g_extractTeam?player_pos(pl):NULL;
            if(p){memcpy(r->last,p,12);memcpy(g_hostage[h],p,12);}
            else {r->bot=0;r->dropped=t+18000;}
        }
        if(t<r->dropped)memcpy(g_hostage[h],r->last,12);
        else r->dropped=0;
    }
    snprintf(file,sizeof file,"Thugbot_rescue.%d.scores",H->gamePort);
    WIN32_FILE_ATTRIBUTE_DATA info;
    if(!GetFileAttributesExA(file,GetFileExInfoStandard,&info))return;
    FILETIME now;GetSystemTimeAsFileTime(&now);
    ULONGLONG stamp,clock;memcpy(&stamp,&info.ftLastWriteTime,8);memcpy(&clock,&now,8);
    if(clock-stamp>20000000 || stamp==rescueRead)return;
    FILE *f=fopen(file,"rb");if(!f)return;
    rescueRead=stamp;
    char line[256];
    while(fgets(line,sizeof line,f)){
        int score,kills,off=0;
        if(sscanf(line,"%d%d%n",&score,&kills,&off)!=2 || line[off]!='\t')continue;
        char *name=line+off+1;name[strcspn(name,"\r\n")]=0;
        for(int k=0;k<H->botCount;k++){
            void *pl=H->bots[k];RescueUse *u=rescueUse+k;
            if(!pl || !u->life || bot_soldier(pl)!=u->life || strcmp(name,(char*)pl+OFF_PLAYER_NAME))continue;
            // A dropped hostage can award points before the next Use tick.
            // Keep the award on this life and this hostage for two score polls.
            if(u->sample && t-u->sample<2500 && kills==u->kills &&
               score-u->score==250 && !u->carrier && u->assigned){
                u->awardUntil=t+1500;u->awardId=u->assigned;
            }
            if(u->awardUntil>=t && u->awardId && u->id==u->awardId && u->touch &&
               t-u->touch<2200 && !u->carrier){
                for(int h=0;h<g_hostageN;h++){
                    RescueRun *r=rescueRun+h;
                    if(r->id!=u->id || r->bot)continue;
                    const float *p=player_pos(pl);
                    if(!p || dist2d(p,g_hostage[h])>3 || fabsf(p[1]-g_hostage[h][1])>1.7f)continue;
                    u->awardUntil=0;u->awardId=NULL;
                    remember_release(g_hostageHome[h],p);
                    g_rescueCarries++;r->bot=k+1;r->life=u->life;r->dropped=0;memcpy(r->last,p,12);
                    H->log("rescue pickup: %s hostage %d award 250",name,h);
                }
            }
            u->score=score;u->kills=kills;u->sample=t;break;
        }
    }
    fclose(f);
}

static void rescue_scan(void)
{
    ULONGLONG t = now_ms();
    if (t - g_rescueAt < 500) return;
    g_rescueAt = t;
    int n = 0, ext = 0;
    void *ids[MAX_HOSTAGES]={0};
    float at[MAX_HOSTAGES][3]={0},home[MAX_HOSTAGES][3]={0};
    __try {
        void *root = (void *)(H->image + 0x3a1d8f0), *realm = *(void **)(H->image + 0x3590a58), *cls = root;
        EntFirst_t first = (EntFirst_t)(H->image + 0xd81f60); EntNextCls_t nextCls = (EntNextCls_t)(H->image + 0xd82b60);
        EntInt_t kind = (EntInt_t)(H->image + 0xf0bf50), teamB = (EntInt_t)(H->image + 0xf0ac40);
        for (int guard = 0; cls && guard < 64; guard++) {
            int seen = 0;
            for (void **node = (void **)first(cls, realm); node && seen < 400; node = (void **)*node, seen++) {
                void *e = (char *)node - 0xe8;
                float m[16] = { 0 };
                int k = kind(e), tb = teamB(e);
                (*(EntXf_t *)(*(char **)e + 0xd0))(e, m);
                if (!m[12] && !m[14]) continue;
                // Ignore inactive placeholders and team spawn icons. Match the
                // remaining hostages by identity even when two pass each other.
                if (k==0 && !tb && (*((unsigned char *)node+0x268)&8) && n<MAX_HOSTAGES) {
                    ids[n]=e;memcpy(at[n],m+12,12);at[n][1]-=.9f;
                    memcpy(home[n],at[n],12);
                    for(int h=0;h<g_hostageN;h++)if(hostageIds[h]==e){
                        memcpy(home[n],g_hostageHome[h],12);break;
                    }
                    n++;
                } else if (k == 14 && tb >= 1 && tb <= 2) { memcpy(g_extract, &m[12], 12); g_extractTeam = tb; ext = 1; }
            }
            cls = nextCls(root, cls);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    // Enumeration can change when a hostage disappears. Keep each
    // confirmed holder and recovery window with the original entity.
    RescueRun ordered[MAX_HOSTAGES]={0};
    for(int h=0;h<n;h++){
        for(int k=0;k<g_hostageN;k++)if(rescueRun[k].id==ids[h]){
            ordered[h]=rescueRun[k];break;
        }
    }
    memcpy(rescueRun,ordered,sizeof ordered);
    memcpy(hostageIds,ids,sizeof ids);memcpy(g_hostage,at,sizeof at);
    memcpy(g_hostageHome,home,sizeof home);g_hostageN=n;
    // Subsequent rounds can hide the exit until the first pickup.
    // Forget last round's holders, but keep surveying the two home
    // markers and score deltas so that first pickup is observable.
    if(g_extractVisible && !ext){
        memset(rescueRun,0,sizeof rescueRun);
        memset(rescueUse,0,sizeof rescueUse);
        memset(g_extract,0,sizeof g_extract);
        H->log("rescue: extraction closed, released carrier assignments");
    }
    g_extractVisible=ext;
    if(ext){
        g_extract[1]-=.9f;
        // Diversion places its marker below the deck. Other maps can have
        // street furniture directly under the icon (The Beat).
        if(!strcmp(g_levelKey,"xp3_cistern02_Hostage0") && g_nav && !g_navBuilding){
            float floors[NAV_LAYERS];
            if(nav_floors_at(g_nav,g_extract[0],g_extract[1],g_extract[2],floors,NAV_LAYERS)>0){
                float delta=floors[0]-g_extract[1];
                if(delta>1.25f && delta<1.85f)g_extract[1]=floors[0];
            }
        }
    }
    if(!g_extractTeam)g_extractTeam=1;
    if(!n)return;
    if(!g_rescueSeen)for(int h=0;h<n;h++)H->log("rescue home %d %.2f %.2f %.2f",h,at[h][0],at[h][1],at[h][2]);
    rescue_scores(t);
    if (!g_rescueSeen && (n || ext)) { g_rescueSeen = 1; H->log("rescue: %d hostage(s), extraction %s for team %d", n, ext ? "found" : "not found", g_extractTeam); }
}

// The bot nearest a moved hostage (within 2.5 m) of the rescuing team is carrying it.
static int rescue_carrier_of(int h, int team, void **who)
{
    *who = NULL;
    RescueRun *r=rescueRun+h;
    if(r->bot && r->bot<=H->botCount && H->bots[r->bot-1] &&
       bot_soldier(H->bots[r->bot-1])==r->life){*who=H->bots[r->bot-1];return 1;}
    if(r->dropped)return 0;
    if (dist2d(g_hostage[h], g_hostageHome[h]) < 3) return 0;
    float best = 2.5f;
    for (int j = 0; j < g_playerCount; j++) {
        if (FIELD(g_players[j], OFF_PLAYER_TEAM, int) != team) continue;
        const float *q = player_pos(g_players[j]);
        if (q && fabsf(q[1]-g_hostage[h][1])<2 && dist2d(q, g_hostage[h]) < best) { best = dist2d(q, g_hostage[h]); *who = g_players[j]; }
    }
    return 1;
}


// Snowcrash has three stacked walkable floors. The roof access and
// bottom doors are offset from the two flights and turn 90 degrees.
static int rescue_stair(RescueUse *u,Bot *b,void *life,const float *p,const float *goal,ULONGLONG t){
    static const float lane[][3]={
        {-288.8f,203,22.9f},{-291.1f,203,20.5f},{-289,202,18.9f},
        {-286.6f,199.8f,16.5f},{-288,199.7f,15},{-290,198.5f,16.7f},
        {-292.7f,196.7f,19.5f},{-294.8f,196.6f,21.7f}};
    static const float block[][3]={
        {-55.8f,72.6f,-36.65f},{-53.9f,72.6f,-36.65f},{-51.1f,71,-36.65f},
        {-48.4f,69.4f,-36.65f},{-46.5f,68.6f,-36.65f}};
    const float (*steps)[3]=lane;
    int count=_countof(lane);
    int dir=goal[1]<p[1]?1:-1;
    static const float west[][3]={
        {-64.25f,71.2f,-35.25f},{-63.35f,71.2f,-34.75f},
        {-61.2f,71.2f,-34.75f},{-61,71.2f,-33.15f},{-61,70.2f,-31},
        {-61,68.6f,-28.4f},{-59.4f,68.6f,-28.4f}};
    if(!strcmp(g_levelKey,"mp_bloodout_Hostage0") && goal[0]<-62 && goal[1]>71 &&
       p[0]<-57.5f && p[0]>-64.55f && p[2]>-36.2f && p[2]<-26 &&
       (p[1]<71.1f || (u->dir==-2 && p[1]<71.75f)) && t>=u->retry){
        steps=west;count=_countof(west);dir=-2;
        if(u->dir!=dir && p[1]<69 && (p[0]>-60.25f || p[2]<-30.1f)){
            u->stair=count-1;u->gap=100;u->dir=dir;
        }
    }else if(!strcmp(g_levelKey,"mp_bloodout_Hostage0")){
        steps=block;count=_countof(block);
        if(t<u->retry || fabsf(p[1]-goal[1])<.3f || dist2d(p,block[2])>7 ||
           fabsf(p[2]+36.65f)>2 || (dir==1 && goal[1]>69) || (dir==-1 && goal[1]<72) ||
           (dir==1 && p[1]<69 && !u->dir) || (dir==-1 && p[1]>72.35f && !u->dir)){
            u->dir=0;return 0;
        }
    }else
    if(t<u->retry || fabsf(p[1]-goal[1])<.87f || dist2d(p,lane[2])>12 ||
       (dir==1 && goal[1]>201) || (dir==-1 && goal[1]<199)){
        u->dir=0;return 0;
    }
    if(!u->dir || dir!=u->dir){
        int start=-1;float best=7;
        for(int k=0;k<count;k++){
            float gap=dist2d(p,steps[k])+3*fabsf(p[1]-steps[k][1]);
            if(gap<best && fabsf(p[1]-steps[k][1])<1 && (gap<.7f || door_walk(p,steps[k]))){best=gap;start=k;}
        }
        if(start<0)return 0;
        u->stair=start;u->dir=dir;u->gap=100;
    }
    while(u->stair>=0 && u->stair<count){
        const float *q=steps[u->stair];float d=dist2d(p,q);
        if(d<((dir==-2 && (u->stair==2 || u->stair==1))?.22f:.55f) && fabsf(p[1]-q[1])<.85f){u->stair+=dir>0?1:-1;u->gap=100;continue;}
        if(d+.2f<u->gap){u->gap=d;u->progress=t;}
        if(d>8 || t-u->progress>3600){
            u->dir=0;u->retry=t+2300;return 0;
        }
        // Sprint carries the runner off the narrow landing before the
        // quarter-turn. Keep walking to the side exit after reaching its height.
        b->buttons&=~BTN_SPRINT;
        b->why="taking hostage stairwell";
        float yaw=atan2f(q[0]-p[0],q[2]-p[2]);
        b->turn=turn_input(soldier_yaw(life),yaw,3);
        b->fwd=fabsf(wrap_pi(yaw-soldier_yaw(life)))<.5f?(d>1?1:.53f):0;
        b->strafe=0;
        if(dir==-2){
            if(u->stair<=4)b->fwd*=.62f;
            if(u->stair<=2){
                // The opening is only one body wide at z=-34.75.
                // Strafe into line before entering instead of orbiting a point.
                steer_towards(b,life,q);
                float speed=fminf(.58f,.85f*d);
                b->fwd*=speed;b->strafe*=speed;
                if(u->stair==1 && p[0]<-62.5f && p[1]>70.95f && d<1) {
                    u->stair=0;u->gap=100;
                }
            }
        }else if((t-u->progress)%1050<460)b->buttons|=BTN_INTERACT;
        b->progressAt=b->idleAt=t;
        return 1;
    }
    return 0;
}
// The Block, west apartment. The outside gap is narrower than the grid
// spacing. Line up before crossing, then turn at the two internal doors.
static int rescue_apartment(RescueUse *u,Bot *b,void *life,const float *p,const float *goal,ULONGLONG t){
    static const float lane[][3]={
        {-64.9f,71.2f,-38.85f},{-66.05f,71.2f,-38.85f},{-67.65f,71.55f,-38.85f},
        {-68.94f,71.55f,-38.03f},{-70.7f,71.55f,-38.03f},{-72.1f,71.55f,-40.5f},
        {-73.45f,71.55f,-41.1f},{-73.45f,71.55f,-43.6f}};
    int in=goal[0]<-71 && goal[2]<-42 && goal[2]>-49 && fabsf(goal[1]-71.6f)<1;
    int out=goal[0]>-63;
    int dir=in?1:out?-1:0;
    if(!dir || t<u->roomRetry || p[1]<70.8f || p[1]>72.5f || p[0]>-62 ||
       p[0]<-78 || p[2]<-48.4f || p[2]>-33 || (in && p[0]<-71 && p[2]<-42.7f) ||
       (out && p[0]>-65.2f)){u->roomDir=0;return 0;}
    if(dir!=u->roomDir){
        int k=-1;float gap=7;
        for(int j=0;j<(int)_countof(lane);j++){
            float d=dist2d(p,lane[j]);
            if(d<gap && (d<.45f || door_walk(p,lane[j]))){gap=d;k=j;}
        }
        if(k<0)return 0;
        if(out && p[2]<-42.4f && p[0]<-69.7f)k=7;
        u->roomDir=dir;u->roomStep=k;u->roomGap=100;
    }
    while(u->roomStep>=0 && u->roomStep<(int)_countof(lane)){
        const float *q=lane[u->roomStep];float d=dist2d(p,q);
        if(d<.34f){u->roomStep+=dir;u->roomGap=100;continue;}
        if(d+.12f<u->roomGap){u->roomGap=d;u->roomUntil=t+2800;}
        if(t>u->roomUntil || d>7){u->roomDir=0;u->roomRetry=t+3200;return 0;}
        float yaw=atan2f(q[0]-p[0],q[2]-p[2]);
        b->turn=turn_input(soldier_yaw(life),yaw,4);
        b->fwd=fabsf(wrap_pi(yaw-soldier_yaw(life)))<.42f?(d>2?1.f:.48f):0;
        b->strafe=0;b->progressAt=b->idleAt=t;
        if((u->roomUntil-t)%800<400 && !door_walk(p,q))b->buttons|=BTN_INTERACT;
        b->why="crossing hostage apartment";
        return 1;
    }
    u->roomDir=0;return 0;
}
// Pick a post with a view of the interaction and a lane facing the
// rescuers' side. Only use spawn locations, never hidden enemy positions.
static int rescue_lift_area(const float *p);
static const float *rescue_post(int i, Bot *b, int h, int rank, int rescuers, const float *pos, ULONGLONG t)
{
    RescueUse *u=rescueUse+i;
    const float *anchor=g_hostage[h];
    int outer=rank>=g_hostageN;
    if(u->postId==hostageIds[h] && u->outer==outer && t<u->review &&
       dist2d(anchor,u->anchor)<2 && fabsf(anchor[1]-u->anchor[1])<1)return u->post;
    u->outer=outer;u->postId=hostageIds[h];memcpy(u->anchor,anchor,12);
    u->review=t+15000+b->seed%6000;
    const float *approach=g_extractVisible?g_extract:NULL;
    for(int k=0;k<H->botCount;k++){
        Bot *o=g_bot+k;
        if(o->alive && o->player && o->player==H->bots[k] && o->spawnAt &&
           FIELD(o->player,OFF_PLAYER_TEAM,int)==rescuers && dist2d(o->spawnPos,anchor)>15){
            approach=o->spawnPos;break;
        }
    }
    float base=approach?atan2f(approach[0]-anchor[0],approach[2]-anchor[2]):0;
    float best=-1e6f;
    memcpy(u->post,anchor,12);u->look=base;
    if(!g_nav || g_navBuilding){u->review=t+1500;return u->post;}
    for(int m=0;m<16;m++){
        float a=base+(m*2.4f)+(i%7)*.81f, r=outer?6+(m%5):2.7f+(m%3);
        float point[3];
        if(!nav_snap(g_nav,anchor[0]+r*sinf(a),anchor[1],anchor[2]+r*cosf(a),point) ||
           fabsf(point[1]-anchor[1])>1.3f || fabsf(dist2d(point,anchor)-r)>1.7f ||
           dist2d(point,anchor)<2.7f || rescue_lift_area(point))continue;
        float eye[]={point[0],point[1]+1.45f,point[2]},host[]={anchor[0],anchor[1]+1,anchor[2]};
        if(ray_cast(eye,host,NULL,NULL) || nav_fixed_wall_blocks(point,anchor))continue;
        float score=0,look=base,longest=-1;
        // A visible post can be across a barrier. After a failed approach
        // prefer a reachable firing position on this side of the room.
        if(t<u->avoidPostUntil){
            if(dist2d(point,u->failedPost)<2.5f && fabsf(point[1]-u->failedPost[1])<1)continue;
            float gap=dist2d(pos,point);
            score-=1.5f*gap;
            if(gap<6 && fabsf(pos[1]-point[1])<.55f && door_walk(pos,point))score+=24;
        }
        for(int j=-2;j<=2;j++){
            float yaw=base+j*.61f;
            float end[]={eye[0]+sinf(yaw)*18,eye[1],eye[2]+cosf(yaw)*18},hit[3];
            float reach=ray_cast(eye,end,hit,NULL)?dist2d(eye,hit):18;
            float v=reach*(1-.13f*abs(j));
            if(v>longest){longest=v;look=yaw;}
        }
        for(int k=0;k<H->botCount;k++){
            RescueUse *o=rescueUse+k;
            if(k!=i && o->postId && o->review>t && g_bot[k].alive &&
               fabsf(o->post[1]-point[1])<1.5f && dist2d(o->post,point)<3.5f)score-=30;
        }
        score+=longest+2* cosf(a-base)+2*(point[1]-anchor[1]);
        if(score>best){best=score;u->look=look;memcpy(u->post,point,12);}
    }
    if(best<-1000){
        // Do not orbit the hostage when the ring has no visible post.
        // Use a floor-supported corner in the same room.
        for(int j=0;j<12;j++){
            float a=base+j*.5235988f,q[3];
            float test[]={anchor[0]+2.15f*sinf(a),anchor[1],anchor[2]+2.15f*cosf(a)};
            if(t<u->avoidPostUntil && dist2d(test,u->failedPost)<1.6f && fabsf(test[1]-u->failedPost[1])<1)continue;
            if(door_floor(test,anchor[1],q) && fabsf(q[1]-anchor[1])<.42f &&
               !rescue_lift_area(q) && door_walk(anchor,q)){
                memcpy(u->post,q,12);u->look=base;return u->post;
            }
        }
        u->review=t+3000;
    }
    return u->post;
}
// Reverse the traversed approach through the apartments, then take the
// open street. Never skip across stacked floors or a closed door.
static int block_egress(RescueUse *u,Bot *b,void *life,const float *p,int h,ULONGLONG t){
    static const float upper[][3]={
        {-44.65f,72.6f,-39.5f},{-46.85f,72.6f,-39.5f},{-47.8f,72.6f,-39.95f},{-54.2f,72.6f,-40.5f},
        {-56.96f,72.6f,-39.1f},{-56.96f,72.6f,-36.7f},{-53.8f,72.6f,-36.65f},
        {-51.1f,71,-36.65f},{-48.4f,69.4f,-36.65f},{-45.8f,68.6f,-36.2f}};
    static const float west[][3]={
        {-73.45f,71.6f,-43.6f},{-73.45f,71.6f,-41.1f},{-72.1f,71.6f,-40.5f},
        {-70.7f,71.6f,-38.03f},{-68.94f,71.55f,-38.03f},{-67.65f,71.55f,-38.85f},
        {-66.05f,71.2f,-38.85f},{-64.9f,71.2f,-38.85f},{-63.9f,71.2f,-34.75f},
        {-62.45f,71.2f,-34.75f},{-61,71.2f,-33.4f},{-61,70.2f,-31},{-61,68.6f,-28.4f},{-59.4f,68.6f,-28.4f},
        {-53,68.7f,-32.5f},{-46,68.6f,-34.6f}};
    static const float street[][3]={
        {-41.9f,68.6f,-35.1f},{-37.4f,68.6f,-33.6f},{-30.8f,68.7f,-32.1f},
        {-20.4f,68.6f,-28.4f},{-16,68.6f,-27},{-7.7f,68.7f,-29.7f},{-1,68.7f,-28.6f},
        {4.9f,67.5f,-26.6f},{10.6f,67.3f,-23},{18.5f,66.9f,-12.2f},
        {24,66.9f,-8.8f},{43.9f,66.9f,-8.1f},{58,66.9f,-8.6f},
        {61.6f,66.9f,-10.1f},{62.6f,66.9f,-14.1f},{68.6f,66.9f,-20.1f},
        {70.6f,66.9f,-25.1f},{76.6f,66.9f,-32.1f},{75.7f,66.9f,-36.7f}};
    // A negative h uses just the indoor portion to change buildings.
    if(t<u->exitRetry || (h>=0 && dist2d(g_extract,street[_countof(street)-1])>3))return 0;
    if(h<0 && (u->exitLane<1 || u->exitLane>2))return 0;
    if(!u->exitLane){
        u->exitLane=p[0]>-44 && p[1]<69.6f?3:g_hostageHome[h][0]<-62?2:1;
        u->exitStep=-1;
    }
    for(;;){
        int road=u->exitLane==3;
        const float (*lane)[3]=road?street:u->exitLane==1?upper:west;
        int n=road?_countof(street):u->exitLane==1?_countof(upper):_countof(west);
        if(u->exitStep<0){
            float best=road?14.f:8.f;
            for(int k=0;k<n;k++){
                float d=dist2d(p,lane[k])+4*fabsf(p[1]-lane[k][1]);
                if(d<best && fabsf(p[1]-lane[k][1])<1.2f && (d<1 || door_walk(p,lane[k]))){
                    u->exitStep=k;best=d;
                }
            }
            if(u->exitStep<0){u->exitRetry=t+1000;return 0;}
            u->exitGap=100;
        }
        if(u->exitStep>=n){
            if(h<0){u->transfer=u->exitLane=0;u->exitStep=-1;return 0;}
            if(road)return 0;
            u->exitLane=3;u->exitStep=0;u->exitGap=100;continue;
        }
        const float *q=lane[u->exitStep];
        float d=dist2d(p,q);
        if(d<(road?1.45f:.4f) && fabsf(p[1]-q[1])<1.05f){
            u->exitStep++;u->exitGap=100;continue;
        }
        if(d+.15f<u->exitGap){u->exitGap=d;u->exitProgress=t;}
        ULONGLONG stuck=t-u->exitProgress;
        if(stuck>2600 || d>(road?24:9)){
            H->log("rescue obstruction: lane %d step %d at %.1f %.1f %.1f",u->exitLane,u->exitStep,p[0],p[1],p[2]);
            u->exitRetry=t+1900;u->exitStep=-1;return 0;
        }
        float yaw=atan2f(q[0]-p[0],q[2]-p[2]);
        b->turn=turn_input(soldier_yaw(life),yaw,4);
        b->fwd=fabsf(wrap_pi(yaw-soldier_yaw(life)))<.58f?(road||d>1.7f?1:.6f):0;
        b->strafe=0;b->progressAt=b->idleAt=t;
        if(road || (d>3 && stuck<150))b->buttons|=BTN_SPRINT;
        // Only press Use against a closed door. Repeated Use closes it again.
        if(!road && stuck>150 && stuck%900<420 && !door_walk(p,q))
            b->buttons|=BTN_INTERACT;
        // Give inward-swinging doors room to open, then move through.
        if(!road && stuck>720 && stuck<1040 && d<1.65f && !door_walk(p,q))
            b->fwd=-.55f;
        if(road && stuck>400 && stuck<850){b->buttons|=BTN_JUMP;b->action=PP_ACT_JUMP;}
        b->why=h<0?"changing buildings via stairs":"carrying a hostage out";
        return 1;
    }
}
static void resume_drop(int i);
// Bank Job Rescue. Ordered samples of the west staircase, roof and
// return flight from a player's run. Never join by horizontal distance alone.
static const float bankWest[][3]={
    {-23,65.5f,-18},{-11.5f,65.5f,-6.5f},{-9.5f,65.5f,3},
    {-7.1f,65.7f,5.2f},{-4.2f,67.1f,3.8f},{-1.4f,68.5f,2.6f},
    {1.6f,69.9f,1.5f},{4.4f,71.3f,.4f},{6.8f,71.9f,-1.5f},
    {9,71.9f,.9f},{12.05f,71.9f,5.6f},{14.18f,71.9f,4.23f},
    {14.9f,72.1f,-1.4f},{19.1f,74.9f,-1.5f},{22.2f,76.1f,-1.8f},
    {26.4f,78.8f,-2.5f},{32.2f,78.9f,-5.3f},{42,78.9f,-6.9f},
    {50.7f,78.9f,-11.6f},{58.2f,78.9f,-13.25f},{58.1f,77.6f,-8.7f},
    {58.6f,75.2f,-5},{54.9f,74.9f,-6.1f},{55.2f,72.3f,-10},{58,71.9f,-11.6f}
};
static const float bankSouth[][3]={{-39,64.2f,-47},{-12,65.5f,-47},{40,65.5f,-47},{47.2f,65.5f,-45.6f},{47.2f,65.5f,-41.6f}};
static const float bankHall[][3]={{-14,65.5f,-31},{21,65.5f,-33},{50,65.5f,-34}};
static const char *bankWay[]={"","west stairs","roof flank","south entrance","main hall","live route"};
static ULONGLONG bankLoss[5];
static void bank_loss(int i,ULONGLONG t){
    RescueUse *u=rescueUse+i;
    if(u->lane>0 && u->lane<5 && !u->finished && !strcmp(g_levelKey,"mp_bank_Hostage0"))
        bankLoss[u->lane]=t+35000;
}
static void bank_clear_plan(int i,Bot *b){
    b->npts=b->wp=0;b->planAt=0;b->route=b->lroute=-1;resume_drop(i);nav_cancel_path(i);
}
static int rescue_bank_way(int i,Bot *b,RescueUse *u,void *life,int team,const float *p,
                         const float **goal,const char **why,ULONGLONG t){
    if(u->finished)return 0;
    if(!u->lane){
        if(p[1]>66.1f || p[0]>-14)return 0;
        int best=999;
        unsigned seed=b->seed*2654435761u+(unsigned)(b->spawnAt/1000)*2246822519u;
        // Lane five leaves the approach to the live, traffic-aware search.
        // Roof is optional and only useful for the far room.
        for(int lane=1;lane<=5;lane++){
            seed=seed*1664525u+1013904223u;
            int cost=(int)((seed>>16)%11);
            int farRoom=(*goal)[0]>50;
            if(lane==2 && (!farRoom || (seed&4)))continue;
            if(lane==2)cost+=6;
            if(lane==1 && farRoom)cost+=7;
            if((lane==3 || lane==4) && !farRoom)cost+=6;
            if(lane<5 && t<bankLoss[lane])cost+=28;
            for(int j=0;j<H->botCount;j++)if(j!=i && g_bot[j].alive &&
                rescueUse[j].lane==lane)cost+=lane==5?5:lane==2?60:12;
            if(cost<best){best=cost;u->lane=lane;}
        }
        H->log("rescue approach: %s via %s",(char*)b->player+OFF_PLAYER_NAME,bankWay[u->lane]);
        bank_clear_plan(i,b);
    }
    if(u->lane==5){u->finished=1;return 0;}
    int west=u->lane<=2;
    const float (*path)[3]=west?bankWest:u->lane==3?bankSouth:bankHall;
    int n=u->lane==1?9:u->lane==2?sizeof bankWest/sizeof bankWest[0]:
          u->lane==3?sizeof bankSouth/sizeof bankSouth[0]:sizeof bankHall/sizeof bankHall[0];
    while(u->step<n){
        const float *q=path[u->step];
        float d=dist2d(p,q),dy=fabsf(p[1]-q[1]);
        int precise=west && u->step>=2;
        // Clear the outside corner before turning down the roof stair.
        int entry=west && (u->step==10 || u->step==11 || u->step==19);
        if(d<(entry?.56f:precise?1.05f:2.65f) && dy<(precise?.84f:1.65f)){
            if(west && (u->step==8 || u->step==15 || u->step==24))
                H->log("rescue approach: %s reached %s at %.1f %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,
                    u->step==8?"west landing":u->step==15?"roof":"east landing",p[0],p[1],p[2]);
            u->step++;u->advanced=0;bank_clear_plan(i,b);continue;
        }
        float gap=d+dy;
        if(!u->advanced || gap<u->remaining-.55f || b->enemy){
            u->advanced=t;u->remaining=gap;
        }
        if(t-u->advanced>(u->lane==3 && u->step==2?14500:7500) || (t<bankLoss[u->lane] && p[0]<-18 && !precise)){
            bankLoss[u->lane]=t+20000;
            H->log("rescue approach: %s leaving %s step %d at %.1f %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,
                   bankWay[u->lane],u->step,p[0],p[1],p[2]);
            break;
        }
        *why=bankWay[u->lane];*goal=q;
        if(entry && u->step==11 && !b->enemy && !b->doorCross && !b->openingUntil &&
           mapped_door_tick(b,life,p,q,t))return 1;
        if(b->doorCross && !b->enemy)return 1;
        if(precise && d<11 && !b->doorId && !b->brStage && !b->openingUntil &&
           dy<.8f+.85f*d && !nav_fixed_wall_blocks(p,q) && (t-u->advanced<2100 || door_walk(p,q))){
            b->why=*why;b->targetFlag=-1;memcpy(b->target,q,12);
            b->progressAt=b->idleAt=b->progAt=t;
            steer_towards(b,life,q);
            if(!entry && d>4 && dy<.6f)b->buttons|=BTN_SPRINT;
            combat_tick(i,b,life,team);
            return 1;
        }
        return 0;
    }
    u->finished=1;bank_clear_plan(i,b);return 0;
}
// A seated hostage or the chair behind it can block a body-width ray.
// The rescuer needs a walkable stance and a clear view to the interaction.
static int rescue_reach(const float *p,const float *goal){
    float d=dist2d(p,goal);
    if(d>=5 || fabsf(p[1]-goal[1])>=1.35f)return 0;
    if(door_walk(p,goal))return 1;
    if(nav_fixed_wall_blocks(p,goal) || fabsf(p[1]-goal[1])>.75f)return 0;
    float eye[]={p[0],p[1]+1.45f,p[2]},chest[]={goal[0],goal[1]+.88f,goal[2]},hit[3];
    if(ray_cast(eye,chest,hit,NULL) && dist2d(hit,goal)>.38f)return 0;
    if(d<=1.6f)return 1;
    float f=1.25f/d;
    float q[]={goal[0]+(p[0]-goal[0])*f,p[1],goal[2]+(p[2]-goal[2])*f},floor[3];
    return door_floor(q,p[1],floor) && fabsf(floor[1]-goal[1])<.65f && door_walk(p,floor);
}
// Check the final interaction volume independently of the route to it.
// A clear view over a counter alone is not enough to stand at a spot.
static int release_view(const float *v,const float *goal){
    float lo[]={v[0],v[1]+.15f,v[2]},eye[]={v[0],v[1]+1.55f,v[2]};
    float chest[]={goal[0],goal[1]+.88f,goal[2]},hit[3];
    if(nav_fixed_wall_blocks(v,goal) || ray_cast(lo,eye,hit,NULL))return 0;
    if(ray_cast(eye,chest,hit,NULL) && dist2d(hit,goal)>.38f)return 0;
    float dx=v[0]-goal[0],dz=v[2]-goal[2],d=hypotf(dx,dz);
    if(d<.25f)return 0;
    for(int sign=-1;sign<=1;sign+=2){
        float edge[]={eye[0]+sign*.28f*dz/d,v[1]+.93f,eye[2]-sign*.28f*dx/d};
        float mid[]={eye[0],v[1]+.93f,eye[2]};
        if(ray_cast(mid,edge,hit,NULL))return 0;
    }
    return rescue_reach(v,goal);
}
// After a loop, route to a usable side of the chair. The planner must
// still find a path around any intervening partition or closed door.
static const float *release_entry(RescueUse *u,const float *p,const float *goal,ULONGLONG t){
    if(!u->roomFailures || dist2d(u->failedRoom,goal)>2 || fabsf(u->failedRoom[1]-goal[1])>1 ||
       dist2d(p,goal)>24)return NULL;
    if(t>=u->entryUntil || dist2d(u->entryGoal,goal)>.7f || fabsf(u->entryGoal[1]-goal[1])>.5f){
        float best=1e8f;u->entryValid=0;
        memcpy(u->entryGoal,goal,12);
        for(int j=0;j<24;j++){
            float q[3],v[3];
            if(j<8){
                const ReleaseSite *s=releaseSites+j;
                if(!s->valid || dist2d(s->home,goal)>.6f || fabsf(s->home[1]-goal[1])>.5f)continue;
                memcpy(q,s->point,12);
            }else{
                float a=(j-8)*.39269908f;
                q[0]=goal[0]+1.44f*sinf(a);q[1]=goal[1];q[2]=goal[2]+1.44f*cosf(a);
            }
            if(!door_floor(q,goal[1],v) || fabsf(v[1]-goal[1])>.55f ||
               dist2d(v,p)<.4f || !release_view(v,goal))continue;
            float score=dist2d(v,p)+(j<8?-8.f:0.f);
            if(door_walk(p,v) && floor_continuous(p,v))score-=12;
            if(u->stanceUntil && dist2d(v,u->stance)<.9f)score+=15;
            if(score<best){best=score;memcpy(u->entry,v,12);u->entryValid=1;}
        }
        u->entryUntil=t+(u->entryValid?14000:2000);
    }
    return u->entryValid?u->entry:NULL;
}
// Search around a blocked chair rather than repeatedly routing to its centre.
static const float *rescue_stance(RescueUse *u,int h,const float *p,ULONGLONG t){
    const float *goal=g_hostage[h];
    if(dist2d(p,goal)>6 || fabsf(p[1]-goal[1])>1.2f)return goal;
    if(u->stanceId!=hostageIds[h]){
        u->stanceId=hostageIds[h];u->stanceUntil=0;u->stanceTry=0;
    }
    if(t>=u->stanceUntil){
        float best=1e6f;int choice=-1;
        float previous[3];memcpy(previous,u->stance,12);
        for(int n=0;n<12;n++){
            int k=(n+u->stanceTry)%12;
            float a=k*.52359878f;
            float q[]={goal[0]+1.36f*sinf(a),goal[1],goal[2]+1.36f*cosf(a)},v[3];
            if(!door_floor(q,goal[1],v) || fabsf(v[1]-goal[1])>.45f ||
               dist2d(v,p)<.28f || !rescue_reach(v,goal))continue;
            // Do not abandon a path around a wall for a chair on the
            // other side. Only the final, walkable approach is local.
            if(!door_walk(p,v) || !floor_continuous(p,v) || nav_fixed_wall_blocks(p,v))continue;
            float score=dist2d(v,p)+n*.15f;
            if(u->stanceUntil && dist2d(v,previous)<.8f)score+=5;
            if(score<best){best=score;choice=k;memcpy(u->stance,v,12);}
        }
        u->stanceTry=choice<0?0:choice+1;u->stanceUntil=t+(choice<0?1400:3600);
    }
    return u->stanceTry && door_walk(p,u->stance) && floor_continuous(p,u->stance)?u->stance:goal;
}
// Desert Rescue. Both markers are against an internal partition. Join
// from the street, square up at the door, and reverse the same corridor
// while carrying. A recovered hostage outside the room skips this guide.
typedef struct {const float (*west)[3],(*east)[3],(*street)[3];int count;} DesertRoad;
static DesertRoad desert_road(void){
    static const float west[][3]={{254,38,-98},{262,38,-102.6f},{268,38,-106},{273.6f,38,-111.5f}};
    static const float east[][3]={{266,38,-79},{269,38,-86.2f},{273,38,-91.2f},{273.5f,38,-104.4f}};
    static const float street[][3]={{274,38.9f,-117.5f},{273.7f,38.4f,-124.1f},{274,38.2f,-130.8f},
        {275.4f,38.4f,-135.8f},{276.8f,38.8f,-138.4f},{283,39.9f,-137.7f},{291.7f,39.7f,-147.9f},
        {300.6f,39.6f,-158},{305.4f,39.6f,-162.7f},{310.2f,40.5f,-167},{309,40.9f,-174}};
    DesertRoad road={west,east,street,_countof(street)};return road;
}
static int desert_room(int i,RescueUse *u,Bot *b,void *life,int team,const float *p,
                       int h,int out,const float **goal,const char **why,ULONGLONG t){
    static const float rooms[2][7][3]={
        {{254,38,-98},{249.4f,38,-101.7f},{248.25f,38,-102.42f},
         {245.95f,38,-103.88f},{243.2f,38,-105.8f},{239.9f,38,-108.1f},{237.55f,38,-109.72f}},
        {{266,38,-79},{263.3f,38,-81.25f},{262.06f,38,-82.04f},
         {259.78f,38,-83.49f},{258.7f,38,-84.4f},{257.55f,38,-86.2f},{256.95f,38,-87.52f}}
    };
    int room=g_hostageHome[h][0]>245;
    const float (*lane)[3]=rooms[room];
    if(dist2d(g_hostageHome[h],lane[6])>2.6f || (!out && dist2d(g_hostage[h],g_hostageHome[h])>2.5f))return 0;
    int mode=(room+1)*(out?-1:1);
    if(u->corridor!=mode){
        if(out && dist2d(p,lane[6])>13)return 0;
        u->corridor=mode;u->inbound=0;u->roadStep=0;u->indoor=out?5:0;u->advanceAt=0;
        // Rejoin only a visible point on the correct side of the wall.
        float nearest=out?6.f:10.f;
        for(int k=0;k<7;k++){
            float d=dist2d(p,lane[k]);
            if(d<nearest && fabsf(p[1]-38)<.6f && door_walk(p,lane[k])){
                u->indoor=k;nearest=d;
            }
        }
        bank_clear_plan(i,b);
    }
    // A failed approach from spawn can keep selecting the same doorway.
    // Join the proven outbound street in reverse only after a loop.
    if(!out && u->inbound && u->indoor<=1){
        DesertRoad road=desert_road();
        const float (*branch)[3]=room?road.east:road.west;
        if(u->inbound<0){
            float best=32;u->inbound=0;
            for(int k=1;k<3+road.count;k++){
                const float *q=k<4?branch[k]:road.street[k-4];
                float d=dist2d(p,q);
                if(d<best){best=d;u->inbound=k;}
            }
            u->advanceAt=0;
        }
        while(u->inbound>0){
            int k=u->inbound;
            const float *q=k<4?branch[k]:road.street[k-4];
            float d=dist2d(p,q);
            if(!u->advanceAt || d<u->bestGap-.6f){u->bestGap=d;u->advanceAt=t;}
            if((d<2 && fabsf(p[1]-q[1])<1.4f) || t-u->advanceAt>5500){
                u->inbound--;u->advanceAt=0;bank_clear_plan(i,b);continue;
            }
            *goal=q;*why="flanking via street";
            if(b->enemy || b->brStage || b->doorCross || b->openingUntil || d>12 ||
               !door_walk(p,q) || nav_fixed_wall_blocks(p,q))return 0;
            b->why=*why;b->targetFlag=-1;memcpy(b->target,q,12);
            b->progressAt=b->idleAt=b->progAt=t;
            steer_towards(b,life,q);
            if(d>3)b->buttons|=BTN_SPRINT;
            combat_tick(i,b,life,team);return 1;
        }
    }
    while(u->indoor>=0 && u->indoor<7){
        int k=u->indoor;
        const float *q=lane[k];
        float d=dist2d(p,q);
        int threshold=k==2 || k==3;
        if(d<(k==0?3.1f:k==6?.24f:threshold?.5f:1.15f) && fabsf(p[1]-38)<.8f){
            if((out && k==2) || (!out && (k==3 || k==6)))
                H->log("rescue corridor: %s %s room %d at %.2f %.2f %.2f",(char*)b->player+OFF_PLAYER_NAME,
                    out?"exited":k==6?"inside":"entered",room,p[0],p[1],p[2]);
            u->indoor+=out?-1:1;u->advanceAt=0;bank_clear_plan(i,b);continue;
        }
        if(!u->advanceAt || d<u->bestGap-.42f || b->enemy){
            u->advanceAt=t;u->bestGap=d;
        }
        if(t-u->advanceAt>8200){
            bank_clear_plan(i,b);b->fixedDetourUntil=t+8500;u->advanceAt=t;
            if(k==0 && !out){u->indoor=1;continue;}
        }
        *goal=q;*why=out?"leaving hostage room":"entering hostage room";
        if(k==0 && d>10)return 0;
        if(b->enemy || b->brStage || b->openingUntil || fabsf(p[1]-38)>.9f || d>10)return 0;
        if(threshold && mapped_door_tick(b,life,p,q,t))return 1;
        if(b->doorCross)return 1;
        if(!door_walk(p,q) && (d>4.6f || t-u->advanceAt>1800 || nav_fixed_wall_blocks(p,q)))return 0;
        b->why=*why;b->targetFlag=-1;memcpy(b->target,q,12);
        b->progressAt=b->idleAt=b->progAt=t;
        steer_towards(b,life,q);
        if(d<1.2f){b->fwd*=.58f;b->strafe*=.58f;}
        if(!threshold && d>5)b->buttons|=BTN_SPRINT;
        combat_tick(i,b,life,team);
        return 1;
    }
    return 0;
}

// The room guide ends outside. These are street junctions sampled
// from completed approaches. Use the planner to bridge any blocked leg.
static int desert_extract(int i,RescueUse *u,Bot *b,void *life,int team,const float *p,
                          const float **goal,const char **why,ULONGLONG t){
    DesertRoad road=desert_road();
    const float (*west)[3]=road.west,(*east)[3]=road.east,(*street)[3]=road.street;
    int n=4+road.count;
    if(u->corridor>=0 || dist2d(g_extract,street[road.count-1])>5)return 0;
    while(u->roadStep<n){
        int k=u->roadStep;
        const float *q=k<4?(u->corridor==-1?west[k]:east[k]):street[k-4];
        float d=dist2d(p,q);
        if(d<(k==n-1?.9f:k==7?1.f:1.85f) && fabsf(p[1]-q[1])<1.4f){
            u->roadStep++;u->advanceAt=0;bank_clear_plan(i,b);continue;
        }
        if(!u->advanceAt || d<u->bestGap-.6f){u->bestGap=d;u->advanceAt=t;}
        if(t-u->advanceAt>4800){
            H->log("rescue street: %s bypass step %d at %.1f %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,k,p[0],p[1],p[2]);
            u->roadStep++;u->advanceAt=0;bank_clear_plan(i,b);continue;
        }
        *goal=q;*why="carrying hostage to extraction";
        if(d>15 || (t-u->advanceAt>1050 && !door_walk(p,q)) || nav_fixed_wall_blocks(p,q))return 0;
        b->why=*why;b->targetFlag=-1;memcpy(b->target,q,12);
        b->progressAt=b->idleAt=b->progAt=t;
        steer_towards(b,life,q);
        if(d>2.5f)b->buttons|=BTN_SPRINT;
        combat_tick(i,b,life,team);
        return 1;
    }
    return 0;
}

// Follow sampled switchbacks in order. A missed bend is handed back to
// the planner, and a bot already past the obstacle never returns to spawn.
static int rescue_grade(int i,RescueUse *u,Bot *b,void *life,int team,const float *p,int h,int out,
                        const float **goal,const char **why,ULONGLONG t){
    int hills=!strcmp(g_levelKey,"mp_hills_Hostage0");
    int beat=!strcmp(g_levelKey,"xp1_projects_Hostage0");
    int prison=!strcmp(g_levelKey,"xp4_alcatraz_Hostage0");
    int ship=!strcmp(g_levelKey,"xp2_cargoship_Hostage0");
    if(!ship && !hills && !beat && !prison && strcmp(g_levelKey,"xp3_traindodge_Hostage0"))return 0;
    if(!out && dist2d(g_hostageHome[h],g_hostage[h])>3)return 0;
    static const float slope[][3]={{92,300,-76},{87,299.5f,-71},{86,300.5f,-66},{86,303.3f,-61},
        {86,305,-56},{86,305,-51},{84,305,-48},{81,304,-45},{78,302.5f,-41},{73,301.4f,-36},{73,301.4f,-31},
        {69,300,-26},{64,299,-21},{61,299.5f,-16},{58,300,-11},{53,300,-9},{48,301,-9},{43,303,-11},{40,304,-6}};
    // The west lobby connects to both rooms. Keep the doorway on both
    // the approach and the return. The direct north line hits a solid wall.
    static const float lobby[][3]={{36,304,-1},{29.1f,304,4.8f},{25.4f,304.2f,6.2f},
        {18.3f,304.2f,8.4f},{16.8f,304.2f,12.6f},{18.2f,304.2f,15}};
    static const float groundRoom[][3]={{18.7f,304.2f,20.9f},{17.1f,304.2f,26},{16.4f,303.5f,31.3f}};
    static const float stairs[][3]={{23.7f,304.2f,18.6f},{30.2f,303.9f,23.6f},{35,303.9f,27.3f},
        {37.4f,303.9f,26.8f},{38.4f,304.7f,26.8f},{39.1f,305.6f,26.1f},{39.8f,306.3f,25.4f},{40.3f,307,24.5f},
        {41,307.1f,23.7f},{40,308.4f,22.5f},{37,308.4f,20},{37.6f,308.4f,18.5f},
        {35.7f,308.4f,14.5f},{37.3f,308.4f,12.6f},{36.1f,308.4f,9.6f},{34.3f,308.4f,8.9f},{33.3f,308.4f,7.9f}};
    static const float railway[][3]={{-19,120,-159},{-29,120,-149},{-39,121,-142},{-43,121,-137},{-41,121,-127},{-41,121,-117}};
    static const float high[][3]={{-42,121,-107},{-45,121,-102},{-49,121,-97},{-54,121,-92},{-57,121,-87},{-57,122,-82},{-59,123,-77},{-63,123,-73}};
    static const float low[][3]={{-37,121,-112},{-37,121,-107},{-37,122,-102},{-38,121,-97},{-37,121,-92},{-34,121,-87},{-30,121,-82},{-30,119,-77},{-30,118,-72},{-34,116,-75}};
    static const float down[][3]={{-60,123,-74},{-57,123,-78},{-57,122,-83},{-55,121,-88},{-50,121,-93},{-45,121,-94},{-40,121,-90},{-35,121,-87},{-30,121,-83},{-27,120,-78},{-24,119,-73},{-19,117,-68}};
    static const float lower[][3]={{-33,116,-70},{-28,117,-66},{-23,116,-64},{-18,116,-64}};
    static const float exitRamp[][3]={{-14,117,-64},{-9,119,-65},{-4,119,-70},{1,119,-74},{6,115,-76},{10,113,-81},{13,111,-86},{13,110,-96}};
    // The Beat has three overlapping decks. Approach the two stair
    // landings from the street instead of aiming at the upper facade.
    static const float beatStreet[][3]={{-24,64,-69},{-22,64,-59},{-24,64,-49},{-22,64,-39},
        {-22,64,-29},{-20,64,-19},{-14,64,-9},{-14.3f,64,-5.1f},{-13.1f,66.4f,-1.4f},{-12.3f,67.2f,1}};
    static const float beatHigh[][3]={{-17,67.2f,1},{-21.4f,67.2f,0},{-19.3f,68.9f,2.7f},
        {-21.5f,70.4f,4.5f},{-25.5f,70.4f,-.7f},{-26.6f,70.4f,-2.7f}};
    static const float beatLow[][3]={{-12,67.2f,6.5f},{-10.6f,67.2f,6.5f},{-8.2f,67.2f,6.5f}};
    // Use the second stairwell for the third floor. Keep both landings
    // at their measured heights even though they share horizontal cells.
    static const float beatWest[][3]={{-24,64,-69},{-22,64,-59},{-24,64,-49},{-22,64,-39},
        {-22,64,-29},{-23.5f,64,-27},{-28.1f,64,-25},{-24.7f,66.1f,-25},{-21.7f,67.2f,-26},
        {-24.6f,67.2f,-28.4f},{-29,67.2f,-27.1f},{-27.8f,67.2f,-25.2f},{-24.6f,69.3f,-25},
        {-21.7f,70.4f,-25},{-21.7f,70.4f,-19},{-21.7f,70.4f,-6},{-24.3f,70.4f,-5.2f},{-27,70.4f,-3}};
    // Alcatraz has overlapping floors along the cell block. Enter the
    // upper gallery by the west steps, leave via the central flight.
    static const float gallery[][3]={{-45,106,-1},{-39,110,5},{-29,110,11},{-23,110,19},
        {-15,110,29},{-5,110,27},{5,111.5f,27},{15,111.5f,33},{25,111.5f,43},{31,111.5f,53},{39,110,57}};
    static const float galleryExit[][3]={{35,111,59},{25,111.5f,57},{15,111.5f,47},{5,111.5f,37},
        {3,107.4f,31},{-1,106,23},{-7,106,13},{-17,106,9},{-27,106,1}};
    static const float cellBlock[][3]={{-37,106,3},{-29,106,13},{-21,106,21},{-13,106,29},
        {-5,106,37},{5,106,47},{15,106,57},{25,106,63},{27,106,73}};
    // The lower deck runs directly underneath both rooms. These are
    // recorded turn landings, in order from the lower deck upwards.
    static const float aft[][3]={{-145.7f,68.7f,-210.1f},{-147.3f,71.2f,-204.7f},
        {-143,71.9f,-205.2f},{-144.9f,73.8f,-210.4f},{-146.5f,73.8f,-210.4f},{-146,76.3f,-204}};
    static const float fore[][3]={{-149,68.7f,-128},{-149.2f,71.2f,-137},
        {-146.9f,71.2f,-136.4f},{-146.3f,73.8f,-129.5f},{-149.1f,74.2f,-131},{-148.6f,76.3f,-136.6f}};
    if(ship && ((!out && p[1]>75.9f) || (out && p[1]<69.1f)))return 0;
    int upper=ship ? g_hostageHome[h][2]<-162 : g_hostageHome[h][1]>(hills?306:beat?69:prison?108:120);
    const float *path[48];int n=0;
#define ADD_GRADE(a) do{for(int z=0;z<_countof(a);z++)path[n++]=a[z];}while(0)
    if(ship){if(upper)ADD_GRADE(aft);else ADD_GRADE(fore);}
    else if(prison){if(!upper)ADD_GRADE(cellBlock);else if(out)ADD_GRADE(galleryExit);else ADD_GRADE(gallery);}
    else if(beat && upper && !out)ADD_GRADE(beatWest);
    else if(beat){ADD_GRADE(beatStreet);if(upper)ADD_GRADE(beatHigh);else ADD_GRADE(beatLow);}
    else if(hills){
        ADD_GRADE(slope);ADD_GRADE(lobby);
        if(upper){
            int base=n;
            ADD_GRADE(stairs);
            if(out){
                // Follow the outside of the bottom turn on descent.
                static const float turn[]={38.2f,304.5f,27.3f},floorExit[]={37,304,27.2f};
                path[base+4]=turn;path[base+3]=floorExit;
            }
        }else ADD_GRADE(groundRoom);
    }
    else if(out){if(upper)ADD_GRADE(down);else ADD_GRADE(lower);ADD_GRADE(exitRamp);}
    else{ADD_GRADE(railway);if(upper)ADD_GRADE(high);else ADD_GRADE(low);}
#undef ADD_GRADE
    int id=1+upper+2*out,dir=(ship || hills || beat || (prison && !upper)) && out?-1:1;
    // A broken segment must not advance the cursor through walls or
    // stacked floors. Let the normal planner own this leg after a failure.
    if(u->failedGuide==id){
        // A detour can bring the bot to a different side of the stair.
        // Retry the guide only after relocation and a clear connector.
        if(!hills || (dist2d(p,u->failedGuidePos)<3 &&
                      fabsf(p[1]-u->failedGuidePos[1])<1.5f))return 0;
        int join=0;
        for(int k=0;k<n;k++){
            if(dist2d(p,path[k])<4 && fabsf(p[1]-path[k][1])<.9f &&
               foot_connector(p,path[k])){join=1;break;}
        }
        if(!join)return 0;
        u->failedGuide=0;
    }
    if(u->guideId!=id){
        bank_clear_plan(i,b);
        u->failedGuide=0;
        u->guideId=id;u->guideAt=0;u->guideNext=dir>0?0:n-1;
        float best=1e9f;
        for(int k=0;k<n;k++){
            float v=dist2d(p,path[k])+(ship?10:3)*fabsf(p[1]-path[k][1]);
            if(hills && v<12 && !foot_connector(p,path[k]))v+=8;
            if(v<best){best=v;u->guideNext=k;}
        }
        if(!ship && ((dist2d(p,*goal)+3*fabsf(p[1]-(*goal)[1])<best+3 && (!hills || foot_connector(p,*goal))) || (!out && !hills && !beat && !prison && p[2]>-110 && p[1]<117)))u->guideNext=n;
    }
    while(u->guideNext>=0 && u->guideNext<n){
        const float *q=path[u->guideNext];float d=dist2d(p,q),dy=fabsf(p[1]-q[1]);
        if(!u->guideAt || d+dy<u->guideGap-.5f || b->enemy){
            u->guideAt=t;u->guideGap=d+dy;
        }
        int hillStair=hills && upper && u->guideNext>=(int)(_countof(slope)+_countof(lobby))+2;
        int reached=d<(hillStair?.9f:beat?1.f:1.65f) &&
                    dy<(hillStair?.5f:beat?.75f:1.15f);
        // Momentum or a teammate can move us beyond a short stair marker.
        // Rejoin on a measured step at our current height before turning back.
        if(!reached && dy>.35f && d<4){
            for(int j=1;j<=3;j++){
                int k=u->guideNext+j*dir;
                if(k<0 || k>=n)break;
                if(fabsf(path[k][1]-p[1])<.42f && dist2d(path[k],p)<.86f &&
                   (dist2d(path[k],p)<.25f || door_walk(p,path[k]))){
                    u->guideNext=k;u->guideAt=0;bank_clear_plan(i,b);break;
                }
            }
            if(!u->guideAt)continue;
        }
        // A short vertical step with no net progress should release control
        // to the pathfinder sooner than a long approach or door interaction.
        int shortGrade=d<2.6f && dy>.35f && dy<2 && !b->doorId;
        if(!reached && t-u->guideAt>(shortGrade?2100:5500) && !b->brStage && !b->doorCross && !b->openingUntil){
            int next=u->guideNext+dir;
            if(next<0 || next>=n || dist2d(p,path[next])>9 || fabsf(p[1]-path[next][1])>1.2f ||
               (!door_walk(p,path[next]) && !nav_stair_clear(ray_cast,p,path[next]))){
                H->log("rescue guide: replanning leg %d point %d at %.1f %.1f %.1f",id,u->guideNext,p[0],p[1],p[2]);
                u->failedGuide=id;u->guideId=0;memcpy(u->failedGuidePos,p,12);bank_clear_plan(i,b);
                return 0;
            }
            reached=1;
        }
        if(reached){
            u->guideNext+=dir;u->guideAt=0;bank_clear_plan(i,b);continue;
        }
        *goal=q;*why=out?"following escape ramp":"following approach ramp";
        if(hillStair && !out && u->guideNext<(int)(_countof(slope)+_countof(lobby))+11 &&
           stair_queue(i,b,team,p,q,t)){combat_tick(i,b,life,team);return 1;}
        if(hills && upper && d<4 && dy<.65f && !b->enemy && !b->brStage &&
           !b->doorCross && !b->openingUntil && !door_walk(p,q) &&
           mapped_door_tick(b,life,p,q,t))return 1;
        if(d>11 || dy>4 || b->enemy || b->brStage || b->doorCross || b->openingUntil ||
           (!door_walk(p,q) && !nav_stair_clear(ray_cast,p,q)))return 0;
        memcpy(b->target,q,12);b->why=*why;
        steer_towards(b,life,q);
        if(hillStair){
            float want=atan2f(q[0]-p[0],q[2]-p[2]);
            float error=fabsf(wrap_pi(want-soldier_yaw(life)));
            // Face the flight before stepping. Sideways sprint input
            // can pin the bot against the handrail at the switchback.
            b->buttons&=~BTN_SPRINT;
            if(error>.65f)b->fwd=b->strafe=0;
            else{b->fwd*=.62f;b->strafe*=.35f;}
            if(t-u->guideAt<750)b->progressAt=b->idleAt=b->progAt=t;
        }else{
            b->progressAt=b->idleAt=b->progAt=t;
            if(d>4)b->buttons|=BTN_SPRINT;
        }
        combat_tick(i,b,life,team);return 1;
    }
    return 0;
}
// Keep a short, loop-erased history of the actual approach, including
// floor changes. Use it only if the normal escape path stops progressing.
static void record_rescue_approach(RescueUse *u,const float *p){
    int n=u->approachN;
    if(n && dist2d(p,u->approach[n-1])<2 && fabsf(p[1]-u->approach[n-1][1])<1)return;
    for(int k=n-2;k>=0;k--)if(dist2d(p,u->approach[k])<1.4f && fabsf(p[1]-u->approach[k][1])<.65f){
        u->approachN=k+1;return;
    }
    if(n==36){memmove(u->approach,u->approach+1,35*12);n--;}
    memcpy(u->approach[n],p,12);u->approachN=n+1;
}
static const float *rescue_retrace(RescueUse *u,Bot *b,const float *p,ULONGLONG t){
    float gap=dist2d(p,g_extract)+fabsf(p[1]-g_extract[1]);
    if(!u->evacProgress || gap<u->evacBest-2){
        u->evacProgress=t;u->evacBest=gap;
    }
    if(gap<10 || u->approachN<4)return g_extract;
    // A necessary detour may move away from the exit for a whole
    // flight. Advancing along its path is progress too.
    if(!u->reverseUntil && b->wp>=0 && b->wp<b->npts && b->planAt &&
       (u->evacPlan!=b->planAt || u->evacWp!=b->wp)){
        if(u->evacPlan==b->planAt && b->wp>u->evacWp)u->evacProgress=t;
        u->evacPlan=b->planAt;u->evacWp=b->wp;
    }
    if(!u->reverseUntil && (t-u->evacProgress>6500 ||
       (u->failedGuide && t-u->evacProgress>900))){
        float best=9;
        for(int k=2;k<u->approachN;k++){
            const float *q=u->approach[k];
            float d=dist2d(p,q)+fabsf(p[1]-q[1])*3;
            if(d<best && door_walk(p,q)){best=d;u->reverseStep=k;u->reverseUntil=t+24000;}
        }
        u->evacProgress=t;
    }
    while(t<u->reverseUntil && u->reverseStep>0){
        const float *q=u->approach[u->reverseStep];
        if(dist2d(p,q)<1.35f && fabsf(p[1]-q[1])<1){u->reverseStep--;continue;}
        if(dist2d(p,q)>10 || fabsf(q[1]-p[1])>3 || nav_fixed_wall_blocks(p,q)){
            u->reverseUntil=1;break;
        }
        return q;
    }
    return g_extract;
}
static int rescue_target(int i, Bot *b, int team, const float *pos,void *life,ULONGLONG t)
{
    RescueUse *u=rescueUse+i;
    if(u->life!=life)*u=(RescueUse){life};
    if (!rescue_mode() || team < 1 || team > 2) return 0;
    if(!u->carrier && !u->since && !b->doorId && !b->doorCross && !b->brStage &&
       (g_fight[i].state==CS_COVER_RUN || g_fight[i].state==CS_COVER_HOLD) &&
       combat_target(i,b)){
        if(u->advanced)u->advanced=t;
        if(b->npts)bank_clear_plan(i,b);
        b->why="taking cover";
        if(g_fight[i].state==CS_COVER_RUN)steer_towards(b,life,b->target);
        combat_tick(i,b,life,team);
        return 2;
    }
    u->carrier=0;
    nav_rescue_role(i,team);
    rescue_scan();
    if (!g_hostageN || !g_extractTeam) return 0;   // nothing to do: hunt
    int rescuers = g_extractTeam ? g_extractTeam : 1;
    int rank=0;
    for(int k=0;k<i;k++)if(g_bot[k].alive && H->bots[k] && g_bot[k].player==H->bots[k] &&
        FIELD(H->bots[k],OFF_PLAYER_TEAM,int)==team)rank++;
    const float *goal = NULL; const char *why = NULL;
    int desert=!strcmp(g_levelKey,"mp_desert05_Hostage0");
    int moving=-1,freeSlot=-1;
    float best=1e9f,freeCost=1e9f;
    void *carrier=NULL;
    for(int h=0;h<g_hostageN;h++){
        void *candidate=NULL;
        float gap=dist2d(pos,g_hostage[h])+4*fabsf(pos[1]-g_hostage[h][1]);
        if(rescue_carrier_of(h,rescuers,&candidate) && candidate){
            if(candidate==b->player)gap=-1;
            if(gap<best){best=gap;moving=h;carrier=candidate;}
        }else{
            // Split the opening push by physical room, independent of icon
            // enumeration. Rotate the extra officer on successive rounds.
            int slot=h;
            if(team==rescuers && g_hostageN==2 && g_hostageHome[0][0]>g_hostageHome[1][0])slot=1-h;
            int offset=team==rescuers && rescueWins>0 ? rescueWins : 0;
            float cost=gap>12 && (rank+offset)%g_hostageN!=slot ? gap+(team==rescuers?75:45) : gap;
            if(team==rescuers){
                if(u->assigned==hostageIds[h])cost-=100;
                if(gap<4)cost-=180;
                // Let the first cop finish the hold. Send a second cop to
                // the other free hostage instead of overlapping Use input.
                for(int j=0;j<H->botCount;j++){
                    RescueUse *other=rescueUse+j;
                    if(j!=i && g_bot[j].alive && other->id==hostageIds[h] &&
                       other->touch && t-other->touch<550 && other->since &&
                       dist2d(g_bot[j].lastPos,g_hostage[h])<2){
                        cost+=500;break;
                    }
                }
            }
            if(cost<freeCost){freeCost=cost;freeSlot=h;}
        }
    }
    if(team==rescuers){
        // Rank changes after a death. Keep the second room staffed and
        // reserve the closest available teammate for a moving hostage.
        int escort=-1;
        if(moving>=0 && freeSlot>=0 && carrier!=b->player){
            float nearest=1e9f;
            for(int j=0;j<H->botCount;j++){
                Bot *mate=g_bot+j;
                RescueUse *role=rescueUse+j;
                if(!mate->alive || !H->bots[j] || mate->player!=H->bots[j] ||
                   mate->player==carrier || role->carrier ||
                   FIELD(mate->player,OFF_PLAYER_TEAM,int)!=team)continue;
                const float *a=mate->lastPos;
                float gap=dist2d(a,g_hostage[moving])+6*fabsf(a[1]-g_hostage[moving][1]);
                if(role->assigned==hostageIds[freeSlot] &&
                   (dist2d(a,g_hostage[freeSlot])<22 || role->since ||
                    fabsf(a[1]-g_hostage[moving][1])>1.5f))continue;
                if(role->escortId==hostageIds[moving])gap-=8;
                if(gap<nearest){nearest=gap;escort=j;}
            }
        }
        if(moving<0 || carrier==b->player || (freeSlot>=0 && escort!=i))u->escortId=NULL;
        if(carrier!=b->player){
            record_rescue_approach(u,pos);u->evacProgress=u->reverseUntil=0;
        }
        if(carrier==b->player && moving>=0){
            if(!g_extractVisible){b->fwd=b->strafe=0;b->why="waiting for rescue extraction";combat_tick(i,b,life,team);return 2;}
            u->carrier=1;goal=g_extract;why="carrying a hostage out";
            nav_rescue_role(i,0);
            if(rescue_grade(i,u,b,life,team,pos,moving,1,&goal,&why,t))return 2;
            if(!desert && !u->guideId && strcmp(g_levelKey,"mp_bloodout_Hostage0")){
                goal=rescue_retrace(u,b,pos,t);
                if(goal!=g_extract){
                    why="retracing hostage approach";
                    // Reverse the actual walk without issuing a new search
                    // for every two-metre sample along a clear corridor.
                    if(!b->enemy && !b->brStage && !b->doorCross && !b->openingUntil &&
                       !b->doorId && door_walk(pos,goal) && floor_continuous(pos,goal)){
                        if(b->npts)bank_clear_plan(i,b);
                        memcpy(b->target,goal,12);b->why=why;
                        steer_towards(b,life,goal);combat_tick(i,b,life,team);return 2;
                    }
                }
            }
            if(desert){
                if(desert_room(i,u,b,life,team,pos,moving,1,&goal,&why,t))return 2;
                if(goal==g_extract && desert_extract(i,u,b,life,team,pos,&goal,&why,t))return 2;
            }
        }else if(moving>=0 && (freeSlot<0 || escort==i)){
            if(u->escortId!=hostageIds[moving]){
                bank_clear_plan(i,b);
                u->escortId=hostageIds[moving];u->guideId=0;
            }
            goal=g_hostage[moving];why="escorting the hostage";
            if(desert && dist2d(goal,g_hostageHome[moving])<13){
                static const float screen[][3]={{252,38,-99},{267,38,-85},{256,38,-99},{269,38,-88}};
                int east=g_hostageHome[moving][0]>245;
                goal=screen[east+2*(i%2)];why="screening hostage exit";
            }
        }else{
            // Keep a teammate with a clear sightline guarding the release
            // instead of assigning them to another room during the Use hold.
            if(!u->since){
                for(int j=0;j<H->botCount;j++){
                    RescueUse *lead=rescueUse+j;
                    const float *a=g_bot[j].lastPos;
                    if(j==i || !lead->since || !lead->touch || t-lead->touch>450 ||
                       !g_bot[j].alive || !H->bots[j] || lead->life!=bot_soldier(H->bots[j]) ||
                       FIELD(H->bots[j],OFF_PLAYER_TEAM,int)!=rescuers ||
                       fabsf(pos[1]-a[1])>.9f || dist2d(pos,a)>7 || dist2d(pos,a)<2)continue;
                    float eye[]={pos[0],pos[1]+1.45f,pos[2]},watch[]={a[0],a[1]+1.35f,a[2]},hit[3];
                    if(ray_cast(eye,watch,hit,NULL) && dist2d(hit,a)>.6f)continue;
                    if(t>=u->coverReport){
                        H->log("rescue cover: %s with sight of %s at %.1f %.1f %.1f, separation %.1f",
                            (char*)b->player+OFF_PLAYER_NAME,(char*)H->bots[j]+OFF_PLAYER_NAME,
                            pos[0],pos[1],pos[2],dist2d(pos,a));
                        u->coverReport=t+2500;
                    }
                    b->why="covering hostage release";b->progressAt=b->idleAt=t;
                    b->fwd=b->strafe=0;
                    combat_tick(i,b,life,team);return 2;
                }
            }
            if(!strcmp(g_levelKey,"mp_hills_Hostage0") && pos[1]>307.6f){
                static const float upperCover[]={36.1f,308.4f,9.6f};
                for(int j=0;j<H->botCount;j++){
                    RescueUse *lead=rescueUse+j;
                    if(j==i || !g_bot[j].alive || !H->bots[j] ||
                       FIELD(H->bots[j],OFF_PLAYER_TEAM,int)!=rescuers ||
                       !lead->since || !lead->touch || t-lead->touch>650 ||
                       g_bot[j].lastPos[1]<307.6f ||
                       dist2d(g_bot[j].lastPos,upperCover)>12)continue;
                    goal=support_position(i,team,pos,upperCover,1,t);
                    why="covering the upper hostage release";
                    if(dist2d(pos,goal)<1.4f && fabsf(pos[1]-goal[1])<.8f){
                        b->fwd=b->strafe=0;
                        b->why=why;b->progressAt=b->idleAt=t;
                        combat_tick(i,b,life,team);
                        return 2;
                    }
                    goto rescue_goal;
                }
            }
            int h=freeSlot;
            if(h>=0){
                u->assigned=hostageIds[h];
                goal = g_hostage[h]; why = "freeing a hostage";
                if(desert && dist2d(pos,goal)<15 && dist2d(pos,goal)>4){
                    for(int j=0;j<H->botCount;j++){
                        RescueUse *other=rescueUse+j;
                        if(j!=i && g_bot[j].alive && other->assigned==u->assigned &&
                           other->corridor>0 && other->indoor>=3 && other->indoor<=7 &&
                           dist2d(g_bot[j].lastPos,goal)<5){
                            static const float hold[][3]={{252,38,-99},{267,38,-85}};
                            goal=hold[goal[0]>245];why="covering room entrance";
                            goto rescue_goal;
                        }
                    }
                }
                if(!rescue_reach(pos,goal) && rescue_grade(i,u,b,life,team,pos,h,0,&goal,&why,t))return 2;
                // Keep the upper-room fallback on the observed release side
                // of the doorway after the guide hands off to the planner.
                if(!strcmp(g_levelKey,"mp_hills_Hostage0") && pos[1]>307.6f &&
                   goal==g_hostage[h] && goal[1]>307.6f && !rescue_reach(pos,g_hostage[h])){
                    static const float upperRelease[]={33.3f,308.4f,7.9f};
                    if(dist2d(upperRelease,g_hostage[h])<1.65f &&
                       fabsf(upperRelease[1]-g_hostage[h][1])<.55f){
                        goal=upperRelease;
                        why="routing to the upper hostage release side";
                        goto rescue_goal;
                    }
                }
                if(desert && !rescue_reach(pos,goal) && desert_room(i,u,b,life,team,pos,h,0,&goal,&why,t))return 2;
                if(goal!=g_hostage[h])goto rescue_goal;
                if(u->id!=hostageIds[h] || !u->since || !u->touch || t-u->touch>650)
                    goal=support_position(i,team,pos,goal,2,t);
                if(goal!=g_hostage[h])why="covering hostage release";
                else if(rescue_reach(pos,goal)){
                    float d=dist2d(pos,goal);
                    float yaw=atan2f(goal[0]-pos[0],goal[2]-pos[2]);
                    b->turn=turn_input(soldier_yaw(life),yaw,3);
                    // Hold a usable interaction position instead of
                    // continuing toward the chair throughout the Use hold.
                    b->fwd=(d>=1.55f && fabsf(b->turn)<.6f)?(d>2?1.f:.35f):0;
                    b->buttons &= ~BTN_SPRINT;
                    b->strafe=0;b->progressAt=b->idleAt=t;b->why=why;
                    float pitch=view_elevation(life);
                    if(isfinite(pitch))b->pitch=fmaxf(-1,fminf(1,g_pvUp*(atan2f(goal[1]-.75f-pos[1],fmaxf(.35f,d))-pitch)*3));
                    if(d<1.65f){
                        if(u->id!=hostageIds[h] || !u->since || t-u->since>5800){
                            u->id=hostageIds[h];u->since=t;
                            H->log("rescue release: %s hostage %d at %.1f %.1f %.1f gap %.1f",(char*)b->player+OFF_PLAYER_NAME,h,pos[0],pos[1],pos[2],d);
                        }
                        if(t-u->since>4700){
                            // Release Use and take a short lateral step before retrying.
                            b->buttons|=BTN_USE_RELEASE;
                            if(t-u->since<5220){
                                // Continue around the chair after a failed hold rather
                                // than alternating between the same two angles.
                                b->strafe=(i&1)?.72f:-.72f;
                                b->fwd=d<1.15f?-.32f:.08f;
                            }
                            return 2;
                        }
                        u->touch=t;
                        b->buttons|=BTN_BAG_INPUT;
                        b->buttons|=t-u->since<240?BTN_USE_RELEASE:(BTN_BAG_USE|BTN_INTERACT);
                    }else u->since=0;
                    return 2;
                }else{
                    // The western Derailed chair is beside a partition.
                    // Plan to the observed release position on its south side.
                    static const float westRelease[]={137.35f,82.5f,-48.6f};
                    if(!strcmp(g_levelKey,"mp_eastside_Hostage0") &&
                       dist2d(goal,westRelease)<1.8f && fabsf(goal[1]-westRelease[1])<.6f &&
                       !nav_fixed_wall_blocks(westRelease,goal)){
                        goal=westRelease;
                        why="approaching western hostage from the south";
                        goto rescue_goal;
                    }
                    const float *entry=release_entry(u,pos,goal,t);
                    if(entry){
                        if(dist2d(entry,b->target)>.55f)bank_clear_plan(i,b);
                        goal=entry;why="routing to visible release position";
                        goto rescue_goal;
                    }
                    goal=rescue_stance(u,h,pos,t);
                    if(goal==u->stance){
                        if(dist2d(goal,b->target)>.55f)bank_clear_plan(i,b);
                        why="approaching hostage from the side";
                        if(!b->enemy && !b->brStage && !b->openingUntil && door_walk(pos,goal)){
                            memcpy(b->target,goal,12);b->why=why;
                            steer_towards(b,life,goal);
                            if(dist2d(pos,goal)<1.2f){b->fwd*=.5f;b->strafe*=.5f;}
                            combat_tick(i,b,life,team);return 2;
                        }
                    }
                }
            }
        }
    } else {
        // One close guard per free hostage. Other defenders watch routes
        // until a rescue starts, then intercept the moving carrier.
        if(moving>=0 && (freeSlot<0 || rank>=g_hostageN-1 || best<10)){
            goal=g_hostage[moving];why="intercepting hostage carrier";
            u->postId=NULL;
        }else if(freeSlot>=0){
            int h=freeSlot;
            // Claim the closest unguarded room. Extra guards stay on
            // their side of a split building and cover a different sightline.
            if(moving<0){
                if(!u->guardRoom || u->guardRoom>g_hostageN){
                    int guards[MAX_HOSTAGES]={0};
                    for(int j=0;j<H->botCount;j++){
                        int slot=rescueUse[j].guardRoom;
                        if(j!=i && g_bot[j].alive && slot>0 && slot<=g_hostageN)guards[slot-1]++;
                    }
                    float bestRoom=1e9f;
                    for(int r=0;r<g_hostageN;r++){
                        float cost=dist2d(pos,g_hostage[r])+6*fabsf(pos[1]-g_hostage[r][1]);
                        if(guards[r])cost+=35+guards[r]*4+(guards[r]>=2?90:0);
                        if(!strcmp(g_levelKey,"mp_bloodout_Hostage0") &&
                           ((pos[0]<-60)!=(g_hostage[r][0]<-60)) && pos[1]>70)cost+=48;
                        if(cost<bestRoom){h=r;bestRoom=cost;}
                    }
                    u->guardRoom=h+1;
                    u->guardRank=guards[h]?g_hostageN+1:1;
                }
                h=u->guardRoom-1;
                rank=u->guardRank-1;
            }
            goal=rescue_post(i,b,h,rank,rescuers,pos,t);
            why=u->outer?"watching hostage approach":"protecting hostage";
            float range=dist2d(pos,g_hostage[h]);
            int onPost=dist2d(pos,goal)<2.2f && fabsf(pos[1]-goal[1])<1.1f;
            if(!onPost && range>2 && range<6 && dist2d(pos,goal)<4 &&
               fabsf(pos[1]-goal[1])<.6f && !rescue_lift_area(pos)){
                float eye[]={pos[0],pos[1]+1.35f,pos[2]};
                float watch[]={g_hostage[h][0],g_hostage[h][1]+1,g_hostage[h][2]};
                if(!ray_cast(eye,watch,NULL,NULL) && !nav_fixed_wall_blocks(pos,g_hostage[h])){
                    memcpy(u->post,pos,12);onPost=1;
                }
            }
            if(onPost && range>1.25f && !rescue_lift_area(pos) &&
               (dist2d(pos,goal)<.85f || door_walk(pos,goal))){
                if(b->npts)bank_clear_plan(i,b);
                b->why=why;b->progressAt=b->idleAt=t;
                b->strafe=b->fwd=0;
                combat_tick(i,b,life,team);
                if(!b->enemy && g_fight[i].state==CS_IDLE){
                    float scan=.6f*sinf((float)(t%12000)*.0005236f+i);
                    b->turn=turn_input(soldier_yaw(life),u->look+scan,2);
                }
                return 2;
            }
        }
    }
rescue_goal:
    u->since=0;
    if (!goal) return 0;   // hunt
    if(moving>=0 && goal==g_hostage[moving] && carrier!=b->player)
        goal=support_position(i,team,pos,goal,team==rescuers?0:2,t);
    if(team==rescuers && !strcmp(g_levelKey,"mp_bank_Hostage0")){
        int committed=u->lane==2 && u->step>=12 && !u->finished;
        if((moving>=0 && !committed) || u->carrier)u->finished=1;
        else if(rescue_bank_way(i,b,u,life,team,pos,&goal,&why,t))return 2;
    }
    int block=!strcmp(g_levelKey,"mp_bloodout_Hostage0");
    if(block && u->transfer && (u->carrier || moving>=0 ||
       (u->transfer==1 && goal[0]>-62) || (u->transfer==2 && goal[0]<-62))){
        u->transfer=u->exitLane=0;u->exitStep=-1;u->exitRetry=0;
    }
    if(block && !u->carrier && moving<0 && !b->enemy && goal[1]>70.8f){
        if(!u->transfer && pos[1]>70.8f && pos[2]<-32 && pos[2]>-50){
            if(pos[0]<-62.4f && goal[0]>-56 && goal[1]>72)u->transfer=2;
            if(pos[0]>-59 && pos[0]<-40 && pos[1]>72.35f && goal[0]<-65)u->transfer=1;
            if(u->transfer){
                u->exitLane=u->transfer;u->exitStep=-1;
                bank_clear_plan(i,b);
            }
        }
        if(u->transfer && block_egress(u,b,life,pos,-1,t)){
            b->targetFlag=-1;memcpy(b->target,goal,12);
            combat_tick(i,b,life,team);return 2;
        }
    }
    if(block && team==rescuers && moving<0 && goal[0]<-39 && goal[1]>71 && pos[1]<69.1f){
        // Approach from the open street, away from the fenced yard.
        static const float street[]={-32.4f,68.6f,-32.6f},foot[]={-46.3f,68.6f,-36.6f};
        if(pos[0]<-39 || dist2d(pos,street)<3)u->street=1;
        if(!u->street && pos[0]>-39 && pos[0]<30)goal=street;
        else if(goal[1]>72.3f && pos[0]>-46 && dist2d(pos,foot)>1.4f)goal=foot;
    }
    // Face the low barrier squarely. Require the normal physics check for
    // obstacle height, free landing and headroom before starting a vault.
    if(block && team==rescuers && !u->carrier && !b->enemy && goal[0]<-40 &&
       pos[0]>-39.2f && pos[0]<-37.6f && pos[2]>-35.5f && pos[2]<-32.25f &&
       fabsf(pos[1]-68.6f)<.32f && t>=u->fenceRetry){
        if(!u->fenceSince)u->fenceSince=t;
        if(t-u->fenceSince<1450){
            float yaw=soldier_yaw(life);
            b->turn=turn_input(yaw,-1.5707963f,4);b->strafe=0;
            b->fwd=fabsf(wrap_pi(yaw+1.5707963f))<.23f?1.f:0.f;
            if(b->fwd){
                b->buttons|=BTN_SPRINT;
                if(t>=g_mx[i].vaultUntil)movement_force_vault(i,b,t);
            }
            b->why="crossing street barrier";
            return 2;
        }
        u->fenceSince=0;u->fenceRetry=t+3500;
    }else u->fenceSince=0;
    // The rear wall has no walk-through entrance. Go around to the
    // outside of the east doorway before starting the close approach.
    if(block && goal[0]<-71 && goal[2]<-42 && goal[2]>-49 && fabsf(goal[1]-71.6f)<1 &&
       pos[0]<-40 && (pos[2]<-48.6f || (pos[0]>-69.5f && pos[2]<-42.5f) ||
       pos[0]>-62 || pos[2]>-33) && pos[1]<72.45f){
        static const float east[]={-64.9f,71.2f,-38.85f};
        static const float westFoot[]={-59.4f,68.6f,-28.4f};
        // Get to the bottom of the stairs instead of navigating beneath
        // the top landing. Release to the stair guide on the bottom step.
        goal=pos[1]<69.35f && pos[2]>-41 && (pos[0]>-57.6f || pos[2]<-34.5f)?westFoot:east;
    }
    // Compare to the committed destination too. A slowly moving target
    // can move a whole room without ever moving five metres per tick.
    if(dist2d(goal,b->target)>5 || fabsf(goal[1]-b->target[1])>1.5f ||
       (b->npts && b->wp<b->npts && (dist2d(goal,b->planTo)>4 ||
        fabsf(goal[1]-b->planTo[1])>1.45f))){
        b->directAt=0;b->directOk=0;
        b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
    }
    memcpy(b->target, goal, 12);
    b->targetFlag = -1;
    b->why = why;
    if(block && u->carrier && block_egress(u,b,life,pos,moving,t)){
        if(b->npts){b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);}
        return 2;
    }
    if(block && u->dir==-2 && goal[0]<-62 && !b->enemy && rescue_stair(u,b,life,pos,goal,t)){
        if(b->npts)bank_clear_plan(i,b);
        combat_tick(i,b,life,team);return 2;
    }
    if(block && (u->carrier || !b->enemy) && rescue_apartment(u,b,life,pos,goal,t)){
        b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        return 2;
    }
    // Keep walking across the upper landing until clear of the stair.
    // The old plan can still point down the same flight after the climb.
    if(block && goal[1]>72.25f && goal[0]>-55 && pos[1]>72.25f && pos[1]<73.1f &&
       pos[0]<-52.9f && pos[0]>-59.3f && pos[2]>-38.25f && pos[2]<-35.4f &&
       !b->enemy && t>=u->retry){
        float dx=-56.65f-pos[0];
        float z=fabsf(dx)>.38f && pos[2]>-37.5f?-36.7f:-39.25f;
        float yaw=atan2f(dx,z-pos[2]);
        b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        b->why="clearing stair landing";
        b->turn=turn_input(soldier_yaw(life),yaw,4);
        b->fwd=fabsf(wrap_pi(yaw-soldier_yaw(life)))<.5f?.65f:0;
        b->strafe=0;
        float exitPt[]={-56.65f,72.6f,-39.25f};
        if(t%840<380 && fabsf(dx)<.5f && !door_walk(pos,exitPt))b->buttons|=BTN_INTERACT;
        if(!u->landing)u->landing=t;
        if(t-u->landing>4200){u->retry=t+2400;u->landing=0;}
        return 2;
    }
    u->landing=0;
    if(team==rescuers && !b->enemy && dist2d(pos,goal)>6)b->buttons|=BTN_SPRINT;
    if((block || !strcmp(g_levelKey,"xp4_snowcrash_Hostage0")) &&
       rescue_stair(u,b,life,pos,goal,t)){
        if(block){b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);}
        return 2;
    }
    return 1;
}

static void rescue_level_reset(void) { rescueLoadedAt=now_ms();memset(releaseSites,0,sizeof releaseSites);releaseWrite=0;memset(bankLoss,0,sizeof bankLoss); memset(deployed,0,sizeof deployed);rescueWins=-1;roundRead=roundFresh=0; memset(rescueUse,0,sizeof rescueUse);memset(rescueRun,0,sizeof rescueRun);rescuePulse=rescueRead=0;g_extractVisible=0;g_rescueCarries=0;g_rescueAt=0; g_hostageN = 0; g_rescueSeen = 0; g_extractTeam = 0; memset(g_extract, 0, sizeof g_extract); }

// Opt-in route audit. Run one search per tick on the simulation thread.
static volatile LONG rescueAudit;
static void rescue_audit_tick(void){
    if(!rescueAudit)return;
    if(!rescue_mode() || !g_nav || g_navBuilding || !g_extractVisible || !g_hostageN)return;
    int idx=(int)rescueAudit-1,h=idx/2;
    if(h>=g_hostageN){InterlockedExchange(&rescueAudit,0);return;}
    const float *from=(idx&1)?g_hostageHome[h]:g_extract;
    const float *to=(idx&1)?g_extract:g_hostageHome[h];
    static float points[BRAIN_PATH_MAX*3];
    nav_set_path_owner(-1);
    int n=nav_find_path(g_nav,ray_cast,from[0],from[1],from[2],to[0],to[1],to[2],points,BRAIN_PATH_MAX);
    float *end=n?points+(n-1)*3:NULL;
    H->log("rescue audit %s %d %s %.2f %.2f %.2f to %.2f %.2f %.2f nodes %d gap %.2f dy %.2f %s",
           g_levelKey,h,(idx&1)?"out":"in",from[0],from[1],from[2],to[0],to[1],to[2],n,
           end?dist2d(end,to):-1.f,end?end[1]-to[1]:0.f,nav_last_error());
    InterlockedCompareExchange(&rescueAudit,idx+2,idx+1);
}

static void rescue_dump(void)
{
    H->log("rescue: mode %s, %d hostage(s), extraction %.0f %.0f %.0f for team %d, carries seen %u", rescue_mode() ? "on" : "off", g_hostageN,
           g_extract[0], g_extract[1], g_extract[2], g_extractTeam, g_rescueCarries);
    for (int h = 0; h < g_hostageN; h++) H->log("rescue: hostage %d at %.0f %.0f %.0f (started at %.0f %.0f %.0f)", h, g_hostage[h][0], g_hostage[h][1], g_hostage[h][2],
                                                g_hostageHome[h][0], g_hostageHome[h][1], g_hostageHome[h][2]);
}
