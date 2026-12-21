// Thugbot elevators (included by brain.inc after editor.inc). Downtown's towers: an elevator is called / sent with E.
//
//   Where they are: learned from players - someone who rises (or drops) 8 m+ while moving under 3 m sideways within
//   20 s rode an elevator: the bottom and top spots become a lift - and from the editor ("!lift" at the bottom, then
//   "!lift" at the top). Kept in Thugbot_learned\<level>.lifts ("lift x y z x y z").
//   Using them: each lift is a grid link both ways (cost 25 m) so routes may go through it; a bot at one end whose
//   route goes to the other presses E every 1.5 s and waits (up to 25 s) until it has been carried there.

#define MAX_LIFTS 32
typedef struct Lift {
    float a[3], b[3];                // Cab centers at the bottom and top
    float landing[2][3];            // Connected grid points on the hall side
    float door[2][3];
    ULONGLONG scanAt[2], interactAt;
    int links[2], doorKnown[2], doorOpen[2];
} Lift;
typedef enum LiftPhase { LIFT_IDLE, LIFT_BOARD, LIFT_RIDE, LIFT_EXIT, LIFT_LADDER } LiftPhase;
typedef struct LiftUse {
    LiftPhase phase;
    int stairSide,stairAt,stairHaul;
    ULONGLONG stairSince,stairPause;
    float stairGap;
    int index, end, nextPoint, tower, rotate;
    ULONGLONG spawnAt, since, cooldown, lobbySince, alternateUntil;
} LiftUse;
static LiftUse g_liftUse[MAX_BOTS];
static Lift g_lifts[MAX_LIFTS];
static int g_liftN, g_liftsLoaded, g_liftLinked;
static float g_liftPending[3]; static int g_liftPendingSet;   // editor: first "!lift"

// A guard stationed inside an elevator can accidentally call it
// while opening doors, abandoning the hostage on a different floor.
static int rescue_lift_area(const float *p)
{
    for(int k=0;k<g_liftN;k++){
        const Lift *l=g_lifts+k;
        if(l->b[1]-l->a[1]<8)continue;
        if((fabsf(p[1]-l->a[1])<2 && dist2d(p,l->a)<4) ||
           (fabsf(p[1]-l->b[1])<2 && dist2d(p,l->b)<4))return 1;
    }
    return 0;
}

static int ladder_at_lift(const float *p,const float *landing)
{
    for(int k=0;k<g_liftN;k++){
        Lift *l=&g_lifts[k];
        if(l->b[1]-l->a[1]>=8 && dist2d(p,l->a)<3 && fabsf(p[1]-l->a[1])<2 &&
           dist2d(landing,l->b)<4 && fabsf(landing[1]-l->b[1])<2)return 1;
    }
    return 0;
}

#include "ladders.inc"

static void lifts_path(char *out, size_t n) { map_path(out, n, "Thugbot_learned", ".lifts"); }
static void lifts_save(void)
{
    char path[160]; lifts_path(path, sizeof path);
    FILE *f = fopen(path, "w"); if (!f) return;
    for (int i = 0; i < g_liftN; i++) fprintf(f, "lift %.1f %.1f %.1f %.1f %.1f %.1f\n", g_lifts[i].a[0], g_lifts[i].a[1], g_lifts[i].a[2], g_lifts[i].b[0], g_lifts[i].b[1], g_lifts[i].b[2]);
    fclose(f);
}
static void lifts_load(void)
{
    if (g_liftsLoaded || !g_levelKey[0]) return;
    g_liftsLoaded = 1; g_liftN = 0; g_liftLinked = 0;
    char path[160], line[160]; lifts_path(path, sizeof path);
    FILE *f = fopen(path, "r"); if (!f) return;
    while (fgets(line, sizeof line, f) && g_liftN < MAX_LIFTS) {
        Lift *l = &g_lifts[g_liftN];
        memset(l, 0, sizeof *l);
        l->links[0] = l->links[1] = -1;
        if (sscanf(line, "lift %f %f %f %f %f %f", &l->a[0], &l->a[1], &l->a[2], &l->b[0], &l->b[1], &l->b[2]) != 6) continue;
        if (isfinite(l->a[0]) && isfinite(l->a[1]) && isfinite(l->a[2]) &&
            isfinite(l->b[0]) && isfinite(l->b[1]) && isfinite(l->b[2]) &&
            l->b[1] - l->a[1] >= 3 && dist2d(l->a, l->b) <= 8) g_liftN++;
    }
    fclose(f);
    if (g_liftN) H->log("lifts: %d elevator(s) on %s", g_liftN, g_levelKey);
}
static int g_owDone;   // one-way fix done for this level
static void lifts_level_reset(void) { ladder_reset(); g_owDone = 0; g_liftsLoaded = 0; g_liftN = 0; g_liftLinked = 0; g_liftPendingSet = 0; memset(g_liftUse, 0, sizeof g_liftUse); }

static int lift_floor(const float *p)
{
    float a[3] = { p[0], p[1] + 1.0f, p[2] }, b[3] = { p[0], p[1] - 2.5f, p[2] }, h[3];
    return ray_cast(a, b, h, NULL);
}
static void lift_add(const float *p, const float *q, const char *who)
{
    if (dist2d(p, q) > 8 || !lift_floor(p) || !lift_floor(q)) { H->log("lifts: %s rose / fell %.0f m in the air (no floor under) - not an elevator", who, fabsf(p[1] - q[1])); return; }
    const float *lo = p[1] < q[1] ? p : q, *hi = p[1] < q[1] ? q : p;
    for (int i = 0; i < g_liftN; i++) if (dist2d(g_lifts[i].a, lo) < 4 && fabsf(g_lifts[i].a[1] - lo[1]) < 3 && fabsf(g_lifts[i].b[1] - hi[1]) < 3) return;   // known
    if (g_liftN >= MAX_LIFTS) return;
    Lift *l = &g_lifts[g_liftN++];
    memset(l, 0, sizeof *l);
    l->links[0] = l->links[1] = -1;
    memcpy(l->a, lo, 12);
    memcpy(l->b, hi, 12);
    g_liftLinked = 0;   // (link the new one)
    lifts_save();
    H->log("lifts: %s from %.0f %.0f %.0f up to %.0f m (from %s)", hi[1] - lo[1] < 8 ? "ladder" : "elevator / ladder", lo[0], lo[1], lo[2], hi[1], who);
}

