typedef struct FootRecovery {
    MotionMemory movement;
    void *soldier;
    ULONGLONG life, round, probeAt, escapeUntil, blockedUntil;
    float escape[3], blockedHeading;
    ULONGLONG reconnectAt, reconnectUntil, lastWait, avoidUntil;
    float anchor[3], avoid[3], reconnect[3];
    int stepDown;
    ULONGLONG progressSince,lastOrder;
    float progressPos[3];
} FootRecovery;
static FootRecovery footRecovery[MAX_BOTS];

static int foot_step_floor(const float *pos, float heading, float distance, float *out)
{
    float start[3]={pos[0]+distance*sinf(heading),pos[1]+1.2f,pos[2]+distance*cosf(heading)};
    float end[3]={start[0],pos[1]-1.05f,start[2]}, normal[3];
    return ray_cast(start,end,out,normal) && normal[1]>0.62f && !last_hit_is_water();
}

// A soldier can spawn above the walkable grid on a low prop.
// No planned waypoint exists yet, so walk_descent cannot run. Check
// the actual supporting surface along the whole width of a short step.
static int foot_low_step(const float *p,const float *q)
{
    float d=dist2d(p,q),drop=p[1]-q[1];
    if(d<.25f || d>3.3f || drop<.45f || drop>2.15f ||
       !landing_clear(p,q))return 0;
    float x=(q[0]-p[0])/d,z=(q[2]-p[2])/d;
    for(float r=.38f;r<d;r+=.38f)for(int k=-1;k<=1;k++){
        float up[]={p[0]+r*x+.28f*k*z,p[1]+.4f,p[2]+r*z-.28f*k*x};
        float down[]={up[0],q[1]-.26f,up[2]},hit[3],normal[3];
        if(!ray_cast(up,down,hit,normal) || last_hit_is_water() ||
           normal[1]<.62f || hit[1]>p[1]+.2f || hit[1]<q[1]-.25f)return 0;
    }
    return 1;
}

