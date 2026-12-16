typedef struct FootRecovery {
    MotionMemory movement;
    void *soldier;
    ULONGLONG life, round, probeAt, escapeUntil, blockedUntil;
    float escape[3], blockedHeading;
} FootRecovery;
static FootRecovery footRecovery[MAX_BOTS];

static int foot_step_floor(const float *pos, float heading, float distance, float *out)
{
    float start[3]={pos[0]+distance*sinf(heading),pos[1]+1.2f,pos[2]+distance*cosf(heading)};
    float end[3]={start[0],pos[1]-1.05f,start[2]}, normal[3];
    return ray_cast(start,end,out,normal) && normal[1]>0.62f && !last_hit_is_water();
}

static void foot_recovery_tick(int i, Bot *b, void *soldier, ULONGLONG t)
{
    FootRecovery *state=footRecovery+i;
    if (state->soldier!=soldier || state->life!=b->spawnAt || state->round!=roundStarted) {
        memset(state,0,sizeof *state);
        state->soldier=soldier;state->life=b->spawnAt;state->round=roundStarted;
    }
    if ((!b->onFootRoute && t>=state->escapeUntil) || b->enemy || g_fight[i].state!=CS_IDLE ||
        g_gear[i].kind!=GS_NONE || b->doorId || b->openingUntil || b->brStage ||
        b->inVehicle || b->seatedSince || b->action ||
        (b->buttons & (BTN_JUMP|BTN_INTERACT|BTN_FIRE)) || t<g_mx[i].vaultUntil ||
        (b->targetFlag>=0 && b->targetFlag<g_cpCount && in_area(soldier_pos(soldier),&g_fi[b->targetFlag],0.75f))) {
        state->movement.count=0;state->escapeUntil=state->blockedUntil=0;
        return;
    }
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
        static const float angles[]={1.0f,-1.0f,1.8f,-1.8f,2.6f,-2.6f};
        for (int j=0;j<6;j++) {
            int side=(i&1)?j^1:j;
            float point[3];
            if (!foot_step_floor(pos,movement+angles[side],3.2f,point) ||
                !foot_connector(pos,point) || (tdm_mode() && !tdm_segment_inside(pos,point))) continue;
            memcpy(state->escape,point,12);state->escapeUntil=t+2600;state->probeAt=t+330;
            nav_cancel_path(i);resume_drop(i);b->npts=b->wp=0;b->planAt=0;
            steer_towards(b,soldier,point);b->buttons&=~BTN_SPRINT;
            b->why="walking clear of an obstruction";
            bot_outcome(i,"Infantry detour after repeated blockage",t);
            return;
        }
    }
    if (t>=state->probeAt) {
        float floor[3];
        state->probeAt=t+230+(i%5)*35;
        int safe=foot_step_floor(pos,movement,1.65f,floor);
        if (safe && tdm_mode()) safe=tdm_segment_inside(pos,floor);
        if (!safe) { state->blockedHeading=movement;state->blockedUntil=state->probeAt; }
        else state->blockedUntil=0;
    }
    if (t<state->blockedUntil && fabsf(wrap_pi(movement-state->blockedHeading))<0.70f) {
        b->fwd=b->strafe=0;
        b->buttons &= ~BTN_SPRINT;
    }
}