static const float *lift_stop(const Lift *l, int end) { return end ? l->b : l->a; }

static int lift_level_floor(const float *p)
{
    float a[3] = { p[0], p[1] + 0.65f, p[2] }, z[3] = { p[0], p[1] - 0.85f, p[2] }, h[3];
    return ray_cast(a, z, h, NULL);
}

// Find a level hallway through an open doorway or a thin closed door. A shaft wall
// has no opening on the other side of the panel and is excluded by the reverse ray.
static int lift_door(Lift *l, int end, ULONGLONG t)
{
    if (t < l->scanAt[end]) return l->doorKnown[end];
    const float *cab = lift_stop(l, end);
    l->scanAt[end] = t + 1300;
    l->doorOpen[end] = 0;
    float best = -1000.0f;
    for (int k = 0; k < 24; k++) {
        float yaw = k * 0.2617994f, dx = sinf(yaw), dz = cosf(yaw);
        float hall[3] = {cab[0] + dx * 3.6f, cab[1], cab[2] + dz * 3.6f};
        if (!lift_level_floor(hall)) continue;
        float from[3] = {cab[0], cab[1] + 1.15f, cab[2]};
        float to[3] = {hall[0], from[1], hall[2]}, hit[3], back[3], normal[3];
        int open = !ray_cast(from, to, hit, normal);
        if (!open && (!ray_cast(to, from, back, NULL) || dist2d(hit, back) > 0.28f ||
                      fabsf(dx * normal[0] + dz * normal[2]) < 0.82f)) continue;
        float score = open ? 12.0f : 0.0f;
        if (open) {
            // Both shoulders should fit. The score favors the middle of the opening.
            for (int side = -1; side <= 1; side += 2) {
                float a[3] = {from[0] + dz * side * 0.35f, from[1], from[2] - dx * side * 0.35f};
                float b[3] = {to[0] + dz * side * 0.35f, to[1], to[2] - dx * side * 0.35f};
                if (!ray_cast(a, b, NULL, NULL)) score += 2;
            }
        } else score += fabsf(dx * normal[0] + dz * normal[2]);
        if (l->doorKnown[end]) score -= fminf(3, dist2d(l->door[end], hall)) * 0.4f;
        if (score <= best) continue;
        best = score;
        memcpy(l->door[end], hall, 12);
        l->doorOpen[end] = open;
    }
    if (best > -1000) l->doorKnown[end] = 1;
    return l->doorKnown[end];
}

static int lift_landing(Lift *l, int end, float *out)
{
    const float *cab = lift_stop(l, end);
    if (l->doorKnown[end]) {
        const float *hall = l->door[end];
        if (nav_snap(g_nav, hall[0], hall[1], hall[2], out) && dist2d(out, hall) < 2.5f &&
            fabsf(out[1] - hall[1]) < 1.25f && nav_segment_clear(ray_cast, hall, out)) return 1;
    }
    // A closed cab may be absent from the grid, but a connected floor on this
    // landing is enough to keep the elevator discoverable when the doors open.
    return nav_snap(g_nav, cab[0], cab[1], cab[2], out) &&
        dist2d(out, cab) < 8 && fabsf(out[1] - cab[1]) < 1.6f;
}

static void lifts_link(void)
{
    if (g_liftLinked || !g_nav || g_navBuilding) return;
    g_liftLinked = 1;
    // The second Downtown tower is rotated 45 degrees. The local cab origins
    // and 108.858 m rise come from the level's four placed elevators.
    if(!strcmp(g_levelKey,"mp_downtown_Heist0")){
        for(int k=0;k<4 && g_liftN<MAX_LIFTS;k++){
            // The 7.52 m offset is the doorway. Stand inside the car.
            float x=k&1?1.28f:-3.84f,z=k&2?6.25f:-6.25f;
            float lo[]={-84.48f+.707107f*(x-z),118.12f,-85.75f+.707107f*(x+z)};
            float hi[]={lo[0],226.978f,lo[2]};
            int duplicate=0;
            for(int j=0;j<g_liftN;j++)if(dist2d(g_lifts[j].a,lo)<2 && fabsf(g_lifts[j].b[1]-hi[1])<2)duplicate=1;
            if(duplicate || !lift_level_floor(lo) || !lift_level_floor(hi))continue;
            Lift *l=&g_lifts[g_liftN];memset(l,0,sizeof *l);
            memcpy(l->a,lo,12);memcpy(l->b,hi,12);l->links[0]=l->links[1]=-1;
            if(lift_door(l,0,now_ms()) && lift_door(l,1,now_ms()))g_liftN++;
        }
    }
    for (int i = 0; i < g_liftN; i++) {
        Lift *l = &g_lifts[i];
        if (l->links[0] >= 0 && l->links[1] >= 0) continue;
        int tall = l->b[1] - l->a[1] >= 8;
        if (tall) {
            lift_door(l, 0, now_ms());
            lift_door(l, 1, now_ms());
        } else if (!lift_floor(l->a) || !lift_floor(l->b)) continue;
        if (!lift_landing(l, 0, l->landing[0]) || !lift_landing(l, 1, l->landing[1])) {
            H->log("lifts: no same-floor grid landing at %.1f %.1f %.1f -> %.1f", l->a[0], l->a[1], l->a[2], l->b[1]);
            continue;
        }
        l->links[0] = nav_add_link(g_nav, l->landing[0], l->landing[1], 25);
        l->links[1] = nav_add_link(g_nav, l->landing[1], l->landing[0], 25);
        if (l->links[0] < 0 || l->links[1] < 0) {
            nav_disable_link(l->links[0]);
            nav_disable_link(l->links[1]);
            l->links[0] = l->links[1] = -1;
        }
        H->log("lifts: %.1f %.1f %.1f -> %.1f, %s", l->a[0], l->a[1], l->a[2], l->b[1],
               l->links[0] >= 0 ? "both directions linked" : "could not link");
    }
}

