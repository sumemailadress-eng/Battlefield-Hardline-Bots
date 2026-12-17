// Hunt goals only steer movement. Hardline's combat checks still decide whether to fire.
typedef struct HuntGoal {
    void *player;
    ULONGLONG life, round, next;
    float goal[3], from[3];
    unsigned attempts;
    int valid;
} HuntGoal;
static HuntGoal hunts[MAX_BOTS];

static int tdm_segment_inside(const float *a, const float *b)
{
    playarea_load();
    if (!g_paN || g_boundsOnly) return 1;
    int steps = (int)(dist2d(a,b) / 1.5f) + 1;
    for (int j = 1; j <= steps; j++) {
        float u = (float)j / steps;
        if (!playarea_inside(a[0]+(b[0]-a[0])*u, a[2]+(b[2]-a[2])*u, 0.4f)) return 0;
    }
    return 1;
}

static int tdm_hunt(int i, Bot *b, int team, const float *pos)
{
    if (!g_nav || g_navBuilding) return 0;
    HuntGoal *hunt=hunts+i;
    ULONGLONG now=now_ms();
    if (hunt->round!=roundStarted || hunt->player!=b->player || hunt->life!=b->spawnAt) {
        memset(hunt,0,sizeof *hunt);
        hunt->round=roundStarted;hunt->life=b->spawnAt;hunt->player=b->player;
    }
    if (now >= hunt->next || (hunt->valid && dist2d(pos,hunt->goal)<3 && now+1500<hunt->next)) {
        float contactScore=95;
        const float *contact=NULL;
        for (int j=0;j<g_playerCount;j++) {
            void *player=g_players[j];
            if (!player_alive_enemy(player,team)) continue;
            void *body=bot_soldier(player);
            if (!body) continue;
            const float *point=soldier_pos(body);
            float score=dist2d(pos,point)+fabsf(point[1]-pos[1])*2;
            if (score<contactScore && playarea_inside(point[0],point[2],0)) {
                contactScore=score;contact=point;
            }
        }
        const float *around=contact?contact:pos;
        unsigned salt=b->seed+(++hunt->attempts)*2654435761u;
        float bearing=contact?atan2f(pos[0]-around[0],pos[2]-around[2]):(salt%628)*0.01f;
        float best=1e9f, goal[3];
        int stalled=hunt->valid && dist2d(pos,hunt->from)<2.2f;
        for (int j=0;j<10;j++) {
            float angle=bearing+j*2.39996f+(salt%17)*0.055f;
            float radius=(contact?7.f:10.f)+(float)((salt+j*7u)%11);
            float x=around[0]+sinf(angle)*radius,z=around[2]+cosf(angle)*radius, point[3];
            if (!nav_snap(g_nav,x,around[1],z,point) || !playarea_inside(point[0],point[2],0.3f) ||
                fabsf(point[1]-around[1])>3.5f ||
                nav_is_water(g_nav,point[0],point[1],point[2]) ||
                (stalled && dist2d(point,hunt->goal)<7)) continue;
            float distance=dist2d(pos,point);
            if (distance<5 || distance>80) continue;
            float score=distance*0.34f+fabsf(point[1]-pos[1])*2.0f+j*0.4f;
            for (int k=0;k<H->botCount;k++) {
                if (k==i || !g_bot[k].alive || hunts[k].round!=roundStarted || hunts[k].next<=now ||
                    !hunts[k].valid || fabsf(hunts[k].goal[1]-point[1])>2) continue;
                if (dist2d(hunts[k].goal,point)<6) score+=8;
            }
            if (score<best) { best=score;memcpy(goal,point,12); }
        }
        hunt->next=now+(best<1e9f?3500+salt%750:1500+salt%500);
        hunt->valid=best<1e9f;
        if (hunt->valid) {
            if (dist2d(goal,b->target)>4 || fabsf(goal[1]-b->target[1])>2) {
                nav_cancel_path(i);b->npts=b->wp=0;b->planAt=0;
            }
            memcpy(hunt->goal,goal,12);memcpy(hunt->from,pos,12);
        }
    }
    if (!hunt->valid) {
        memcpy(b->target,pos,12);
        b->targetFlag=-1;
        return 1;
    }
    b->targetFlag=-1;
    memcpy(b->target,hunt->goal,12);
    return 1;
}
