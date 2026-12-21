// Infantry ladder links. Geometry suggests a trial; only observed ascents or editor marks persist.
#define LADDER_MAX 96
typedef struct Ladder { float foot[3], landing[3], facing; unsigned linked; } Ladder;
typedef struct LadderRide {
    Ladder path;
    ULONGLONG life, advanced, retry, started;
    float lastHeight;
    int active, down, trial;
} LadderRide;
typedef struct LadderWatch {
    void *player,*soldier;
    float previous[3],foot[3],facing;
    ULONGLONG at;
    int climbing,steps,unsupported;
    ULONGLONG completed;
} LadderWatch;
static Ladder ladders[LADDER_MAX];
static LadderRide ladderRide[MAX_BOTS];
static LadderWatch ladderWatch[128];
static int ladderCount,ladderLoaded;
static ULONGLONG nextLadderProbe;
static void say_to(const char *player,const char *fmt,...);
typedef struct { char who[64]; float foot[3],facing; ULONGLONG at; } LadderMark;
static LadderMark ladderMarks[32];
static int ladder_at_lift(const float *p,const float *landing);

static void ladder_reset(void)
{
    ladderCount=ladderLoaded=0;nextLadderProbe=0;memset(ladderMarks,0,sizeof ladderMarks);
    memset(ladderRide,0,sizeof ladderRide);
    memset(ladderWatch,0,sizeof ladderWatch);
}
static int ladder_supported(const float *p)
{
    float a[3]={p[0],p[1]+0.45f,p[2]},b[3]={p[0],p[1]-0.9f,p[2]},h[3],normal[3];
    return ray_cast(a,b,h,normal) && normal[1]>0.65f && !last_hit_is_water();
}
static int ladder_face(const float *p,float yaw)
{
    float a[3]={p[0],p[1]+1.25f,p[2]},b[3]={a[0]+1.5f*sinf(yaw),a[1],a[2]+1.5f*cosf(yaw)},h[3],normal[3];
    return ray_cast(a,b,h,normal) && fabsf(normal[1])<0.45f;
}
static int ladder_valid(const Ladder *l)
{
    for(int a=0;a<3;a++)if(!isfinite(l->foot[a]) || !isfinite(l->landing[a]))return 0;
    return isfinite(l->facing) && l->landing[1]-l->foot[1]>=2.6f && dist2d(l->foot,l->landing)<=4;
}
static int ladder_store(const Ladder *l)
{
    if(!ladder_valid(l) || ladder_at_lift(l->foot,l->landing))return 0;
    for(int j=0;j<ladderCount;j++)if(dist2d(ladders[j].foot,l->foot)<1.8f &&
        fabsf(ladders[j].foot[1]-l->foot[1])<1.5f && fabsf(ladders[j].landing[1]-l->landing[1])<1.5f)return 1;
    if(ladderCount>=LADDER_MAX)return 0;
    char path[200];map_path(path,sizeof path,"Thugbot_learned",".ladders");
    FILE *f=fopen(path,"a");if(!f)return 0;
    int wrote=fprintf(f,"ladder %.2f %.2f %.2f %.2f %.2f %.2f %.4f\n",l->foot[0],l->foot[1],l->foot[2],l->landing[0],l->landing[1],l->landing[2],l->facing);
    if(fclose(f) || wrote<0)return 0;
    ladders[ladderCount++]=*l;
    H->log("ladder learned: %s foot %.1f %.1f %.1f landing %.1f %.1f %.1f",g_levelKey,l->foot[0],l->foot[1],l->foot[2],l->landing[0],l->landing[1],l->landing[2]);
    return 1;
}
static void ladder_load_links(void)
{
    if(!g_levelKey[0])return;
    if(!ladderLoaded){
        char path[200],line[180];map_path(path,sizeof path,"Thugbot_learned",".ladders");
        FILE *f=fopen(path,"r");
        if(f){
            while(ladderCount<LADDER_MAX && fgets(line,sizeof line,f)){
                Ladder l={0};
                if(sscanf(line,"ladder %f %f %f %f %f %f %f",&l.foot[0],&l.foot[1],&l.foot[2],
                    &l.landing[0],&l.landing[1],&l.landing[2],&l.facing)==7 && ladder_valid(&l))ladders[ladderCount++]=l;
            }
            fclose(f);
        }
        // Placed warehouse ladders. Retain user marks and validate the
        // approach, vertical face and upper floor before adding a shortcut.
        if(!strcmp(g_levelKey,"mp_growhouse_Heist0")){
            static const Ladder fixed[]={
              {{21.72f,64.1f,248.48f},{21.72f,72.2f,250.55f},0},
              {{13.62f,64.1f,268.f},{15.65f,72.2f,268.f},1.570796f},
              {{19.2f,72.2f,261.2f},{19.2f,76.7f,259.2f},3.141593f}};
            for(int k=0;k<3 && ladderCount<LADDER_MAX;k++){
                const Ladder *l=fixed+k;
                int seen=0;
                for(int j=0;j<ladderCount;j++)if(dist2d(ladders[j].foot,l->foot)<1.8f && fabsf(ladders[j].foot[1]-l->foot[1])<1.5f)seen=1;
                if(!seen && ladder_supported(l->foot) && ladder_supported(l->landing) && ladder_face(l->foot,l->facing))ladders[ladderCount++]=*l;
            }
        }
        ladderLoaded=1;
    }
    if(!g_nav || g_navBuilding)return;
    for(int j=0;j<ladderCount;j++){
        Ladder *l=&ladders[j];if(l->linked==g_nav->serial)continue;
        float foot[3],landing[3];
        if(!nav_snap(g_nav,l->foot[0],l->foot[1],l->foot[2],foot) || !nav_snap(g_nav,l->landing[0],l->landing[1],l->landing[2],landing) ||
           fabsf(foot[1]-l->foot[1])>1.8f || fabsf(landing[1]-l->landing[1])>1.8f || dist2d(foot,l->foot)>3.5f || dist2d(landing,l->landing)>3.5f){l->linked=g_nav->serial;continue;}
        float cost=2*(l->landing[1]-l->foot[1])+3;
        int up=nav_add_link(g_nav,l->foot,l->landing,cost),down=nav_add_link(g_nav,l->landing,l->foot,cost);
        H->log("ladder grid: %d up %d down %d",j,up,down);
        l->linked=g_nav->serial;
    }
}
static void ladder_mark(const char *who,const float *p,float facing)
{
    ULONGLONG now=now_ms();LadderMark *m=NULL;
    for(int k=0;k<32;k++){
        LadderMark *slot=ladderMarks+k;
        if(slot->who[0] && !strcmp(slot->who,who) && now-slot->at<600000){m=slot;break;}
        if(!m && (!slot->who[0] || now-slot->at>=600000))m=slot;
    }
    if(!m){say_to(who,"Thugbot: all ladder marks are in use.");return;}
    if(!m->who[0] || strcmp(who,m->who) || now-m->at>=600000){
        if(!ladder_supported(p)){say_to(who,"Thugbot: stand at the foot facing the ladder.");return;}
        snprintf(m->who,sizeof m->who,"%s",who);memcpy(m->foot,p,12);m->facing=facing;m->at=now;
        say_to(who,"Thugbot: foot marked. Climb out and type !ladder on the landing.");return;
    }
    Ladder l={0};memcpy(l.foot,m->foot,12);memcpy(l.landing,p,12);l.facing=m->facing;
    m->who[0]=0;
    say_to(who,ladder_supported(p) && ladder_store(&l)?"Thugbot: ladder saved.":"Thugbot: could not save these ladder endpoints.");
}
static int ladder_observing(int j){return ladderWatch[j].climbing || now_ms()<ladderWatch[j].completed;}
static void ladder_observe(int j,void *pl,void *s,ULONGLONG t)
{
    LadderWatch *w=&ladderWatch[j];const float *p=soldier_pos(s);
    if(w->player!=pl || w->soldier!=s || t-w->at>950){
        memset(w,0,sizeof *w);w->player=pl;w->soldier=s;w->at=t;memcpy(w->previous,p,12);return;
    }
    if(t-w->at<250)return;
    float dy=p[1]-w->previous[1],side=dist2d(p,w->previous),speed=dy*1000/(t-w->at);
    if(!w->climbing && speed>0.45f && speed<4.8f && side<0.65f && ladder_supported(w->previous)){
        float yaw=soldier_yaw(s);
        if(ladder_face(w->previous,yaw)){memcpy(w->foot,w->previous,12);w->facing=yaw;w->steps=w->unsupported=0;w->climbing=1;}
    }
    if(w->climbing){
        int supported=ladder_supported(p);
        if(speed>5.5f || dy< -0.5f || dist2d(w->foot,p)>3.8f)w->climbing=0;
        else if(w->steps>=3 && w->unsupported>=2 && p[1]-w->foot[1]>=2.6f && supported){
            Ladder l={0};memcpy(l.foot,w->foot,12);memcpy(l.landing,p,12);l.facing=w->facing;
            if(ladder_store(&l))w->completed=t+2000;
            w->climbing=0;
        }else if(w->steps>=2 && supported && dy>0.12f)w->climbing=0;
        else if(dy>0.12f && side<0.8f){w->steps++;if(!supported)w->unsupported++;}
        else if(p[1]<=w->foot[1]+0.2f)w->climbing=0;
    }
    w->at=t;memcpy(w->previous,p,12);
}
static int ladder_tick(int i,Bot *b,void *s,const float *p,ULONGLONG t)
{
    LadderRide *r=&ladderRide[i];
    if(r->life!=b->spawnAt){memset(r,0,sizeof *r);r->life=b->spawnAt;}
    if(!g_nav || b->inVehicle || b->takingAt){r->active=0;return 0;}
    if(!r->active){
        if(t<r->retry)return 0;
        r->retry=t+350+(i%5)*30;
        const float *next=b->wp<b->npts && b->wp>=0?b->path+3*b->wp:b->target;
        for(int j=0;j<ladderCount && !r->active;j++)for(int down=0;down<=1;down++){
            Ladder *l=&ladders[j];const float *a=down?l->landing:l->foot,*z=down?l->foot:l->landing;
            if(dist2d(p,a)>4.5f || fabsf(p[1]-a[1])>1.5f)continue;
            int going=dist2d(b->target,z)<5 && fabsf(b->target[1]-z[1])<2;
            for(int k=b->wp;k>=0 && k<b->npts && k<b->wp+3;k++)
                if(dist2d(b->path+3*k,z)<3 && fabsf(b->path[k*3+1]-z[1])<1.8f)going=1;
            if(going){r->path=*l;r->active=1;r->down=down;r->trial=0;break;}
        }
        if(!r->active){
            // A mapped rising stairway already provides a way up. Never
            // probe the wall beside it just because the exit is overhead.
            // A speculative climb is a fallback for a failed walk search.
            // Keep an active path and allow an in-flight search to finish.
            int request=nav_path_state(i,NULL);
            if((b->wp>=0 && b->wp<b->npts) || request>0 ||
               (p[1]>220 && b->target[1]>p[1]+2 && !strcmp(g_levelKey,"mp_downtown_Heist0")))
                return 0;
            // The Hills stairwell overlaps the hostage floor in X/Z.
            // Use its walkable approaches instead of probing the wall below.
            if(!strcmp(g_levelKey,"mp_hills_Hostage0") &&
               p[0]>24 && p[0]<50 && p[1]>302 && p[1]<310 &&
               p[2]>-12 && p[2]<33)return 0;
            // Test an obstructed approach to a nearby higher route point. A plain wall times out.
            const float *goal=next;
            if(goal[1]-p[1]<2.6f && dist2d(p,b->target)<16)goal=b->target;
            float rise=goal[1]-p[1],dist=dist2d(p,goal);
            if(t<nextLadderProbe || rise<2.6f || rise>22 || dist>16 || dist<0.1f || b->enemy)return 0;
            nextLadderProbe=t+220;
            float yaw=atan2f(goal[0]-p[0],goal[2]-p[2]);
            if(!ladder_face(p,yaw) || !ladder_supported(p))return 0;
            float x=p[0]+1.9f*sinf(yaw),z=p[2]+1.9f*cosf(yaw);
            float a[3]={x,goal[1]+1.6f,z},end[3]={x,p[1]+2.5f,z},landing[3],normal[3];
            if(!ray_cast(a,end,landing,normal) || normal[1]<0.7f || fabsf(landing[1]-goal[1])>2 || last_hit_is_water())return 0;
            if(nav_fixed_wall_blocks(p,landing) || ladder_at_lift(p,landing))return 0;
            memset(&r->path,0,sizeof r->path);memcpy(r->path.foot,p,12);memcpy(r->path.landing,landing,12);r->path.facing=yaw;
            r->trial=1;r->active=1;r->down=0;
        }
        r->started=r->advanced=t;r->lastHeight=p[1];
    }
    Ladder *l=&r->path;const float *entry=r->down?l->landing:l->foot,*exit=r->down?l->foot:l->landing;
    float signedStep=(p[1]-r->lastHeight)*(r->down?-1.f:1.f);
    if(signedStep>0.65f && (signedStep>0.45f+5.5f*(t-r->advanced)/1000.f || t-r->advanced>1200)){r->active=0;r->retry=t+8000;return 0;}
    if(signedStep>0.28f){r->lastHeight=p[1];r->advanced=t;}
    float gain=(p[1]-entry[1])*(r->down?-1.f:1.f);
    if(gain>2 && t-r->started>=500 && fabsf(p[1]-exit[1])<0.85f && dist2d(p,exit)<2 && ladder_supported(p)){
        H->log("ladder arrival: %s %s %.1f m in %.1f s",(char*)b->player+OFF_PLAYER_NAME,r->down?"descended":"climbed",gain,(t-r->started)/1000.f);
        if(r->trial){memcpy(l->landing,p,12);ladder_store(l);}
        r->active=0;r->retry=t+1800;b->npts=0;b->planAt=0;return 0;
    }
    if(t-r->advanced>(gain>0.5f?4000u:3000u) || dist2d(p,entry)>5 || gain< -1.5f){
        r->active=0;r->retry=t+(r->trial?30000:12000);b->planAt=0;b->npts=0;return 0;
    }
    b->buttons&=~(BTN_FIRE|BTN_SPRINT|BTN_JUMP|BTN_CROUCH);b->strafe=0;
    float yaw=l->facing;
    if(gain>2 && fabsf(p[1]-exit[1])<0.85f && dist2d(p,exit)>0.5f){
        yaw=atan2f(exit[0]-p[0],exit[2]-p[2]);b->fwd=0.7f;b->why="stepping off ladder";
    }else if(gain<0.45f && dist2d(p,entry)>0.85f){
        yaw=atan2f(entry[0]-p[0],entry[2]-p[2]);b->fwd=0.75f;b->why="approaching ladder";
    }else{
        b->fwd=r->down?-0.85f:1.f;
        if(gain<0.5f && (t-r->started)%850<140)b->buttons|=BTN_INTERACT;
        b->why=r->down?"descending ladder":r->trial?"testing ladder approach":"climbing ladder";
    }
    float err=wrap_pi(yaw-soldier_yaw(s));
    b->turn=turn_input(soldier_yaw(s),yaw,3.f);if(fabsf(err)>0.7f)b->fwd=0;
    return 1;
}