// Flags only reachable one way: tall buildings stack more floors than the grid keeps per spot, so a stairwell can lose
// the steps in between and only the drops down survive (Downtown's tower roof: the way down is on the grid, the way
// up is not). Once per level, a flag no route reaches from a bot far away but that has a route back gets every drop on
// that way back linked the other way too (bots walk up those steps).
static void oneway_fix(void)
{
    if (g_owDone || !g_nav || g_navBuilding || !g_liftLinked || !g_cpCount) return;
    float ref[3]; float farD = 0; int have = 0;
    for (int j = 0; j < g_playerCount; j++) {
        void *s = bot_soldier(g_players[j]);
        if (!s || player_vehicle(g_players[j], NULL)) continue;
        const float *p = soldier_pos(s);
        float d = 0; for (int f = 0; f < g_cpCount; f++) if (g_fi[f].ok) d += dist2d(p, g_fi[f].pos);
        if (d > farD && nav_node_clearance(g_nav, p[0], p[1], p[2]) >= 0) { farD = d; memcpy(ref, p, 12); have = 1; }
    }
    if (!have) return;
    g_owDone = 1;
    static float pts[BRAIN_PATH_MAX * 3];
    for (int f = 0; f < g_cpCount; f++) {
        if (!g_fi[f].ok) continue;
        const float *fp = g_fi[f].pos;
        nav_set_path_owner(-1);
        if (nav_find_path(g_nav, ray_cast, ref[0], ref[1], ref[2], fp[0], fp[1], fp[2], pts, BRAIN_PATH_MAX) > 0) continue;
        nav_set_path_owner(-1);
        int n = nav_find_path(g_nav, ray_cast, fp[0], fp[1], fp[2], ref[0], ref[1], ref[2], pts, BRAIN_PATH_MAX), links = 0;
        for (int k = 0; k + 1 < n && links < 8; k++) {
            const float *hi = &pts[k * 3], *lo = &pts[(k + 1) * 3];
            float drop = hi[1] - lo[1], side = dist2d(hi, lo);
            if (drop < 0.9f || drop > 4.0f || side > 4.5f) continue;
            if (nav_add_link(g_nav, lo, hi, side * 3 + drop * 2) >= 0) links++;
        }
        nav_set_path_owner(-1);
        int ok = links && nav_find_path(g_nav, ray_cast, ref[0], ref[1], ref[2], fp[0], fp[1], fp[2], pts, BRAIN_PATH_MAX) > 0;
        H->log("oneway: flag at %.0f %.0f %.0f has no way up: %d route point(s) down, %d step(s) linked up - %s", fp[0], fp[1], fp[2], n, links, ok ? "reachable now" : "still cut off");
        if (ok) target_mark_alive(fp);
    }
}

// players riding: per player, where they were over the last 20 s (a sample a second)
#define LIFT_SAMPLES 20
static struct { void *pl; float p[LIFT_SAMPLES][3]; int n; ULONGLONG at; } g_liftWatch[32];
static void lifts_watch_humans(void)
{
    ULONGLONG t = now_ms();
    for (int j = 0; j < g_playerCount; j++) {
        void *pl = g_players[j];
        if (is_bot_player(pl)) continue;
        void *s = bot_soldier(pl);
        if (!s || player_vehicle(pl, NULL)) continue;
        if (j < 128) { ladder_observe(j,pl,s,t); if (ladder_observing(j)) continue; }
        int k = 0, freeK = -1;
        while (k < 32 && g_liftWatch[k].pl != pl) { if (!g_liftWatch[k].pl && freeK < 0) freeK = k; k++; }
        if (k == 32) { if (freeK < 0) continue; k = freeK; memset(&g_liftWatch[k], 0, sizeof g_liftWatch[k]); g_liftWatch[k].pl = pl; }
        if (t - g_liftWatch[k].at < 1000) continue;
        g_liftWatch[k].at = t;
        const float *p = soldier_pos(s);
        int n = g_liftWatch[k].n;
        if (n == LIFT_SAMPLES) { memmove(g_liftWatch[k].p[0], g_liftWatch[k].p[1], sizeof(float) * 3 * (LIFT_SAMPLES - 1)); n--; }
        memcpy(g_liftWatch[k].p[n], p, 12); g_liftWatch[k].n = n + 1;
        // a ride: the oldest sample within 3 m sideways and 8 m+ apart in height from now, the samples in between too.
        for (int o = 0; o < n; o++) {
            const float *q = g_liftWatch[k].p[o];
            float rise = fabsf(p[1] - q[1]);
            if (rise < 8 || dist2d(p, q) > 3) continue;
            int side = 1;
            for (int m = o; m <= n; m++) {
                if (dist2d(g_liftWatch[k].p[m], q) > 3) side = 0;
            }
            if (!side) continue;
            lift_add(q, p, (char *)pl + OFF_PLAYER_NAME);
            g_liftWatch[k].n = 0;
            break;
        }
    }
}