// A unit waiting on an unreachable path is applying zero movement,
// so a throttle-based stall test will never see it. Move to a reachable
// floor sample with usable onward space. Keep a started search alive
// while taking this short step and yield as soon as its route arrives.
static void foot_reconnect(int i,Bot *b,void *soldier,FootRecovery *s,ULONGLONG t)
{
    const float *pos=soldier_pos(soldier);
    if(!g_nav || g_navBuilding || nav_is_water(g_nav,pos[0],pos[1],pos[2]))return;
    if(!s->lastWait || t>s->lastWait+750 || dist2d(s->anchor,pos)>2.4f ||
       fabsf(s->anchor[1]-pos[1])>1.15f){
        s->reconnectAt=t+3200+(i%7)*95;
        memcpy(s->anchor,pos,12);
        if(!s->lastWait || t>s->lastWait+750)s->reconnectUntil=0;
    }
    s->lastWait=t;
    if(t>=s->reconnectAt && t>=s->reconnectUntil){
        float best=-1e6f,heading=atan2f(b->target[0]-pos[0],b->target[2]-pos[2]);
        s->reconnectAt=t+4200+(i%5)*170;
        for(int j=0;j<16;j++){
            float a=heading+j*.78539816f,r=j<8?4.2f:2.1f;
            float p[3];
            if(!nav_snap(g_nav,pos[0]+r*sinf(a),pos[1],pos[2]+r*cosf(a),p))continue;
            float distance=dist2d(pos,p);
            if(distance<1.35f || distance>5.5f || fabsf(p[1]-pos[1])>1.55f ||
               nav_fixed_wall_blocks(pos,p) || nav_is_water(g_nav,p[0],p[1],p[2]) ||
               (tdm_mode() && !tdm_segment_inside(pos,p)))continue;
            int clearance=nav_node_clearance(g_nav,p[0],p[1],p[2]);
            float value=dist2d(pos,b->target)-dist2d(p,b->target)+
                .6f*distance+1.5f*clearance+fabsf(b->target[1]-pos[1])-fabsf(b->target[1]-p[1]);
            if(t<s->avoidUntil && dist2d(s->avoid,p)<2.5f)value-=10;
            if(value<=best || !foot_connector(pos,p))continue;
            for(int q=0;q<H->botCount;q++){
                Bot *o=g_bot+q;
                if(q!=i && o->alive && !o->inVehicle && fabsf(o->lastPos[1]-p[1])<1.6f &&
                   dist2d(o->lastPos,p)<1.8f)value-=4;
            }
            if(value>best){best=value;memcpy(s->reconnect,p,12);}
        }
        s->stepDown=0;
        if(best< -1e5f && t>=b->spawnAt+5500 && !ladder_supported(pos)){
            for(int j=0;j<12;j++){
                float a=heading+((j+1)/2)*(j&1?1:-1)*.52359878f;
                float p[3];
                if(!nav_snap(g_nav,pos[0]+2.3f*sinf(a),pos[1]-1.4f,pos[2]+2.3f*cosf(a),p) ||
                   dist2d(p,pos)<1.2f || nav_is_water(g_nav,p[0],p[1],p[2]) ||
                   !playarea_inside(p[0],p[2],1) || (tdm_mode() && !tdm_segment_inside(pos,p)) ||
                   nav_node_clearance(g_nav,p[0],p[1],p[2])<1 || !foot_low_step(pos,p))continue;
                best=1;s->stepDown=1;memcpy(s->reconnect,p,12);break;
            }
        }
        if(best>-1e5f){
            memcpy(s->avoid,pos,12);s->avoidUntil=t+16000;
            s->reconnectUntil=t+2500;s->probeAt=t+250;
            b->directAt=b->waitDirAt=0;
            bot_outcome(i,"Moving to an open route entry",t);
        }else{
            // No safe step. Request a fresh search, never push at a wall.
            if(nav_path_state(i,NULL)==0){
                resume_drop(i);b->planAt=0;b->fixedDetourUntil=t+4900;
            }
        }
    }
    if(t>=s->reconnectUntil)return;
    if(dist2d(pos,s->reconnect)<.85f || (t>=s->probeAt &&
        !foot_connector(pos,s->reconnect) && !(s->stepDown && foot_low_step(pos,s->reconnect)))){
        s->reconnectUntil=0;b->directAt=0;
        return;
    }
    if(t>=s->probeAt)s->probeAt=t+280;
    steer_towards(b,soldier,s->reconnect);
    b->buttons&=~BTN_SPRINT;b->why="moving to an open route entry";
}
static void foot_recovery_tick(int i, Bot *b, void *soldier, ULONGLONG t)
{
    FootRecovery *state=footRecovery+i;
    if (state->soldier!=soldier || state->life!=b->spawnAt || state->round!=roundStarted) {
        memset(state,0,sizeof *state);
        state->soldier=soldier;state->life=b->spawnAt;state->round=roundStarted;
    }
    if ((descent[i].active && b->why && !strcmp(b->why,"descending to checked landing")) ||
        b->enemy || g_fight[i].state!=CS_IDLE ||
        g_gear[i].kind!=GS_NONE || b->doorId || b->openingUntil || b->brStage ||
        b->inVehicle || b->seatedSince || b->action ||
        (b->buttons & (BTN_INTERACT|BTN_FIRE)) || b->doorCross || b->takingAt ||
        (b->targetFlag>=0 && b->targetFlag<g_cpCount &&
         fabsf(soldier_pos(soldier)[1]-g_fi[b->targetFlag].pos[1])<1.65f &&
         in_area(soldier_pos(soldier),&g_fi[b->targetFlag],0.75f))) {
        state->movement.count=0;state->escapeUntil=state->blockedUntil=0;
        return;
    }
    // The old timers only counted uninterrupted movement orders.
    // Waiting for a plan, zero steering at a stacked waypoint and a
    // brief switch to a different plan must share a progress clock.
    const float *here=soldier_pos(soldier);
    int walking=b->onFootRoute || b->routeWaiting;
    if(walking && t>=g_mx[i].vaultUntil && !(b->buttons&BTN_JUMP) &&
       g_nav && !g_navBuilding && (dist2d(here,b->target)>3 || fabsf(here[1]-b->target[1])>1.5f)){
        if(!state->progressSince || t>state->lastOrder+1800 ||
           dist2d(here,state->progressPos)>2.25f || fabsf(here[1]-state->progressPos[1])>.9f){
            state->progressSince=t;memcpy(state->progressPos,here,12);
        }
        state->lastOrder=t;
        if(t>=state->progressSince+5800 && t>=state->escapeUntil &&
           !nav_is_water(g_nav,here[0],here[1],here[2]) && !ladder_supported(here)){
            state->progressSince=t;
            // Try an onward leg on the current route before discarding it.
            if(b->wp>=0 && b->wp<b->npts){
                for(int k=b->wp+1;k<b->npts && k<=b->wp+4;k++){
                    const float *next=b->path+3*k;
                    if(dist2d(here,next)>8 || fabsf(next[1]-here[1])>1.4f)break;
                    if(dist2d(here,next)<1.4f || !foot_connector(here,next) ||
                       nav_fixed_wall_blocks(here,next) || (tdm_mode() && !tdm_segment_inside(here,next)))continue;
                    b->wp=k;state->blockedUntil=0;state->movement.count=0;
                    steer_towards(b,soldier,next);b->buttons&=~BTN_SPRINT;
                    b->why="rejoining route beyond blockage";return;
                }
            }
            // Allow a checked step down a slope even if the flat-floor
            // probe cannot reach the next tread. Require a continuous
            // connector and a free position beyond the landing.
            float candidate[3],best=-1e6f;
            float heading=atan2f(b->target[0]-here[0],b->target[2]-here[2]);
            for(int j=0;j<24;j++){
                float a=heading+(j%8)*.78539816f;
                float d=j<8?2.5f:j<16?1.45f:4.f;
                float top[]={here[0]+sinf(a)*d,here[1]+1.4f,here[2]+cosf(a)*d};
                float down[]={top[0],here[1]-fminf(2.5f,.8f*d),top[2]},q[3],normal[3];
                if(!ray_cast(top,down,q,normal) || normal[1]<.62f || last_hit_is_water() ||
                   !playarea_inside(q[0],q[2],1) || nav_fixed_wall_blocks(here,q) ||
                   (tdm_mode() && !tdm_segment_inside(here,q)) || !foot_connector(here,q))continue;
                float snapped[3];
                if(!nav_snap(g_nav,q[0],q[1],q[2],snapped) || dist2d(snapped,q)>2.25f ||
                   fabsf(snapped[1]-q[1])>1.1f)continue;
                float value=dist2d(here,b->target)-dist2d(q,b->target)+
                    fabsf(here[1]-b->target[1])-fabsf(q[1]-b->target[1])+.55f*d;
                if(t<state->avoidUntil && dist2d(q,state->avoid)<2.3f)value-=10;
                for(int k=0;k<H->botCount;k++)if(k!=i && g_bot[k].alive && !g_bot[k].inVehicle &&
                    fabsf(g_bot[k].lastPos[1]-q[1])<1.45f && dist2d(q,g_bot[k].lastPos)<1.45f)value-=5;
                if(value>best){best=value;memcpy(candidate,q,12);}
            }
            if(best>-1e5f && (!b->routeWaiting || nav_path_state(i,NULL)==0)){
                memcpy(state->avoid,here,12);state->avoidUntil=t+14500;
                memcpy(state->escape,candidate,12);state->escapeUntil=t+1950;
                state->probeAt=t+250;state->movement.count=0;state->blockedUntil=0;
                if(b->wp>=0 && b->wp<b->npts){
                    const float *bad=b->path+b->wp*3;
                    if(dist2d(bad,here)<5)nav_walk_loop(i,g_nav,bad);
                }
                b->wp=b->npts=0;b->route=b->lroute=-1;
                b->fixedDetourUntil=t+9000;b->trailRetryAt=t+11000;
                resume_drop(i);b->planAt=0;
                bot_outcome(i,"Reconnecting after no physical progress",t);
            }else if(nav_path_state(i,NULL)==0){
                resume_drop(i);b->wp=b->npts=0;b->planAt=0;b->fixedDetourUntil=t+6500;
            }
        }
    }
    if(b->routeWaiting && t>=state->escapeUntil && !(b->buttons&BTN_JUMP) &&
       t>=g_mx[i].vaultUntil){
        foot_reconnect(i,b,soldier,state,t);
        return;
    }
    state->reconnectUntil=0;
    // Missing a movement order for one tick during a replan or a vault
    // attempt must not erase a failed approach. motion_record expires
    // samples after a long gap and ignores actual changes in elevation.
    if ((!b->onFootRoute && t>=state->escapeUntil) ||
        (b->buttons & BTN_JUMP) || t<g_mx[i].vaultUntil) return;
    const float *pos=soldier_pos(soldier);
    if (g_nav && !g_navBuilding && nav_is_water(g_nav,pos[0],pos[1],pos[2])) {
        state->movement.count=0;state->escapeUntil=state->blockedUntil=0;
        return;
    }
    if (t<state->escapeUntil) {
        int canContinue=dist2d(pos,state->escape)>0.85f && fabsf(pos[1]-state->escape[1])<1.6f;
        if (canContinue && t>=state->probeAt) {
            state->probeAt=t+330;
            canContinue=foot_connector(pos,state->escape);
        }
        if (canContinue) {
            steer_towards(b,soldier,state->escape);
            b->buttons &= ~BTN_SPRINT;
            b->why="walking clear of an obstruction";
            return;
        }
        state->escapeUntil=0;
        resume_drop(i);b->npts=b->wp=0;b->planAt=0;
    }
    if (fabsf(b->fwd)+fabsf(b->strafe)<0.22f) return;
    float movement=soldier_yaw(soldier)+atan2f(b->strafe*g_strafeSign,b->fwd);
    int issue=motion_record(&state->movement,pos,t,1);
    if (issue) {
        // A short escape must leave a usable onward leg. Penalize the
        // failed approach only for this bot, without erasing a shared route.
        static const float angles[]={.9f,-.9f,1.55f,-1.55f,2.4f,-2.4f};
        const float *goal=b->target;
        if(b->wp>=0 && b->wp+1<b->npts)goal=b->path+3*(b->wp+1);
        float best=-1e6f,escape[3];
        for(int j=0;j<6;j++){
            int side=(i&1)?j^1:j;
            float point[3];
            if(!foot_step_floor(pos,movement+angles[side],3.2f,point) ||
               !foot_connector(pos,point) || (tdm_mode() && !tdm_segment_inside(pos,point)))continue;
            float gap=dist2d(point,goal);
            float score=dist2d(pos,goal)-gap-fabsf(point[1]-pos[1]);
            if(gap<12 && fabsf(goal[1]-point[1])<1.4f && foot_connector(point,goal))score+=5;
            for(int q=0;q<H->botCount;q++){
                Bot *other=g_bot+q;
                if(q!=i && other->alive && !other->inVehicle &&
                   fabsf(other->lastPos[1]-point[1])<1.6f && dist2d(point,other->lastPos)<1.6f)score-=4;
            }
            if(score>best){best=score;memcpy(escape,point,12);}
        }
        if(g_nav && !g_navBuilding){
            float blocked[]={pos[0]+2*sinf(movement),pos[1],pos[2]+2*cosf(movement)};
            nav_walk_loop(i,g_nav,blocked);
            b->fixedDetourUntil=t+8000;b->trailRetryAt=t+10000;
        }
        nav_cancel_path(i);resume_drop(i);b->npts=b->wp=0;b->planAt=0;
        b->route=b->lroute=-1;b->buttons&=~BTN_SPRINT;
        if(best>-1e5f){
            memcpy(state->escape,escape,12);state->escapeUntil=t+2300;state->probeAt=t+280;
            steer_towards(b,soldier,escape);
            b->why="walking clear of an obstruction";
        }else{
            b->fwd=b->strafe=0;
            b->why="replanning from a blocked passage";
        }
        bot_outcome(i,"Infantry detour after repeated blockage",t);
        return;
    }
    if (t>=state->probeAt) {
        float floor[3];
        state->probeAt=t+230+(i%5)*35;
        int safe=foot_step_floor(pos,movement,1.65f,floor);
        if(!safe && b->wp>=0 && b->wp<b->npts){
            const float *q=b->path+3*b->wp;
            float drop=pos[1]-q[1],d=dist2d(pos,q);
            if(drop>.25f && drop<2.5f && d>.3f && d<5 &&
               fabsf(wrap_pi(movement-atan2f(q[0]-pos[0],q[2]-pos[2])))<.32f &&
               nav_stair_clear(ray_cast,pos,q) && !nav_fixed_wall_blocks(pos,q)){
                memcpy(floor,q,12);safe=1;
            }
        }
        if (safe && tdm_mode()) safe=tdm_segment_inside(pos,floor);
        if (!safe) { state->blockedHeading=movement;state->blockedUntil=state->probeAt; }
        else state->blockedUntil=0;
    }
    if (t<state->blockedUntil && fabsf(wrap_pi(movement-state->blockedHeading))<0.70f) {
        b->fwd=b->strafe=0;
        b->buttons &= ~BTN_SPRINT;
    }
}