static void lift_face(Bot *b, void *soldier, float yaw, float speed)
{
    float facing = soldier_yaw(soldier);
    b->turn = turn_input(facing, yaw, 3.0f);
    b->fwd = fabsf(wrap_pi(yaw - facing)) < 0.45f ? speed : 0;
    b->strafe = 0;
}

static void lift_walk(Bot *b, void *soldier, const float *pos, const float *to, float speed)
{
    lift_face(b, soldier, atan2f(to[0] - pos[0], to[2] - pos[2]), speed);
}

static void lift_interact(Bot *b, Lift *l, ULONGLONG t)
{
    if (t >= l->interactAt + 900) l->interactAt = t;
    if (t - l->interactAt < 200) b->buttons |= BTN_INTERACT;
}

// Downtown landings are stacked over identical X/Z. Keep a monotone cursor
// through the two switchbacks and only join a flight at the measured height.
static int tower_steps(Bot *b,void *life,const float *p,const float *goal,ULONGLONG t,LiftUse *u)
{
    static const float west[][3]={
        {-75.1f,227.1f,-86.4f},{-75.8f,227.1f,-83.2f},{-75.5f,227.1f,-80.0f},
        {-72.4f,227.1f,-79.6f},{-71.5f,227.1f,-80.9f},{-72.0f,227.1f,-82.6f},
        {-70.1f,228.35f,-84.5f},{-68.1f,229.8f,-86.5f},{-66.9f,229.8f,-85.3f},
        {-69,231.1f,-83.2f},{-71.1f,232.5f,-81.1f},{-72.1f,232.5f,-82.4f},
        {-70.1f,233.8f,-84.5f},{-68.1f,235.2f,-86.5f},{-66.9f,235.2f,-85.3f},
        {-69,236.5f,-83.2f},{-71.1f,237.9f,-81.1f},{-71.55f,238,-81.97f},
        {-73.7f,238,-79.9f},{-75.7f,238,-80.6f},{-75.6f,238,-83.1f},
        {-74.8f,238,-86.1f},{-75.5f,238,-90.2f},{-80.3f,238,-96.0f},
        {-82.2f,238,-95.55f},{-79.7f,239.9f,-92.2f},{-82.5f,239.9f,-89.5f}};
    static const float east[][3]={
        {9,249.5f,-29.4f},{.2f,249.5f,-29.4f},{.2f,249.5f,-40.4f},
        {8,249.5f,-40.4f},{15.6f,249.5f,-40.4f},{15.6f,249.5f,-31},{15.6f,249.5f,-23},{17.1f,249.5f,-22.6f},{19.7f,249.5f,-22.6f},
        {25.3f,252.3f,-22.6f},{25.3f,252.3f,-24.6f},{19.6f,254.9f,-24.6f},
        {19.6f,254.9f,-22.6f},{25.3f,257.8f,-22.6f},{25.3f,257.8f,-24.6f},
        {19.5f,260.3f,-24.6f},{16.1f,260.3f,-24.6f},{16.1f,260.3f,-28.3f},
        {16.1f,260.3f,-35},{12.9f,261.36f,-35},{5.6f,261.36f,-35},
        {5.6f,261.36f,-40.15f},{.45f,263.8f,-40.15f},{-.5f,263.8f,-42.2f},{-.5f,263.8f,-35}};
    // The street elevator skips the first flight. Its landing is on
    // the opposite side of the shaft from the concourse elevator.
    static const float shortcut[][3]={
        {4.55f,254.9f,-40.2f},{11,254.9f,-40.2f},{15.5f,254.9f,-40.2f},
        {15.5f,254.9f,-29.4f},{15.6f,254.9f,-23},{17.1f,254.9f,-22.6f}};
    int side=goal[0]<-40?1:2;
    if(side==2 && fabsf(p[1]-254.9f)<.8f && p[0]<17.8f && u->stairSide!=2)side=3;
    const float (*route)[3]=side==1?west:east;
    int count=side==1?_countof(west):_countof(east);
    if(side==3){route=shortcut;count=_countof(shortcut);}
    if(t<u->stairPause || (side==1?(p[1]<226 || p[1]>239.65f || p[0]>-55):(p[1]<249 || p[1]>264.5f || p[0]<-20)))return 0;
    if(u->stairSide!=side){
        int start=-1;
        for(int k=count-1;k>=0;k--){
            float d=dist2d(p,route[k]);
            if(fabsf(p[1]-route[k][1])>.75f || d>10)continue;
            if(d<.45f || door_walk(p,route[k])){start=k;break;}
        }
        if(start<0)return 0;
        u->stairSide=side;u->stairAt=start;u->stairGap=100;
    }
    for(;u->stairAt<count;u->stairAt++){
        const float *q=route[u->stairAt];
        float d=dist2d(p,q),dy=fabsf(p[1]-q[1]);
        // A service gap separates the top stair from the east pad.
        // Take a short run-up and jump from the lip, then retry from
        // the foot of the ramp if collision or another bot stops us.
        if(side==2 && u->stairAt==count-1 && p[1]<262.1f){
            u->stairSide=0;return 0;
        }
        if(d<.53f && dy<.9f){u->stairGap=100;continue;}
        if(d>15 || dy>4){u->stairSide=0;return 0;}
        if(d+.22f<u->stairGap){u->stairGap=d;u->stairSince=t;}
        ULONGLONG wait=t-u->stairSince;
        if(wait>3800){
            H->log("tower step: %s stalled %d/%d at %.1f %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,side,u->stairAt,p[0],p[1],p[2]);
            u->stairSide=0;u->stairPause=t+2200;return 0;
        }
        b->why="climbing rooftop stairs";
        lift_walk(b,life,p,q,d<1.2f?.53f:1);
        if(d>4 && b->fwd>.8f)b->buttons|=BTN_SPRINT;
        if(side==2 && u->stairAt==count-1 && b->fwd>.8f){
            b->buttons|=BTN_SPRINT;
            if(p[2]>-40.75f && p[2]<-39.35f){
                b->buttons|=BTN_JUMP;
                b->action=PP_ACT_JUMP;
            }
        }
        // Only look at the panel while approaching it. Once over the
        // threshold, looking back at the handle reverses the crossing.
        if(side==1 && u->stairAt==18 && d>1.1f &&
           (p[0]+72.45f)*.671f-(p[2]+81.16f)*.742f>.25f){
            float yaw=atan2f(-72.45f-p[0],-81.16f-p[2]);
            lift_face(b,life,yaw,.5f);
            if(fabsf(wrap_pi(yaw-soldier_yaw(life)))<.45f && wait%950<425)
                b->buttons|=BTN_INTERACT;
        }else if(wait>500 && (wait%1000)<370)b->buttons|=BTN_INTERACT;
        if(wait>1900 && (wait%1000)>720)b->buttons|=BTN_MELEE;
        return 1;
    }
    if(side==3){
        // First ascending tread beyond the upper landing.
        u->stairSide=2;u->stairAt=12;u->stairGap=100;
    }
    return 0;
}

// Route to the hall first. A shorter route via the loading dock can
// otherwise send a runner to a different shaft below the main floor.
static int tower_lobby(int i,Bot *b,void *life,const float *p,const float *goal,ULONGLONG t)
{
    LiftUse *u=g_liftUse+i;
    if(!g_liftLinked || u->phase!=LIFT_IDLE)return 0;
    // Picking up a dropped bag can put an escort several turns beyond
    // the old cursor. Rejoin on the current floor at the handoff.
    if(u->stairHaul!=bankJobs[i].haul){
        u->stairHaul=bankJobs[i].haul;u->stairSide=0;u->stairPause=0;
    }
    if(p[1]<195 && u->stairSide!=4 && u->stairSide!=5)u->stairSide=0;
    if(p[1]>195){
        // A chase or recovery can end inside the tower. Release control
        // for the local approach as soon as that landing is reached.
        if(goal[1]-p[1]<1.1f && goal[1]<(goal[0]<-40?239.f:263.f)){
            u->stairSide=0;
            return 0;
        }
        if(tower_steps(b,life,p,goal,t,u)){
            if(!bankJobs[i].haul && !(b->buttons&(BTN_JUMP|BTN_INTERACT|BTN_MELEE)) &&
               (goal[0]<-40 || u->stairSide!=2 || u->stairAt<22))
                combat_tick(i,b,life,bankJobs[i].team);
            return 1;
        }
        // The shaft opens below the helipad. Approach the first tread
        // on this landing before trying to traverse the switchback.
        static const float west[][3]={{-71.9f,227.1f,-82.5f},{-71.9f,232.5f,-82.5f}};
        static const float east[][3]={{20.1f,249.5f,-22.5f},{20.1f,254.9f,-22.5f}};
        int side=goal[0]<-40;
        for(int k=0;k<2;k++){
            const float *foot=side?west[k]:east[k];
            if(fabsf(p[1]-foot[1])>.5f || goal[1]-p[1]<3 || dist2d(p,foot)>22)continue;
            if(dist2d(p,foot)>1.3f && !b->doorId && !b->brStage && !b->enemy &&
               bank_approach(bankJobs+i,b,life,p,foot,t)){
                b->why="entering rooftop stairwell";
                if(dist2d(p,foot)>4 && b->fwd>.65f)b->buttons|=BTN_SPRINT;
                return 1;
            }
        }
        return 0;
    }
    // West concourse. Cross the low boundary squarely, line up with
    // the northern flight before descending, and clear the bottom rail
    // before turning west. Do not cut diagonally through the divider.
    if(goal[0]<-40 && t>=u->stairPause && p[0]>-63 && p[0]<13 &&
       p[2]<-47 && p[2]>-82 && p[1]>114 && p[1]<125 &&
       (u->stairSide==5 || (p[0]>-13 && p[1]>121 && p[2]<-50 && p[2]>-73))){
        static const float walk[][3]={
            {0,122.1f,-55},{-.8f,122.1f,-62.5f},{-6.4f,122.1f,-66.7f},
            {-11.8f,122.1f,-70.5f},{-17.6f,119.3f,-70.5f},{-23,116.7f,-70.5f},
            {-27.5f,116.8f,-67.8f},{-33.6f,115.7f,-67.1f},{-39,115.7f,-70.8f},
            {-47.6f,115.7f,-77.8f},{-53.9f,116,-77},{-59,118.3f,-76.8f},{-63,118.3f,-79.3f}};
        if(u->stairSide!=5){
            u->stairSide=5;u->stairGap=100;
            u->stairAt=p[0]<-5 && p[2]<-65?3:p[0]<-2 && p[2]<-64?2:p[2]<-56?1:0;
            b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        }
        for(;u->stairAt<_countof(walk);u->stairAt++){
            int k=u->stairAt;
            const float *q=walk[k];
            float d=dist2d(p,q);
            if(d<.72f && fabsf(p[1]-q[1])<1.3f){u->stairGap=100;continue;}
            if(d+.28f<u->stairGap){u->stairGap=d;u->stairSince=t;}
            ULONGLONG wait=t-u->stairSince;
            if(wait>3700 || d>18 || fabsf(p[1]-q[1])>4.5f){
                H->log("west concourse: %s replans at %d from %.1f %.1f %.1f",
                       (char*)b->player+OFF_PLAYER_NAME,k,p[0],p[1],p[2]);
                u->stairPause=t+9000;u->stairSide=0;break;
            }
            b->why="crossing west concourse";
            lift_walk(b,life,p,q,1);
            if(b->fwd>.8f && d>2)b->buttons|=BTN_SPRINT;
            if(bankJobs[i].haul && k!=2 && k!=7 && d>2)
                runner_fire(i,b,life,bankJobs[i].team);
            if(!bankJobs[i].haul && k!=2 && k!=7)
                combat_tick(i,b,life,bankJobs[i].team);
            // Let the normal obstacle probe measure the rail, orient
            // the jump and retain the landing input across ticks.
            if(k==2 && b->fwd>.8f && p[0]>-3 && p[0]<-1.25f && p[2]>-65.5f){
                b->buttons|=BTN_JUMP|BTN_SPRINT;
                b->action=PP_ACT_JUMP;
            }else if(k==2 || k==7 || g_mx[i].vaultUntil){
                if(!movement_tick(i,b,life,q) && k==2 && wait>600 && wait%950>550)
                    b->buttons|=BTN_MELEE;
            }
            return 1;
        }
    }
    // The southern stair flight is behind a solid wall. Enter the
    // concourse from the road, turn north on the balcony, then go in.
    if(goal[0]>-40 && p[1]>120.5f && p[1]<123 && p[0]>24 && p[0]<42 &&
       p[2]<-10 && p[2]>-43 && t>=u->stairPause){
        static const float street[][3]={{32,121.4f,-18},{32,121.4f,-25.5f},
            {28.6f,122.1f,-25.5f},{28.6f,122.1f,-40},{23.5f,122.1f,-40}};
        int k=p[0]<30.25f?(fabsf(p[2]+40)>.5f?3:4):p[2]>-17?0:p[2]>-24.85f?1:2;
        if(u->stairSide!=4){
            b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        }
        if(u->stairSide!=4 || u->stairAt!=k){u->stairSide=4;u->stairAt=k;u->stairGap=100;}
        float d=dist2d(p,street[k]);
        if(d+.25f<u->stairGap){u->stairGap=d;u->stairSince=t;}
        ULONGLONG wait=t-u->stairSince;
        if(wait<3500){
            b->why="entering east tower";
            lift_walk(b,life,p,street[k],1);
            if(d>4 && b->fwd>.8f)b->buttons|=BTN_SPRINT;
            if(wait>450 && wait%1000<400)b->buttons|=BTN_INTERACT;
            if(wait>1200 && wait%1000>650)b->buttons|=BTN_MELEE;
            return 1;
        }
        u->stairSide=0;u->stairPause=t+9500;
    }
    // If the concourse stairs are jammed, take the lower entrance
    // to this tower. Keep the extraction assignment throughout the trip.
    if(goal[0]>-40 && p[1]<121 && dist2d(p,goal)<28){
        if(!u->lobbySince)u->lobbySince=t;
        if(t-u->lobbySince>12000 && t>=u->alternateUntil){
            u->alternateUntil=t+26000;u->lobbySince=0;
        }
    }else{u->lobbySince=0;u->alternateUntil=0;}
    int ids[MAX_LIFTS],n=0,lower=-1;
    for(int k=0;k<g_liftN;k++){
        Lift *l=g_lifts+k;
        if(l->links[0]<0 || l->b[1]<220 || dist2d(l->b,goal)>32)continue;
        if(goal[0]>-40 && fabsf(l->a[1]-112.1f)<1 && fabsf(l->a[2]+36.9f)<2)lower=k;
        if(goal[0]>-40 && (fabsf(l->a[1]-122.1f)>1 || fabsf(l->a[2]+25)>4))continue;
        ids[n++]=k;
    }
    if(lower>=0 && goal[1]>253.8f && (t<u->alternateUntil || (p[1]<114 && dist2d(p,goal)<48))){ids[0]=lower;n=1;}
    if(!n)return 0;
    int first=(i/2)%n;
    // The east-facing car opens onto the street approach. Do not
    // route a runner around three corners to the rear bank of cars.
    if(goal[0]<-40 && bankJobs[i].haul && p[0]>-83){
        for(int k=0;k<n;k++)if(fabsf(g_lifts[ids[k]].a[0]+79.2f)<.6f)first=k;
    }
    if(!u->rotate && fabsf(p[1]-g_lifts[ids[0]].a[1])<1.6f){
        for(int k=0;k<n;k++){
            Lift *choice=g_lifts+ids[k];
            if(dist2d(p,choice->landing[0])>6 || !door_walk(p,choice->landing[0]))continue;
            if(dist2d(p,choice->landing[0])+1<dist2d(p,g_lifts[ids[first]].landing[0]))first=k;
        }
    }
    int id=ids[(first+u->rotate)%n];
    // A cab can open just after the boarding timeout. If the bot is
    // already inside, operate that car even if its lobby is now hidden.
    int aboard=0;
    if(goal[0]<-40)for(int k=0;k<n;k++){
        Lift *car=g_lifts+ids[k];
        if(fabsf(p[1]-car->a[1])<.75f && dist2d(p,car->a)<1.28f){
            id=ids[k];aboard=1;break;
        }
    }
    Lift *l=g_lifts+id;
    if(fabsf(p[1]-l->a[1])<1.55f && dist2d(p,l->a)<7 && t>=u->cooldown &&
       (aboard || dist2d(p,l->landing[0])<1.8f || door_walk(p,l->landing[0]))){
        u->phase=LIFT_BOARD;u->index=id;u->end=0;u->since=t;u->tower=1;u->nextPoint=0;
        b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        H->log("lift: %s taking tower cab %.1f %.1f to %.1f",(char*)b->player+OFF_PLAYER_NAME,
               l->a[0],l->a[2],l->b[1]);
        return lift_ride(b,life,p,t,1);
    }
    if(b->npts && (dist2d(b->planTo,l->landing[0])>4 || fabsf(b->planTo[1]-l->landing[0][1])>1.6f)){
        b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
    }
    memcpy(b->target,l->landing[0],12);
    if(!b->enemy && !b->doorId && !b->brStage && dist2d(p,b->target)>1.2f &&
       dist2d(p,b->target)<11 && fabsf(p[1]-b->target[1])<1.2f &&
       bank_approach(bankJobs+i,b,life,p,b->target,t)){
        b->why="approaching tower lobby";
        if(b->fwd>.6f && dist2d(p,b->target)>4)b->buttons|=BTN_SPRINT;
        return 1;
    }
    return 0;
}
static int lift_ride(Bot *b, void *soldier, const float *pos, ULONGLONG t, int activeOnly)
{
    LiftUse *use = &g_liftUse[b - g_bot];
    if (use->spawnAt != b->spawnAt) {
        memset(use, 0, sizeof *use);
        use->spawnAt = b->spawnAt;
    }
    if (use->phase == LIFT_IDLE) {
        if (activeOnly || t < use->cooldown || !g_liftLinked) return 0;
        for (int i = 0; i < g_liftN && use->phase == LIFT_IDLE; i++) {
            Lift *l = &g_lifts[i];
            if (l->links[0] < 0) continue;
            for (int end = 0; end < 2; end++) {
                if(end && b->target[1]>200 && pos[1]>200 && dist2d(l->b,b->target)<42 &&
                   !strcmp(g_levelKey,"mp_downtown_Heist0"))continue;
                const float *here = lift_stop(l, end), *there = lift_stop(l, 1 - end);
                if (fabsf(pos[1] - here[1]) > 1.8f || dist2d(pos, here) > 8) continue;
                for (int k = b->wp; k < b->npts && k <= b->wp + 1; k++) {
                    const float *q = b->path + k * 3;
                    if (fabsf(q[1] - there[1]) > 2 || dist2d(q, l->landing[1 - end]) > 4) continue;
                    if (k > b->wp && dist2d(pos, b->path + (k - 1) * 3) > 3.5f) continue;
                    if (dist2d(pos, l->landing[end]) > 1.6f &&
                        !nav_segment_clear(ray_cast, pos, l->landing[end])) continue;
                    use->phase = l->b[1] - l->a[1] >= 8 ? LIFT_BOARD : LIFT_LADDER;
                    use->index = i; use->end = end; use->nextPoint = k + 1; use->since = t;
                    H->log("lift: %s approaching %.1f %.1f %.1f for floor %.1f",
                           (char *)b->player + OFF_PLAYER_NAME, here[0], here[1], here[2], there[1]);
                    break;
                }
                if (use->phase != LIFT_IDLE) break;
            }
        }
        if (use->phase == LIFT_IDLE) return 0;
    }

    Lift *l = &g_lifts[use->index];
    const float *here = lift_stop(l, use->end), *there = lift_stop(l, 1 - use->end);
    float rise = fabsf(there[1] - here[1]), gap = dist2d(pos, here);
    b->fwd = b->strafe = b->turn = b->pitch = 0;
    b->action = 0;
    if (use->phase == LIFT_BOARD && gap < 2.1f && fabsf(pos[1] - here[1]) > 1.6f) {
        use->phase = LIFT_RIDE;
        use->since = t;
        H->log("lift: %s riding towards %.1f", (char *)b->player + OFF_PLAYER_NAME, there[1]);
    }
    if ((use->phase == LIFT_RIDE || use->phase == LIFT_LADDER) &&
        fabsf(pos[1] - there[1]) < 0.85f && dist2d(pos, there) < 3.2f) {
        use->phase = LIFT_EXIT;
        use->since = t;
        H->log("lift: %s arrived at %.1f", (char *)b->player + OFF_PLAYER_NAME, pos[1]);
    }
    if (use->phase == LIFT_EXIT && (rise < 8 || dist2d(pos, there) > 2.6f)) {
        if (rise >= 8) H->log("lift: %s cleared the cab at %.1f", (char *)b->player + OFF_PLAYER_NAME, pos[1]);
        b->wp = use->nextPoint;
        if(use->tower){use->tower=0;b->wp=b->npts=0;b->planAt=0;nav_cancel_path((int)(b-g_bot));}
        use->phase = LIFT_IDLE;
        use->cooldown = t + 3500;
        return 0;
    }
    ULONGLONG limit = use->phase == LIFT_RIDE ? (ULONGLONG)(25000 + rise * 450) :
                      use->phase == LIFT_EXIT ? 12000 : use->phase == LIFT_LADDER ? 14000 : use->tower ? 18000 : 35000;
    if (t - use->since > limit || gap > 12) {
        H->log("lift: %s replanning from %.1f %.1f %.1f (phase %d)", (char *)b->player + OFF_PLAYER_NAME,
               pos[0], pos[1], pos[2], use->phase);
        use->phase = LIFT_IDLE;
        use->cooldown = t + (use->tower?700:20000);
        if(use->tower){use->tower=0;use->rotate++;}
        b->npts = 0; b->planAt = 0; b->route = -1; b->lroute = -1;
        return 0;
    }

    if (use->phase == LIFT_RIDE) { b->why = "riding elevator"; return 1; }
    if (use->phase == LIFT_LADDER) {
        b->why = "climbing ladder";
        const float *aim = gap > 0.9f && fabsf(pos[1] - here[1]) < 1.5f ? here : there;
        lift_walk(b, soldier, pos, aim, 0.8f);
        return 1;
    }
    if (use->phase == LIFT_EXIT) {
        b->why = "leaving elevator";
        int end = 1 - use->end;
        // The street cab opens on its opposite face upstairs.
        if(use->tower && there[1]>254 && there[1]<256 && !strcmp(g_levelKey,"mp_downtown_Heist0")){
            float hall[]={4.55f,254.9f,-40.25f};
            lift_walk(b,soldier,pos,hall,.85f);
            return 1;
        }
        if(use->tower && there[1]>226 && there[1]<228){
            float dir=there[0]>-84?1.f:-1.f;
            float outside[]={there[0]+2.6f*dir,there[1],there[2]-2.6f*dir};
            if(door_walk(pos,outside)){
                lift_walk(b,soldier,pos,outside,.85f);
                return 1;
            }
        }
        if (lift_door(l, end, t) && l->doorOpen[end] && nav_segment_clear(ray_cast, pos, l->door[end]))
            lift_walk(b, soldier, pos, l->door[end], 0.65f);
        return 1;
    }

    b->why = "boarding elevator";
    int end = use->end;
    int haveDoor = lift_door(l, end, t);
    int cabPresent = lift_level_floor(here);
    // A group standing in the hall can block the person carrying the bag.
    // Keep one operator beside the door. Anyone already inside may finish.
    if(gap>2.2f && bank_mode()>=2 && !bankJobs[b-g_bot].haul){
        for(int k=0;k<H->botCount;k++){
            LiftUse *r=g_liftUse+k;
            if(!bankJobs[k].haul || bankJobs[k].team!=bankJobs[b-g_bot].team ||
               bankJobs[k].player!=H->bots[k] || r->phase!=LIFT_BOARD || r->end!=end ||
               r->index!=use->index)continue;
            float dx=pos[0]-here[0],dz=pos[2]-here[2],side=b->seed&1?1.f:-1.f;
            float away[]={pos[0]+(dx+side*dz)/gap,pos[1],pos[2]+(dz-side*dx)/gap};
            if(gap<5 && door_walk(pos,away))lift_walk(b,soldier,pos,away,.65f);
            b->why="clearing elevator entrance";
            return 1;
        }
    }
    // Align with the narrow centre of the concourse doors. The nav
    // landing is offset and can be across the pillar between the cars.
    if(use->tower && !end && here[1]>121 && there[1]>249 && there[1]<250 &&
       !strcmp(g_levelKey,"mp_downtown_Heist0") && t-use->since<13000 && gap>1.05f){
        float lane[]={here[0]<8?4.55f:10.95f,122.1f,-28.45f};
        if(pos[2]>-27.5f || fabsf(pos[0]-lane[0])<.38f){
            lane[2]=-25.3f;
            if(pos[2]>-28.1f && (!cabPresent || !door_walk(pos,lane))){
                lift_face(b,soldier,atan2f(lane[0]-pos[0],lane[2]-pos[2]),0);
                lift_interact(b,l,t);
                return 1;
            }
        }
        lift_walk(b,soldier,pos,lane,.84f);
        return 1;
    }
    // Street level has a low rail in front of the east elevator.
    // Line up with the gap before approaching the panel or entering.
    if(use->tower && !end && here[1]<113 && there[1]>254 && there[1]<256 &&
       !strcmp(g_levelKey,"mp_downtown_Heist0") && t-use->since<11000 && gap>1.05f){
        float lane[]={4.55f,112,-32.35f};
        if(pos[2]<-33.5f || fabsf(pos[0]-4.55f)<.43f){
            lane[2]=cabPresent?-37.f:-34.9f;
            if(pos[2]<-34.25f && (!cabPresent || !door_walk(pos,lane))){
                lift_face(b,soldier,atan2f(4.55f-pos[0],-37.f-pos[2]),0);
                lift_interact(b,l,t);
                return 1;
            }
        }
        lift_walk(b,soldier,pos,lane,.84f);
        return 1;
    }
    int westCab=l->b[1]>226 && l->b[1]<228 && !strcmp(g_levelKey,"mp_downtown_Heist0");
    if(westCab && cabPresent && gap>.48f && gap<3.6f && door_walk(pos,here)){
        lift_walk(b,soldier,pos,here,.7f);return 1;
    }
    if (gap < (westCab?.8f:1.15f) && cabPresent) {
        b->why = "operating elevator";
        // Cycle the four cab walls for alternate panel placements without walking out.
        float base = haveDoor ? atan2f(l->door[end][0] - here[0], l->door[end][2] - here[2]) : 0;
        float yaw = base + 0.785398f + 1.570796f * (float)(((t - use->since) / 1700) % 4);
        lift_face(b, soldier, yaw, 0);
        if (fabsf(wrap_pi(yaw - soldier_yaw(soldier))) < 0.4f) lift_interact(b, l, t);
    } else if (haveDoor && l->doorOpen[end] && cabPresent && nav_segment_clear(ray_cast, pos, here)) {
        lift_walk(b, soldier, pos, here, 0.62f);
    } else {
        const float *hall = haveDoor ? l->door[end] : l->landing[end];
        if (haveDoor && !l->doorOpen[end] && gap>2.6f && gap<5.5f && dist2d(pos,hall)<1.6f){
            // Step up to the closed panel instead of calling from across the lobby.
            float nearDoor[]={here[0]+2.3f*(hall[0]-here[0])/3.6f,here[1],here[2]+2.3f*(hall[2]-here[2])/3.6f};
            if(door_walk(pos,nearDoor)){lift_walk(b,soldier,pos,nearDoor,.55f);return 1;}
        }
        if (dist2d(pos, hall) > 1.3f && nav_segment_clear(ray_cast, pos, hall) && floor_continuous(pos, hall)) {
            lift_walk(b, soldier, pos, hall, 0.65f);
        } else {
            static const float offsets[] = {0, -0.55f, 0.55f, -0.95f, 0.95f};
            float yaw = atan2f(here[0] - pos[0], here[2] - pos[2]) + offsets[((t - use->since) / 1300) % 5];
            lift_face(b, soldier, yaw, 0);
            if (gap < 5.5f && fabsf(wrap_pi(yaw - soldier_yaw(soldier))) < 0.45f) lift_interact(b, l, t);
        }
    }
    return 1;
}
