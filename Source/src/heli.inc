// Thugbot helicopters (included by brain.inc after drive.inc): bots that sit in a helicopter's pilot seat.
// Pilots and riders use the game's normal seat and flight inputs.
//
//   "heli 0": pilots get out (the old behaviour). "heli 1": control probe - every pilot runs the same input script
//   (throttle, yaw, strafe, roll, pitch, brake: 2.5 s each) and the log shows what each input did to height, heading
//   and tilt, to learn which pseudo-player input is which helicopter control. "heli 2": fly (heli_fly).

// (g_heliMode: drive.inc)
static int gun_ortho(const float *m);   // gunner.inc
static void heli_deepscan(void *v, const float *ground, float agl);
typedef struct Heli { void *veh; ULONGLONG startAt, phaseAt; int phase; float p0[3], yaw0, up0[3], lastFwd; int spunUp; float lastP[3]; ULONGLONG logAt, checkAt; float logP[3], moved; } Heli;
static Heli g_heli[MAX_BOTS];
static int vehicle_is_aircraft(const char *nm) { return name_is_air(nm); }

static const char *kHeliPhase[] = { "nothing", "fwd +1", "fwd +1 turn +1", "fwd +1 strafe +1", "fwd +1 yaw(hook) +1", "fwd +1 roll(hook) +1", "fwd +1 pitch(hook) +1", "fwd -1", "fwd +1 pitch(hook) -1", "throttle(hook) +1", "fwd +1 jump" };
#define HELI_PHASES 11

// What changed in the vehicle (its own 0x2400 bytes and the 0x400 behind each of its first 512 pointers) since the
// phase began: the count of changed dwords tells whether an input did anything at all (engine RPM, rotor angles ...).
#define HELI_SNAP_PTRS 512
static unsigned *g_heliSnap; static void *g_heliSnapVeh; static void *g_heliSnapPtr[HELI_SNAP_PTRS];
static void heli_snap_take(void *v)
{
    if (!g_heliSnap) g_heliSnap = malloc((0x2400 + HELI_SNAP_PTRS * 0x400));
    if (!g_heliSnap) return;
    g_heliSnapVeh = v;
    memcpy(g_heliSnap, v, 0x2400);
    for (int p = 0; p < HELI_SNAP_PTRS; p++) {
        char *o = FIELD(v, p * 8, char *);
        g_heliSnapPtr[p] = o && !((uintptr_t)o & 7) && (uintptr_t)o > 0x10000 && !IsBadReadPtr(o, 0x400) ? o : NULL;
        if (g_heliSnapPtr[p]) memcpy((char *)g_heliSnap + 0x2400 + p * 0x400, o, 0x400);
    }
}
static void heli_snap_diff(void *v, const char *phase)
{
    if (!g_heliSnap || g_heliSnapVeh != v || IsBadReadPtr(v, 0x2400)) return;
    int self = 0, deep = 0; char ex[256]; int exn = 0; ex[0] = 0;
    for (int o = 0; o < 0x2400; o += 4) if (*(unsigned *)((char *)v + o) != g_heliSnap[o / 4]) { self++; if (exn < 8) { exn++; snprintf(ex + strlen(ex), sizeof ex - strlen(ex), " +%#x", o); } }
    for (int p = 0; p < HELI_SNAP_PTRS; p++) {
        char *o = g_heliSnapPtr[p];
        if (!o || FIELD(v, p * 8, char *) != o || IsBadReadPtr(o, 0x400)) continue;
        int n = 0; const unsigned *old = (const unsigned *)((char *)g_heliSnap + 0x2400 + p * 0x400);
        for (int q = 0; q < 0x100; q++) n += ((const unsigned *)o)[q] != old[q];
        if (n) { deep += n; if (exn < 14) { exn++; snprintf(ex + strlen(ex), sizeof ex - strlen(ex), " [+%#x]:%d", p * 8, n); } }
    }
    H->log("heli:   %s - %d dword(s) changed in the vehicle, %d one pointer away:%s", phase, self, deep, ex);
}

static void heli_probe(int i, Bot *b, void *v, ULONGLONG t, Heli *h)
{
    const float *m = vehicle_xf(v);
    if (!m) { static unsigned logged; if (logged++ < 10) H->log("heli: %s - no transform for %s", (char *)b->player + OFF_PLAYER_NAME, vehicle_name(v)); return; }
    if (!h->phaseAt || t - h->phaseAt > (h->phase == 1 && !h->spunUp ? 30000u : 2500u)) {
        if (h->phase == 1) h->spunUp = 1;   // (the first throttle phase lasts 30 s: rotors spin up for a long time)
        if (h->phaseAt) {
            float yaw = atan2f(m[8], m[10]);
            H->log("heli: %s %s phase \"%s\": moved %.1f %.1f %.1f (up %.1f), heading %.2f -> %.2f, up row %.2f %.2f %.2f -> %.2f %.2f %.2f",
                   (char *)b->player + OFF_PLAYER_NAME, vehicle_name(v), kHeliPhase[h->phase], m[12] - h->p0[0], m[13] - h->p0[1], m[14] - h->p0[2], m[13] - h->p0[1],
                   h->yaw0, yaw, h->up0[0], h->up0[1], h->up0[2], m[4], m[5], m[6]);
            heli_snap_diff(v, kHeliPhase[h->phase]);
            { const float *f = (const float *)v; const unsigned *u = (const unsigned *)v;
              H->log("heli:   +0x160.. %g %g %g %g | +0x240.. %g %g %g %g | +0x3e0.. %g %g %g %g | +0x4c0.. %08x %08x %08x %08x",
                     f[0x160/4], f[0x164/4], f[0x168/4], f[0x16c/4], f[0x240/4], f[0x244/4], f[0x248/4], f[0x24c/4], f[0x3e0/4], f[0x3e4/4], f[0x3e8/4], f[0x3ec/4], u[0x4c0/4], u[0x4c4/4], u[0x4c8/4], u[0x4cc/4]); }
            h->phase = (h->phase + 1) % HELI_PHASES;
        }
        heli_snap_take(v);
        h->phaseAt = t; memcpy(h->p0, m + 12, 12); h->yaw0 = atan2f(m[8], m[10]); memcpy(h->up0, m + 4, 12);
    }
    if (h->phase == 1 && !h->spunUp && t - h->phaseAt > 12000 && h->moved > 10) heli_deepscan(v, m + 12, FIELD(v, 0x168, float));
    if (h->phase == 1 && !h->spunUp && t - h->logAt > 2500) {
        h->logAt = t;
        H->log("heli: %s spinning up %.0f s: +0x168 %.1f, at %.1f %.1f %.1f", vehicle_name(v), (t - h->phaseAt) / 1000.0, FIELD(v, 0x168, float), m[12], m[13], m[14]);
        if (h->logP[0] || h->logP[2]) h->moved += dist2d(m + 12, h->logP);
        memcpy(h->logP, m + 12, 12);
    }
    switch (h->phase) {
    case 1: b->fwd = 1; break;
    case 2: b->fwd = 1; b->turn = 1; break;
    case 3: b->fwd = 1; b->strafe = 1; break;
    case 4: b->fwd = 1; b->yawIn = 1; break;
    case 5: b->fwd = 1; b->roll = 1; break;
    case 6: b->fwd = 1; b->pitch = 1; break;
    case 7: b->fwd = -1; break;
    case 8: b->fwd = 1; b->pitch = -1; break;
    case 9: b->throttleIn = 1; break;
    case 10: b->fwd = 1; b->buttons |= BTN_JUMP; break;
    }
    (void)i;
}

// "+0x168" looks like the height above the ground (0 parked, climbs with throttle, falls with brake), and the transform
// the search finds moves along the ground under the helicopter (a downwash / shadow point). While it is airborne
// (+0x168 > 20): every matrix two pointers away from the vehicle (first 0x800 of it, first 0x400 of each) that is
// upright-ish and sits within 20 m sideways of that point at about ground + height. Logged, once per helicopter.
static void heli_deepscan(void *v, const float *ground, float agl)
{
    static void *done[16]; static int nd;
    for (int k = 0; k < nd; k++) if (done[k] == v) return;
    if (nd < 16) done[nd++] = v;
    int hits = 0;
    for (int a = 0; a < 0x800 && hits < 24; a += 8) {
        char *o1 = FIELD(v, a, char *);
        if (!o1 || ((uintptr_t)o1 & 7) || (uintptr_t)o1 < 0x10000 || IsBadReadPtr(o1, 0x400)) continue;
        for (int b2 = -8; b2 < 0x400 && hits < 24; b2 += 8) {
            char *o2 = b2 < 0 ? o1 : FIELD(o1, b2, char *);
            if (!o2 || ((uintptr_t)o2 & 7) || (uintptr_t)o2 < 0x10000 || IsBadReadPtr(o2, 0x400)) continue;
            for (int off = 0; off + 64 <= 0x400; off += 16) {
                const float *m = (const float *)(o2 + off);
                if (!gun_ortho(m) || m[5] < 0.5f) continue;
                if (dist2d(m + 12, ground) > 40 || m[13] < ground[1] + 4 || m[13] > ground[1] + 400) continue;   // (+0x168 is the speed, not the height: anything above the ground point)
                H->log("heli: deep %s [[+%#x]+%#x]+%#x at %.1f %.1f %.1f (ground point %.1f %.1f %.1f, height %.1f)", vehicle_name(v), a, b2 < 0 ? 0 : b2, off,
                       m[12], m[13], m[14], ground[0], ground[1], ground[2], agl);
                if (++hits >= 24) break;
            }
        }
    }
    H->log("heli: deep scan of %s while %.0f m up: %d matrix(es) near where it should be", vehicle_name(v), agl, hits);
}

// Flying (after fun-bots' VehicleChopperControl for BF3): four loops on the engine transform (drive.inc
// vehicle_engine_xf) - throttle holds a height above the target flag (and above the ground under it), yaw turns the
// nose to the flag, pitch holds a 20 degree nose-down tilt while far (less when close, level when there), roll stays
// level. Which way each input turns the helicopter isn't known for Hardline: every loop checks itself (input
// against the turn rate it caused, 1.5 s windows) and flips its sign when it made things worse.
// Attack helicopter pilots fire the nose guns at an enemy within 150 m, ahead and in line (and turn to one in 80 m).
#define HELI_CRUISE_UP 35.0f
static int g_heliFlip = 0;   // "heliflip 1": each axis may correct its sign once. Off: a bad reading flipped yaw 1 s into a flight and it spun in (2026-11-06)
// A drop is issued to this aircraft's riders only while it holds over a checked surface.
typedef struct AirDrop {
    void *vehicle;
    int team, flag, seat, active, issued;
    float aim[3];
    ULONGLONG scanAt, started, retryAt, stableAt, releaseAt;
} AirDrop;
static AirDrop g_drop[MAX_BOTS];
static struct { void *vehicle, *player; ULONGLONG at; } g_ledgeRider[MAX_BOTS];
typedef struct DropRider {
    void *player, *soldier;
    int flag;
    float aim[3], touchdown[3];
    ULONGLONG until, followUntil, next, groundedSince;
} DropRider;
static DropRider g_descent[MAX_BOTS];

static void airlift_reset(void)
{
    memset(g_drop, 0, sizeof g_drop);
    memset(g_descent, 0, sizeof g_descent);
    memset(g_ledgeRider, 0, sizeof g_ledgeRider);
    memset(g_airAt, 0, sizeof g_airAt);
}

static int drop_floor(float x, float z, float y, float top, float tolerance, float *floorY)
{
    float a[3] = {x, top, z}, end[3] = {x, y - tolerance - 0.5f, z}, hit[3], normal[3];
    if (!ray_cast(a, end, hit, normal) || normal[1] < 0.80f || fabsf(hit[1] - y) > tolerance) return 0;
    *floorY = hit[1];
    return 1;
}

static int drop_patch(float x, float z, float y, float top, float *point)
{
    static const float edge[][2] = {{3,3},{-3,3},{3,-3},{-3,-3}};
    float floorY, sample;
    if (!drop_floor(x, z, y, top, 7.5f, &floorY)) return 0;
    for (int k = 0; k < 4; k++)
        if (!drop_floor(x + edge[k][0], z + edge[k][1], floorY, top, 1.4f, &sample) || fabsf(sample-floorY) > 1.4f) return 0;
    point[0] = x; point[1] = floorY; point[2] = z;
    return 1;
}

static int drop_site(const FlagInfo *flag, float *point)
{
    // Search out from the flag. Its marker can sit under rooftop equipment or beside the edge.
    static const int direction[][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
    float radius = fminf(26, flag->radius * 0.85f);
    // Prefer the capture floor to an elevated penthouse roof.
    for (int ring=0;ring<=6 && ring*2.5f<=radius;ring++) {
        float r=ring*2.5f;
        for (int k=0;k<(ring?12:1);k++) {
            float a=k*0.523599f;
            if (drop_patch(flag->pos[0]+r*sinf(a),flag->pos[2]+r*cosf(a),
                flag->pos[1],flag->pos[1]+48,point) && fabsf(point[1]-flag->pos[1])<2.0f) return 1;
        }
    }
    if (drop_patch(flag->pos[0], flag->pos[2], flag->pos[1], flag->pos[1] + 48, point)) return 1;
    for (float r = fminf(5, radius); r <= radius; r += 5) {
        for (int k = 0; k < 8; k++) {
            float step = k < 4 ? r : 0.7071f * r;
            if (drop_patch(flag->pos[0] + step * direction[k][0], flag->pos[2] + step * direction[k][1],
                           flag->pos[1], flag->pos[1] + 48, point)) return 1;
        }
    }
    return 0;
}

static int high_flag(int flag)
{
    if (flag < 0 || flag >= g_cpCount || !g_fi[flag].ok) return 0;
    for (int k = 0; k < g_cpCount; k++)
        if (g_fi[k].ok && g_fi[k].pos[1] + 55 < g_fi[flag].pos[1]) return 1;
    return 0;
}

static int drop_manifest(void *v, int team, ULONGLONG t, int elevated, int *seat)
{
    int occupied = 0, highest = -1, ledges = 0;
    for (int j = 0; j < H->botCount; j++) {
        void *pl = H->bots[j]; int s = -1;
        if (!pl || FIELD(pl, OFF_PLAYER_TEAM, int) != team) continue;
        if (g_ledgeRider[j].player == pl && g_ledgeRider[j].vehicle == v && t - g_ledgeRider[j].at < 750) ledges++;
        if (player_vehicle(pl, &s) == v && s > 0) { occupied++; if (s > highest) highest = s; }
    }
    // Ledge riders deploy first. Keep the last gunner unless the transport is inserting on a high objective.
    *seat = !ledges && (highest >= 3 || occupied > 1 || elevated) ? highest : -1;
    return ledges || *seat >= 0;
}

static AirDrop *drop_order(void *v, int team, int seat, ULONGLONG t)
{
    for (int j = 0; j < H->botCount; j++) {
        AirDrop *d = &g_drop[j];
        if (H->bots[j] && d->vehicle == v && d->active && d->team == team && d->releaseAt && t - d->releaseAt < 350 &&
            (seat < 0 || seat == d->seat) && g_fi[d->flag].owner != team) {
            int pilotSeat = -1;
            if (player_vehicle(H->bots[j], &pilotSeat) == v && pilotSeat == 0) return d;
        }
    }
    return NULL;
}

static int drop_release_safe(const AirDrop *d, const float *p, float vx, float vy, float vz)
{
    float height = p[1] - d->aim[1], foot[3];
    if (height < 13 || height > 40 || hypotf(vx, vz) > 5 || fabsf(vy) > 4 || dist2d(p, d->aim) > 8) return 0;
    // Start below the fuselage. Check both the present and projected touchdown columns.
    for (int step = 0; step <= 1; step++) {
        if (!drop_patch(p[0] + step * 1.2f * vx, p[2] + step * 1.2f * vz, d->aim[1], p[1] - 5, foot) ||
            fabsf(foot[1] - d->aim[1]) > 2.5f || !in_area(foot, &g_fi[d->flag], 0.9f)) return 0;
        if (fabsf(vx) + fabsf(vz) < 0.1f) break;
    }
    return 1;
}

static int transport_approach(int i, void *v, int team, int flag, const float *p,
                              float vx, float vy, float vz, ULONGLONG t)
{
    AirDrop *d = &g_drop[i];
    if (d->vehicle != v || d->flag != flag || d->team != team) {
        memset(d, 0, sizeof *d); d->vehicle = v; d->flag = flag; d->team = team;
    }
    if (flag < 0 || flag >= g_cpCount || !g_fi[flag].ok || g_fi[flag].owner == team) {
        d->active = 0; d->releaseAt = 0; return 0;
    }
    if (t < d->scanAt) return d->active;
    d->scanAt = t + 220; d->releaseAt = 0;
    if (d->issued && t - d->stableAt > 2000) {
        // Stay over a high objective for the next rider instead of starting a new orbit.
        d->issued = 0;
        if(high_flag(flag))d->stableAt=0;
        else { d->active = 0; d->retryAt = t + 18000; }
    }
    int deploySeat = -1;
    if (t < d->retryAt || dist2d(p, g_fi[flag].pos) > (d->active ? 200 : 140) ||
        !drop_manifest(v, team, t, high_flag(flag), &deploySeat)) { d->active = 0; d->stableAt = 0; return 0; }
    if (!d->issued) d->seat = deploySeat;
    if (!d->active) {
        d->retryAt = t + 2000;
        if (!drop_site(&g_fi[flag], d->aim)) return 0;
        d->retryAt = 0; d->active = 1; d->started = t; d->stableAt = 0;
        H->log("airlift: %s approaching flag %d at %.0f %.0f %.0f", vehicle_name(v), flag, d->aim[0], d->aim[1], d->aim[2]);
    }
    if (t - d->started > 55000) { d->active = 0; d->retryAt = t + 18000; return 0; }
    if (!drop_release_safe(d, p, vx, vy, vz)) { d->stableAt = 0; return 1; }
    if (!d->stableAt) d->stableAt = t;
    if (t - d->stableAt >= 450) { d->releaseAt = t; d->issued = 1; }
    return 1;
}

static void prepare_descent(int i, Bot *b, const AirDrop *d, ULONGLONG t)
{
    DropRider *r = &g_descent[i];
    if (r->player != b->player || t >= r->until || r->flag != d->flag) {
        memset(r,0,sizeof *r);
        H->log("airlift: %s releasing over flag %d", (char *)b->player + OFF_PLAYER_NAME, d->flag);
        bot_outcome(i,"Helicopter drop requested",t);
    }
    r->player = b->player; r->soldier = NULL; r->flag = d->flag; r->until = t + 18000;
    memcpy(r->aim, d->aim, sizeof r->aim); memcpy(b->target, d->aim, sizeof r->aim);
    b->attackFlag = d->flag + 1; b->attackChooseAt = t + 45000;
}

static int drop_descent(int i, Bot *b, void *soldier, const float *pos, ULONGLONG t)
{
    DropRider *r = &g_descent[i];
    if (!r->until || r->flag<0 || r->flag>=g_cpCount || !g_fi[r->flag].ok || t >= r->until || r->player != b->player || (r->soldier && r->soldier != soldier) ||
        dist2d(pos, r->aim) > 55 || pos[1] < r->aim[1] - 5) { r->until = 0; return 0; }
    if (!r->soldier && (!g_airAt[i] || t - g_airAt[i] > 1600 || pos[1] - r->aim[1] < 4)) {
        r->until = 0; return 0;
    }
    r->soldier = soldier;
    float below = air_below(pos);
    const float *velocity=(const float *)((char *)soldier+OFF_SOLDIER_VELOCITY);
    if (below<1.35f && fabsf(velocity[1])<2.0f && fabsf(pos[1]-r->aim[1])<2.5f) {
        float above[3]={pos[0],pos[1]+0.45f,pos[2]}, belowFeet[3]={pos[0],pos[1]-1.4f,pos[2]}, contact[3];
        if (ray_cast(above,belowFeet,contact,NULL) && !last_hit_is_water()) {
            if (!r->groundedSince) r->groundedSince=t;
            if (t-r->groundedSince>=250) {
                memcpy(r->touchdown,pos,12);
                r->followUntil=t+10000;r->next=t+300;
                r->until=0;g_airAt[i]=0;
                const FlagInfo *fi=&g_fi[r->flag];
                H->log("airlift: %s grounded at %.1f %.1f %.1f, flag %d horizontal %.1f vertical %+.1f",
                       (char*)b->player+OFF_PLAYER_NAME,pos[0],pos[1],pos[2],r->flag,dist2d(pos,fi->pos),pos[1]-fi->pos[1]);
                bot_outcome(i,in_area(pos,fi,1)?"Passenger landed inside flag radius":"Passenger landed outside flag radius",t);
                return 0;
            }
        } else r->groundedSince=0;
    } else r->groundedSince=0;
    parachute_fall(i, b, soldier, pos, t, r->aim);
    b->why = "parachuting to flag"; b->strafe = 0; b->fwd = dist2d(pos,r->aim) > 3 ? 1.0f : 0.0f;
    b->turn = turn_input(soldier_yaw(soldier),atan2f(r->aim[0]-pos[0],r->aim[2]-pos[2]),2);
    return 1;
}
static void drop_followup(int i, ULONGLONG t)
{
    DropRider *drop=g_descent+i;
    if (!drop->followUntil || t<drop->next) return;
    drop->next=t+300;
    Bot *b=g_bot+i;
    void *body=b->player==drop->player?bot_soldier(b->player):NULL;
    if (body!=drop->soldier || !body || player_in_vehicle(b->player)) {
        drop->followUntil=0;
        bot_outcome(i,"Helicopter delivery interrupted after landing",t);
        return;
    }
    if (drop->flag>=0 && drop->flag<g_cpCount && g_fi[drop->flag].ok) {
        const float *pos=soldier_pos(body), *flag=g_fi[drop->flag].pos;
        float oldDistance=dist2d(drop->touchdown,flag), distance=dist2d(pos,flag);
        int onFlag=distance<fminf(18,g_fi[drop->flag].radius) && fabsf(pos[1]-flag[1])<2.5f;
        int advancing=dist2d(pos,drop->touchdown)>2 && distance<oldDistance-1.2f &&
            fabsf(pos[1]-drop->touchdown[1])<2.5f && air_below(pos)<1.35f;
        if (onFlag || advancing) {
            drop->followUntil=0;
            bot_outcome(i,onFlag?"Helicopter passenger reached the flag":"Helicopter passenger advanced toward the flag",t);
            return;
        }
    }
    if (t>=drop->followUntil) {
        drop->followUntil=0;
        bot_outcome(i,"Helicopter delivery unconfirmed after landing",t);
    }
}

static int gun_seat_side(void *v, int prev);   // gunner_heli.inc
typedef struct HeliCtl { void *gunTarget; ULONGLONG gunSince,gunClear; int pivot, detourFlag, detourSide; float detour[3]; ULONGLONG courseAt, detourUntil; int roofOrder; ULONGLONG roofCheckAt; int orbit, orbitSide; ULONGLONG orbitAt; ULONGLONG breakUntil, gndAt, obsAt, scanAt; int gndHit, obsBlocked; float gndY, obsTop; void *tgt; float rateYaw, yawRate; ULONGLONG rateAt; float sign[3], acc[3], prev[3]; ULONGLONG winAt, lastAt; float lastY, vy, lastX, lastZ, vx, vz; int flips[3]; } HeliCtl;
static HeliCtl g_hctl[MAX_BOTS];
typedef struct AttackPass {
    void *vehicle;
    ULONGLONG flight, started, ending, probeAfter;
    float exit[3];
} AttackPass;
static AttackPass attackPass[MAX_BOTS];
static int flight_lane_clear(const float *p, float yaw, float distance)
{
    float fx = sinf(yaw), fz = cosf(yaw);
    for (int side = -1; side <= 1; side++) {
        for (int level = -1; level <= 1; level += 2) {
            float a[3] = {p[0] + fx*6 + side*fz*5, p[1] + level*3, p[2] + fz*6 - side*fx*5};
            float z[3] = {a[0] + fx*distance, a[1], a[2] + fz*distance};
            if (ray_cast(a,z,NULL,NULL)) return 0;
        }
    }
    return 1;
}

static int transport_detour(HeliCtl *c, const float *p, float *aim, int flag, ULONGLONG t)
{
    float dist = dist2d(p, aim);
    if (flag != c->detourFlag || dist < 14) {
        c->detourUntil = 0; c->detourSide = 0; c->courseAt = 0; c->detourFlag = flag;
    }
    if (dist < 14) return 0;
    if (dist2d(p, c->detour) < 9) c->detourUntil = 0;
    if (t >= c->courseAt) {
        c->courseAt = t + 550;
        float yaw = atan2f(aim[0]-p[0],aim[2]-p[2]);
        float range = fminf(62,dist);
        if (flight_lane_clear(p,yaw,range)) c->detourUntil = 0;
        else if (t >= c->detourUntil || !flight_lane_clear(p,atan2f(c->detour[0]-p[0],c->detour[2]-p[2]),dist2d(p,c->detour))) {
            c->detourUntil = 0;
            int side = c->detourSide ? c->detourSide : 1;
            for (int k=0; k<8; k++) {
                int sign = k%2 ? -side : side;
                float bearing = yaw + sign * (0.45f + 0.4f*(k/2));
                float leg = fminf(42,range);
                if (!flight_lane_clear(p,bearing,leg)) continue;
                c->detour[0] = p[0] + sinf(bearing)*leg; c->detour[1] = p[1]; c->detour[2] = p[2] + cosf(bearing)*leg;
                c->detourSide = sign; c->detourUntil = t + 8500; break;
            }
        }
    }
    if (t >= c->detourUntil) return 0;
    memcpy(aim, c->detour, sizeof c->detour); return 1;
}

static void transport_objective(int i, Bot *b, HeliCtl *c, void *v, int team, const float *pos, ULONGLONG t)
{
    // A temporary non-flag squad destination must not cancel a loaded
    // transport's final approach. Explicit squad flag orders still win below.
    if (t >= c->roofCheckAt) {
        c->roofCheckAt = t + 1500; c->roofOrder = 0;
        int seat;
        if (drop_manifest(v, team, t, 1, &seat)) {
            float nearest = 450.0f;
            for (int f = 0; f < g_cpCount; f++) {
                if (!high_flag(f) || g_fi[f].owner == team ||
                    (g_drop[i].flag == f && t < g_drop[i].retryAt)) continue;
                float distance = dist2d(pos, g_fi[f].pos);
                if (distance < nearest) { nearest = distance; c->roofOrder = f + 1; }
            }
        }
    }
    int f = c->roofOrder - 1;
    if (f < 0 && g_drop[i].vehicle == v && g_drop[i].active && t - g_drop[i].started <= 55000)
        f = g_drop[i].flag;
    if (f >= 0 && f < g_cpCount && g_fi[f].ok && g_fi[f].owner != team && !ordered_flag(b, team, pos, t)) {
        b->targetFlag = f; memcpy(b->target, g_fi[f].pos, sizeof b->target);
    }
}
static int gun_line_ok(const float *a, const float *q);   // gunner_heli.inc
static int air_line_ok(const float *a, const float *q);
static void heli_fly(int i, Bot *b, void *v, int team, ULONGLONG t, Heli *h)
{
    HeliCtl *c = &g_hctl[i];
    // Only the engine's own transform is flown on. The matrix search can hand back a copy or a point on the ground under the
    // helicopter: flying on that gave full throttle and full yaw on phantom errors. No engine transform: stays on the ground,
    // controls neutral, and the no-control check lets the pilot out.
    const float *m = vehicle_engine_xf(v);
    if (!m) { static unsigned nl; if (nl++ < 20) H->log("heli: %s - no engine transform: stays on the ground", vehicle_name(v)); b->heliPilot = 1; return; }
    if (t - h->startAt < 50 || !c->winAt) { memset(c, 0, sizeof *c); c->sign[0] = -1; c->sign[1] = -1; c->sign[2] = 1;   /* (yaw -1: on Hardline +1 turn lowers the heading. Pitch -1: log 2026-11-06 18:01 - asked for nose up at +1, 32 of 43 flights went past 40 deg nose down. Roll +1: not settled by the log) */ c->winAt = t; c->lastAt = t; c->lastY = m[13]; c->lastX = m[12]; c->lastZ = m[14]; }
    const float *p = m + 12;
    {   // the reading jumped: not trusted this frame
        float jx = p[0] - c->lastX, jy = p[1] - c->lastY, jz = p[2] - c->lastZ;
        if (jx * jx + jy * jy + jz * jz > 3600) {
            static unsigned jl; if (jl++ < 20) H->log("heli: %s - its position jumped %.0f m: controls neutral this frame", vehicle_name(v), sqrtf(jx * jx + jy * jy + jz * jz));
            c->lastX = p[0]; c->lastY = p[1]; c->lastZ = p[2]; c->lastAt = t; b->heliPilot = 1; return;
        }
    }
    float dt = (t - c->lastAt) / 1000.0f;
    if (dt > 0.05f) { c->vy = c->vy * 0.7f + 0.3f * (p[1] - c->lastY) / dt; c->vx = c->vx * 0.7f + 0.3f * (p[0] - c->lastX) / dt; c->vz = c->vz * 0.7f + 0.3f * (p[2] - c->lastZ) / dt; c->lastX = p[0]; c->lastZ = p[2]; c->lastY = p[1]; c->lastAt = t; }
    float yaw = atan2f(m[8], m[10]), pitch = asinf(fmaxf(-1, fminf(1, m[9]))), roll = asinf(fmaxf(-1, fminf(1, m[1])));
    choose_target(i, b, team, p);

    // an enemy near: attack helicopters go for it
    const char *category = vehicle_name(v);
    int airTarget = 0;
    int attack = strstr(category, "ATTACK") || strstr(category, "attack") || strstr(category, "scout") || strstr(category,"SCOUT"), firing = 0;
    if (!attack) transport_objective(i, b, c, v, team, p, t);
    float aim[3]; memcpy(aim, b->target, sizeof aim);
    float ground = p[1] - 200;
    if (t >= c->gndAt) { c->gndAt = t + 150; c->gndHit = 0; float a[3] = { p[0], p[1] - 2, p[2] }, e[3] = { p[0], p[1] - 300, p[2] }, hh[3]; if (ray_cast(a, e, hh, NULL)) { c->gndHit = 1; c->gndY = hh[1]; } }   // (lag fix 0.3.1: rays a few times a second, not every frame)
    if (c->gndHit) ground = c->gndY;
    float want = fmaxf(aim[1] + HELI_CRUISE_UP, ground + 25);
    float dist = dist2d(p, aim);
    if (attack) {
        // (lag fix 0.3.1) who to attack is chosen 4 times a second, with its line-of-sight rays; where it is, every frame
        if (t >= c->scanAt) { c->scanAt = t + 250; c->tgt = NULL;
        float best = 1e9f;
        for (int j = 0; j < g_playerCount; j++) {
            void *pl = g_players[j];
            int pt = FIELD(pl, OFF_PLAYER_TEAM, int);
            if (!pt || pt == team) continue;
            void *ev = player_vehicle(pl, NULL); float q[3];
            if (ev) { const float *qq = veh_pos(ev); if (!qq) continue; memcpy(q, qq, 12); }
            else { void *s = bot_soldier(pl); if (!s) continue; memcpy(q, soldier_pos(s), 12); q[1] += 1; }
            float d = sqrtf((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]));
            // (the tester 2026-10-29: "helicopters fight each other") an enemy aircraft out to 300 m comes first (scored 200 m
            // nearer), then anything within 150 m
            int air = ev && name_is_air(vehicle_name(ev));
            float range = air ? 500 : 220, score = d - (air ? 400 : 0);   /* (the tester 2026-10-30: "increase their range" - infantry / ground 300 m, was 150) */
            if (d < 0.5f || d > range || score >= best) continue;
            // (clear_line wants the ray to end within 0.6 m of the target's centre: on a vehicle or helicopter it stops on the hull, so they were never picked. the tester 2026-11-07)
            float st = fminf(8.0f, d * 0.5f), s0[3] = { p[0] + (q[0] - p[0]) / d * st, p[1] + (q[1] - p[1]) / d * st, p[2] + (q[2] - p[2]) / d * st };
            if (ev ? !air_line_ok(s0, q) : !clear_line(s0, q)) continue;
            best = score; c->tgt = pl;
        }
        }
        if (c->tgt) {
            int there = 0; for (int j = 0; j < g_playerCount && !there; j++) there = g_players[j] == c->tgt;
            if (there) {
                void *ev = player_vehicle(c->tgt, NULL); const float *qq = NULL; float dy = 0;
                if (ev) qq = veh_pos(ev); else { void *s = bot_soldier(c->tgt); if (s) { qq = soldier_pos(s); dy = 1; } }
                if (qq) {
                    memcpy(aim, qq, 12); aim[1] += dy; firing = 1;
                    if (ev) { veh_lead(ev, aim, dist2d(p, aim), 500); airTarget = name_is_air(vehicle_name(ev)); }
                }
            } else c->tgt = NULL;
        }
        if (firing) { dist = dist2d(p, aim); want = airTarget ? fmaxf(aim[1], ground + 15) : fmaxf(fminf(want, aim[1] + 25), ground + 15); }   // (a helicopter: at its height, to get the nose on it)
    }
    // Attack run (the tester 2026-11-07: "the attack chopper should pitch down and fire at people"): at a target on the ground it flies in 30 m over it, nose
    // on it, then breaks off and climbs when close or low
    float agl = c->gndHit ? p[1] - c->gndY : 200;
    int groundRun = attack && firing && !airTarget;
    if (groundRun) {
        if (t >= c->breakUntil && (dist < 45 || agl < 16)) c->breakUntil = t + 3500;
        want = t < c->breakUntil ? ground + 55 : fmaxf(aim[1] + 30, ground + 28);
    }
    AttackPass *pass=attackPass+i;
    if (pass->vehicle!=v || pass->flight!=h->startAt) {
        memset(pass,0,sizeof *pass);pass->vehicle=v;pass->flight=h->startAt;
    }
    if (groundRun && agl>12 && t-h->startAt>5000 && dist<155) {
        if (!pass->started && t>=pass->ending) pass->started=t;
        if (pass->started && t>=pass->probeAfter && (dist<39 || p[1]-aim[1]>dist*0.70f || t-pass->started>6800)) {
            pass->probeAfter=t+1400;
            static const float offsets[]={0.45f,-0.45f,1.05f,-1.05f,1.75f,-1.75f};
            for (int k=0;k<6;k++) {
                float bearing=yaw+offsets[(i&1)?k^1:k];
                if (!flight_lane_clear(p,bearing,62)) continue;
                pass->exit[0]=p[0]+sinf(bearing)*75;
                pass->exit[1]=fmaxf(p[1]+5,ground+48);
                pass->exit[2]=p[2]+cosf(bearing)*75;
                pass->ending=t+5200;
                break;
            }
            pass->started=0;
        }
    } else if (!groundRun) pass->started=0;
    if (attack && !airTarget && t<pass->ending && dist2d(p,pass->exit)>13) {
        memcpy(aim,pass->exit,12);
        dist=dist2d(p,aim);want=fmaxf(aim[1],ground+36);
        firing=groundRun=0;
        b->why="leaving helicopter attack pass";
    }
    int dropping = !attack && transport_approach(i, v, team, b->targetFlag, p, c->vx, c->vy, c->vz, t);
    if (dropping) {
        b->why = "approaching passenger drop";
        memcpy(aim, g_drop[i].aim, sizeof aim); dist = dist2d(p, aim);
        want = fmaxf(aim[1] + 23, ground + 22);
    } else if (!attack && b->targetFlag >= 0 && dist < 70) want = fmaxf(aim[1] + 25, ground + 25);
    int airlift = dropping || (c->roofOrder && c->roofOrder == b->targetFlag + 1 && !attack);
    int detour = t - h->startAt > 5000 && agl > 10 && (!firing || airlift) && transport_detour(c, p, aim, b->targetFlag, t);
    if (detour) { dist = dist2d(p, aim); want = fmaxf(want, fmaxf(ground + 22, aim[1])); b->why = "flying around building"; }
    float dx = aim[0] - p[0], dz = aim[2] - p[2];
    if (dropping && dist < 38) {
        dx -= c->vx * 1.8f; dz -= c->vz * 1.8f;
        dist = hypotf(dx, dz);
    }
    float yawErr = dropping && dist < 2 ? 0 : wrap_pi(atan2f(dx, dz) - yaw);
    // (the tester 2026-11-07: door guns only reach one side) A transport with gunners aboard circles a flag it doesn't hold, side on, 50 m out: nose along the circle, a little inward when outside
    // it and outward when inside. Lifting off, the tower check and the height loop are as before.
    int orbit = 0;
    if (!detour && !dropping && !attack && b->targetFlag >= 0 && b->targetFlag < MAX_CPS && g_fi[b->targetFlag].ok && g_fi[b->targetFlag].owner != team && t - h->startAt > 8000 && dist < (c->orbit ? 150.0f : 110.0f)) {
        if (t >= c->orbitAt) { c->orbitAt = t + 1000; c->orbitSide = gun_seat_side(v, c->orbitSide); }
        if (c->orbitSide) {
            float off = 1.5708f + fmaxf(-0.7f, fminf(0.5f, (50.0f - dist) * 0.02f));
            yawErr = wrap_pi(atan2f(aim[0] - p[0], aim[2] - p[2]) - c->orbitSide * off - yaw);
            orbit = 1;
            if (!c->orbit) { static unsigned ol; if (ol++ < 60) H->log("heli: %s circles flag %d side on (%+d) with its gunners, %.0f m away", vehicle_name(v), b->targetFlag, c->orbitSide, dist); }
        }
    }
    c->orbit = orbit;
    if (orbit) b->why = "orbiting flag";
    // Towers, cranes, cliffs (the tester 2026-10-29: "pilots should avoid towers or anything really high"): three rays 80 m
    // ahead along the nose (level, and 8 m / 16 m below it) - something there: climb over it and hold the nose level
    // until clear; the climb aims 15 m over the highest point the rays found.
    int blockedAhead = 0;
    {
        // (the tester 2026-10-30: "choppers hit buildings instead of navigating between buildings" - only the nose line was
        // looked along; a helicopter sliding sideways or turning met the building beside it) also 25 degrees either side
        // of the nose and along the way it is actually moving
        float top = c->obsTop, sp = sqrtf(c->vx * c->vx + c->vz * c->vz);
        float course = airlift || detour ? atan2f(aim[0] - p[0], aim[2] - p[2]) : yaw;
        float dirs[4] = { course, course + 0.45f, course - 0.45f, sp > 3 ? atan2f(c->vx, c->vz) : course };
        if (t >= c->obsAt) { c->obsAt = t + 200; top = -1e9f;   // (lag fix 0.3.1: up to 24 rays a look, 5 looks a second)
        for (int k = 0; k < 12; k++) {
            float hx = sinf(dirs[k / 3]), hz = cosf(dirs[k / 3]), len = k / 3 == 3 ? fmaxf(60, sp * 5) : 80;
            if (airlift || detour) {
                float braking = sp * sp / 7.0f;
                len = k / 3 == 3 ? fminf(len, 8 + braking) : fminf(len, fmaxf(8, dist2d(p, aim) - 10));
                if (detour && k/3 != 3) len = fminf(len, 20);
            }
            float a[3] = { p[0] + hx * 10, p[1] - (k % 3) * 8.0f, p[2] + hz * 10 }, e[3] = { a[0] + hx * len, a[1], a[2] + hz * len }, hh[3];
            if (ray_cast(a, e, hh, NULL)) {
                blockedAhead = 1;
                float u0[3] = { hh[0] + hx * 2, hh[1] + 80, hh[2] + hz * 2 }, u1[3] = { u0[0], hh[1] - 1, u0[2] }, top0[3];
                if (ray_cast(u0, u1, top0, NULL)) top = fmaxf(top, top0[1]);
                else top = fmaxf(top, hh[1] + 20);
            }
        }
        if (airlift && blockedAhead) {
            float stopping = fmaxf(7, sp*sp / 6.0f);
            float distance = fminf(dist2d(p,aim),fminf(55,stopping + 15));
            if (flight_lane_clear(p,course,distance) && (sp < 2 || flight_lane_clear(p,dirs[3],stopping)))
                blockedAhead = 0;
        }
        c->obsBlocked = blockedAhead; c->obsTop = top; }
        blockedAhead = c->obsBlocked;
        if (blockedAhead) { want = fmaxf(want, top + 20); static unsigned tl; if (tl++ < 20) H->log("heli: %s - something tall ahead (top %.0f): climbing to %.0f", vehicle_name(v), top, want); }
    }
    float tiltWant = t - h->startAt < 5000 ? 0 : dist > 80 ? -0.35f : dist > 30 ? -0.35f * (dist - 30) / 50 : 0.05f;
    if (!firing && t - h->startAt >= 5000) tiltWant = fmaxf(-0.5f, fminf(0.22f, -dist * 0.006f + (c->vx * sinf(yaw) + c->vz * cosf(yaw)) * 0.055f));
    if (!firing) tiltWant *= fmaxf(0, 1 - fabsf(yawErr) / 1.5f);   // (AltBotMod: no nose-down while turning hard)
    if (firing) tiltWant = fmaxf(-0.7f, fminf(0.3f, atan2f(aim[1] - p[1], fmaxf(1, dist))));   // nose at it (the full angle: x0.8 aimed short)
    if (groundRun) { if (t < c->breakUntil) tiltWant = -0.1f; else if (dist > 180) tiltWant = fminf(tiltWant, -0.35f); }   // (breaking off / still far: flying, not hanging there aiming)
    if (orbit) { float fw = c->vx * sinf(yaw) + c->vz * cosf(yaw); tiltWant = fmaxf(-0.22f, fminf(0.05f, (fw - 12) * 0.03f)); }   // (about 12 m/s round the circle)
    if (fabsf(yawErr) > 1.2f) tiltWant = 0.03f;
    // Settle in both horizontal axes. A turning helicopter can slide sideways while facing the landing point.
    int hover = (detour || dropping) && dist2d(p, aim) < 85 && t - h->startAt >= 5000;
    float hoverRoll = 0;
    if (hover) {
        float dx = aim[0]-p[0], dz = aim[2]-p[2], length = hypotf(dx,dz);
        float gain = fminf(0.20f, 7.0f / fmaxf(length, 1));
        float ax = dx*gain - c->vx, az = dz*gain - c->vz;
        tiltWant = fmaxf(-0.33f, fminf(0.30f, -(ax*sinf(yaw) + az*cosf(yaw))*0.026f));
        // Roll on the transport responds slowly. Brake before it builds a sideways oscillation.
        hoverRoll = fmaxf(-0.11f, fminf(0.11f, -(ax*cosf(yaw) - az*sinf(yaw))*0.027f));
        if (dropping && !detour && length < 42) yawErr = 0;
    }
    // (the tester 2026-10-29: "helicopters crashed all around - they should go up vertically first") straight up off the pad
    // until 20 m clear of the ground (and near the cruise height) - no nose-down before that
    int climbFirst = 0;
    if (p[1] < fmaxf(ground + 20, groundRun ? -1e9f : want - 12)) { tiltWant = 0.02f; climbFirst = t - h->startAt < 20000 && !firing; }
    if (blockedAhead && want > p[1] + 3) tiltWant = 0.05f;   // (no flying into it while climbing over)   // (facing well away: hover and turn first - a transport flew off the map nose-first, yaw err 3.0, 2026-10-29)
    // Nose down is limited to 15 degrees, and past that it only pulls up (the tester 2026-11-06: "pitch forward enough to crash")
    // (log 2026-11-07: the flat 15 degree limit held helicopters to 14 m/s all the way across the map) 29 degrees cruising, 40 on an attack run, 15 when low
    float noseLimit = groundRun && agl >= 18 ? -0.7f : agl >= 25 ? -0.5f : -0.26f;
    tiltWant = fmaxf(noseLimit, tiltWant);
    if (pitch < noseLimit - 0.08f) tiltWant = 0.05f;
    int holdLevel = t - h->startAt < 5000 || climbFirst || p[1] < ground + 20;   // off the pad and until 20 m clear of the ground: straight up and level, no turning
    if (holdLevel) tiltWant = fmaxf(tiltWant, 0.02f);
    float rollWant = !holdLevel && fabsf(yawErr) > 0.3f ? (yawErr > 0 ? 0.12f : -0.12f) : 0;
    if (hover && !holdLevel && !(blockedAhead && want > p[1] + 3)) rollWant = hoverRoll;
    // Turn with yaw while braking horizontal drift. Hysteresis keeps the nose steady near a tower corner.
    if (detour || (!orbit && !firing && dist > 18)) {
        if (fabsf(yawErr) > 0.95f) c->pivot = 1;
        if (fabsf(yawErr) < 0.32f) c->pivot = 0;
    } else c->pivot = 0;
    if (c->pivot && agl > 8 && t - h->startAt > 5000) {
        float forward = c->vx*sinf(yaw) + c->vz*cosf(yaw);
        float lateral = c->vx*cosf(yaw) - c->vz*sinf(yaw);
        tiltWant = fmaxf(-0.20f, fminf(0.22f, forward*0.05f));
        rollWant = fmaxf(-0.18f, fminf(0.18f, lateral*0.05f));
        b->why = "yawing onto flight path";
    }
    int recovering = airlift && (fabsf(roll) > 0.50f || fabsf(pitch) > 0.65f || c->vy < -11);
    if (recovering) { tiltWant = rollWant = yawErr = 0; }
    // Yaw uses the measured angular rate in radians per second below.
    float u[3] = { 0, fmaxf(-1, fminf(1, (tiltWant - pitch) * 4.0f)), fmaxf(-1, fminf(1, (rollWant - roll) * 4.0f)) };
    // limits: gentle inputs; spinning or tipped over: no more yaw until it settles
    if (!c->rateAt) { c->rateAt = t; c->rateYaw = yaw; }
    else if (t - c->rateAt >= 50) { c->yawRate = wrap_pi(yaw - c->rateYaw) / ((t - c->rateAt) / 1000.0f); c->rateYaw = yaw; c->rateAt = t; }
    u[1] = fmaxf(-0.6f, fminf(0.6f, u[1])); u[2] = fmaxf(-0.25f, fminf(0.25f, u[2]));
    float desiredRate = fmaxf(-0.85f, fminf(0.85f, yawErr * 1.45f));
    u[0] = fmaxf(-0.65f, fminf(0.65f, (desiredRate - c->yawRate) * 0.85f));
    if (recovering || t - h->startAt < 5000 || agl < 6 || fabsf(roll) > 0.6f || fabsf(pitch) > 0.9f) u[0] = 0;
    float now3[3] = { yaw, pitch, roll };
    // self-check: input u (wanting the angle to go up when positive) against how the angle went
    for (int k = 0; k < 3; k++) {
        if (c->prev[k] != 0 || k) c->acc[k] += u[k] * wrap_pi(now3[k] - c->prev[k]);
        c->prev[k] = now3[k];
    }
    if (t - c->winAt > 1500) {
        static const char *nm[3] = { "yaw", "pitch", "roll" };
        // (2026-10-29: "a chopper is just spinning in the air" - the yaw sign flipped back and forth on noise during attacks and
        // ended up wrong: a runaway spin) each axis may flip once, on clear evidence only - AltBotMod calibrates its signs once too
        { static unsigned sl; if (sl++ < 80) H->log("heli: %s axis check yaw %.2f pitch %.2f roll %.2f (negative: that axis has the wrong sign), yaw rate %.2f", vehicle_name(v), c->acc[0], c->acc[1], c->acc[2], c->yawRate); }
        for (int k = 0; g_heliFlip && k < 3; k++) if (c->acc[k] < -0.3f && c->flips[k] < 1) { c->sign[k] = -c->sign[k]; c->flips[k]++; H->log("heli: %s - %s input turned it the wrong way: sign now %+.0f", vehicle_name(v), nm[k], c->sign[k]); }
        // Pitch and roll may correct their sign once, only early in a flight on the engine's transform and only when already tilted that way: a wrong
        // sign is a crash within seconds. (Yaw never: a flip on a bad reading spun one in.)
        for (int k = 1; k <= 2; k++) if (c->acc[k] < -0.25f && c->flips[k] < 1 && t - h->startAt < 12000 && fabsf(now3[k]) > 0.15f) { c->sign[k] = -c->sign[k]; c->flips[k]++; H->log("heli: %s - %s input worked against it at %.2f: sign now %+.0f", vehicle_name(v), nm[k], now3[k], c->sign[k]); }
        c->acc[0] = c->acc[1] = c->acc[2] = 0; c->winAt = t;
    }
    b->yawIn = c->sign[0] * u[0];
    b->turn = b->yawIn;   // (the soldier turn input as well: on some helicopters the yaw axis alone did nothing. Same sign here: BF4's core flips turn in vehicles, Hardline's doesn't; both land on EIAYaw)
    b->pitch = c->sign[1] * u[1];
    b->roll = c->sign[2] * u[2];
    float dy = want - p[1];
    float climbRate = fmaxf(-4, fminf(8, dy * 0.42f));
    float thr = t - h->startAt < 4000 ? 1 : fmaxf(0, fminf(1, 0.45f + (climbRate - c->vy) * 0.15f));
    b->fwd = thr;   // EIAThrottle (collective)
    b->heliPilot = 1;
    if (climbFirst) b->fwd = 1;   /* (full collective until clear) */
    if (dy < -20 && c->vy > 2) b->fwd = -0.25f;   // far too high: brake (down)
    if (recovering && c->vy < -3) b->fwd = 1;
    // Both faction attack helicopter blueprints equip pilot machine guns.
    // Reacquire a contact after losing sight and let the equipped gun own ammunition and rate of fire.
    float yawTol = fmaxf(0.03f, atanf((airTarget ? 8.0f : 5.0f) / fmaxf(dist, 1)));
    float aimEl = atan2f(aim[1] - p[1], fmaxf(1, dist));   // (the real angle to it: tiltWant is limited, and held level near the ground)
    if (attack && firing && fabsf(yawErr) < yawTol && fabsf(aimEl - pitch) < fmaxf(0.1f, atanf(6.0f / fmaxf(dist, 1)))) {
        { static ULONGLONG fa; if (t >= fa) { fa = t + 5000; H->log("heli: %s fires at %s %.0f m away", (char *)b->player + OFF_PLAYER_NAME, airTarget ? "a helicopter" : "a target", dist); } }
        if(c->gunTarget!=c->tgt || t-c->gunClear>300){c->gunTarget=c->tgt;c->gunSince=t;}
        c->gunClear=t;
        ULONGLONG elapsed=t-c->gunSince;
        if(elapsed<160)b->buttons|=BTN_WEAPON1;
        else if(elapsed>=250 && (elapsed-250)%1500<1100)b->buttons|=BTN_FIRE;
    }
    static unsigned traced;
    if (t - h->logAt > 3000 && traced++ < 300) {
        h->logAt = t;
        H->log("heli: %s %s at %.0f %.0f %.0f (want %.0f up, ground %.0f), to %.0f m, yaw err %.2f, pitch %.2f (want %.2f), roll %.2f, thr %.2f vy %.1f%s",
               (char *)b->player + OFF_PLAYER_NAME, vehicle_name(v), p[0], p[1], p[2], want, ground, dist, yawErr, pitch, tiltWant, roll, b->fwd, c->vy, firing ? ", attacking" : "");
    }
}
// A soldier on a helicopter's ledge: the seat keeps the soldier as the controllable, so it comes through here as if on foot, moving at the helicopter's
// speed (the "seated" check wants it standing still): it walked, and tried to jump off "edges" (log: chute jumps at 80 m up over the map).
// Here it stays put and shoots with its own weapons; over the flag it gets out and parachutes down (parachute.inc).
static int heli_ledge(int i, Bot *b, void *soldier, const float *pos, int team, ULONGLONG t)
{
    const float *vel = (const float *)((char *)soldier + OFF_SOLDIER_VELOCITY);
    if (vel[1] < -4) return 0;   // (falling: the parachute's business)
    int k = -1; float bd = 9;
    for (int q = 0; q < g_knownVehN; q++) {
        KnownVeh *kv = &g_knownVeh[q];
        if (!kv->occupied || !name_is_air(kv->name) || t - kv->seenAt > 3000) continue;
        const float *hp = veh_pos(kv->v);
        if (!hp || fabsf(hp[1] - pos[1]) > 6) continue;
        float d = dist2d(hp, pos);
        if (d < bd) { bd = d; k = q; }
    }
    if (k < 0 || air_below(pos) < 5) return 0;
    void *hv = g_knownVeh[k].v;
    g_airAt[i] = t; g_ledgeRider[i].vehicle = hv; g_ledgeRider[i].player = b->player; g_ledgeRider[i].at = t;
    b->why = "on a helicopter's ledge"; b->npts = 0;
    combat_tick(i, b, soldier, team);
    b->fwd = b->strafe = 0; b->buttons &= ~(BTN_SPRINT | BTN_JUMP); b->action = 0;
    AirDrop *order = drop_order(hv, team, -1, t);
    if (order) {
        float foot[3];
        if ((t / 250) % 2 == 0 && drop_patch(pos[0], pos[2], order->aim[1], pos[1] - 4, foot) && fabsf(foot[1] - order->aim[1]) < 2.5f && in_area(foot, &g_fi[order->flag], 0.95f)) {
            prepare_descent(i, b, order, t);
            b->buttons |= (t / 500) % 2 ? BTN_EXIT : BTN_INTERACT;
        }
    }
    b->progressAt = t; memcpy(b->progressPos, pos, 12);
    return 1;
}
static int gunner_think(int i, Bot *b, void *v, int seat, int team);   // gunner.inc
static void combat_tick_vehicle(int i, Bot *b, void *v, int team, int seat) { gunner_think(i, b, v, seat, team); b->roll = b->turn; b->yawIn = b->turn; }   // (turret traverse: AltBotMod drives it on the axis after pitch, roll; yaw too)

// A bot in an aircraft. Returns 1 when handled (0: the caller makes it get out).
static int heli_think(int i, Bot *b, void *v, int seat, int team)
{
    if (!g_heliMode) return 0;
    g_airAt[i] = now_ms();
    { const char *nm0 = vehicle_name(v); if (strstr(nm0, "JET") || strstr(nm0, "PLANE") || strstr(nm0, "jet") || strstr(nm0, "plane")) return 0; }   // jets are never flown (the control probe flew one into a hill, 2026-10-27)
    ULONGLONG t = now_ms();
    Heli *h = &g_heli[i];
    b->why = seat == 0 ? "piloting helicopter" : "riding in helicopter";
    if (h->veh != v) {
        memset(h, 0, sizeof *h); h->veh = v; h->startAt = t; veh_hp_note(v, 1, 1);   /* (a new vehicle can reuse an old one's address: its health reads again from the next hit) */
        int k = veh_xf_index(v);
        H->log("heli: %s gets in %s seat %d (%s)", (char *)b->player + OFF_PLAYER_NAME, vehicle_name(v), seat, b->takingAt && t - b->takingAt < 8000 ? "walked up, E" : "spawned in");
        {   // the physics part cars keep their matrix in ([+0x208]+0x80): what a helicopter's holds (quaternion + position?)
            const float *pb = vehicle_body(v) ? (const float *)vehicle_body(v) : NULL;
            static unsigned dumps; if (pb && dumps++ < 4 && !IsBadReadPtr(pb, 0x300)) for (int r = 0; r < 0x300 / 4; r += 8)
                H->log("heli: [+0x208]+%#05x %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f", r * 4, pb[r], pb[r + 1], pb[r + 2], pb[r + 3], pb[r + 4], pb[r + 5], pb[r + 6], pb[r + 7]);
            void *rs = FIELD(b->player, 0x1648, void *);
            if (rs && !IsBadReadPtr(rs, 0x400)) { const float *sp = soldier_pos(rs); H->log("heli: pilot soldier at %.1f %.1f %.1f, bot last stood at %.1f %.1f %.1f", sp[0], sp[1], sp[2], b->lastPos[0], b->lastPos[1], b->lastPos[2]); }
        }
        if (k >= 0) for (int c = 0; c < g_vehXf[k].nc; c++)
            H->log("heli: %s candidate %d [+%#x]+%#x at %.1f %.1f %.1f heading %.2f", vehicle_name(v), c, g_vehXf[k].cpo[c], g_vehXf[k].coff[c], g_vehXf[k].c0[c][0], g_vehXf[k].c0[c][1], g_vehXf[k].c0[c][2], g_vehXf[k].c0[c][3]);
    }
    b->fwd = b->strafe = b->turn = 0; b->buttons = 0; b->action = 0; b->pitch = 0; b->roll = 0; b->yawIn = 0; b->throttleIn = 0;
    {   // Nearly wrecked (the tester 2026-11-07): everyone out, high enough for the parachute or on the ground. In between the pilot lets it down and the others hold on.
        float hpf = veh_hp_frac(v);
        // (0.3.14 log: of 7 bails 6 were on the ground, "0 m up": the pilot got out of a helicopter that could still fly - the tester: "pilots seem to abandon helicopters". The next
        // bot in reads full health until its first hit, then gets out again.) In the air: out below 18% with room for the parachute. On the ground: only when it is all but gone (5%).
        const float *hb0 = veh_pos(v); float ab0 = hb0 ? air_below(hb0) : 0;
        if (hpf < 0.18f && (ab0 >= 3 || hpf < 0.05f)) {
            const float *hb = hb0; float ab = ab0;
            if (ab >= 15 || ab < 3) {
                static ULONGLONG bl; if (t >= bl) { bl = t + 2000; H->log("heli bail: %s health %.0f%%, %.0f m up, %s gets out", vehicle_name(v), hpf * 100, ab, (char *)b->player + OFF_PLAYER_NAME); }
                vehicle_exit(b, t, &g_drv[i], "the helicopter is nearly wrecked");
                return 1;
            }
            if (seat == 0) { b->fwd = 0.25f; return 1; }
        }
    }
    // (the tester 2026-11-07: seated gunners stay and use the guns. Only bots riding on the ledge jump over the flag: heli_ledge.)
    if (seat > 0) {
        AirDrop *order = drop_order(v, team, seat, t);
        if (order) {
            prepare_descent(i, b, order, t);
            if ((t / 250) % 2 == 0) b->buttons |= (t / 500) % 2 ? BTN_EXIT : BTN_INTERACT;
            b->why = "deploying over flag"; radio_line(b,"Leaving the helicopter over our objective."); return 1;
        }
    }
    if (seat != 0) { combat_tick_vehicle(i, b, v, team, seat); return 1; }   // gunner / passenger seats: shoot
    // +0x168 rises with the throttle (rotor speed?) and the helicopter does fly: if the transform in use stands still
    // while it reads 8+, it is the wrong one - every matrix becomes a candidate again and the one that moves wins.
    {
        const float *p = veh_pos(v);
        if (p && t - h->checkAt > 4000) {
            if (!vehicle_engine_xf(v) && h->checkAt && FIELD(v, 0x168, float) > 8 && dist2d(p, h->lastP) < 1 && fabsf(p[1] - h->lastP[1]) < 1) {
                static const float nowhere[3] = { 1e6f, 0, 1e6f };
                vehicle_xf_locate(v, nowhere);
                H->log("heli: %s reads %.1f at +0x168 but its transform stood still: searching again", vehicle_name(v), FIELD(v, 0x168, float));
            }
            h->checkAt = t; memcpy(h->lastP, p, 12);
        }
    }
    if (vehicle_xf_pick_moving(v, h->lastFwd > 0.5f)) H->log("heli: %s - switched to the transform that moved", vehicle_name(v));
    if (g_heliMode == 1) { heli_probe(i, b, v, t, h); h->lastFwd = b->fwd; return 1; }
    {   // on the pad: teammates walking up to it - wait for them (up to 15 s); the flight starts fresh after
        static ULONGLONG boardAt[MAX_BOTS]; static void *boardVeh[MAX_BOTS];
        if (boardVeh[i] != v) { boardVeh[i] = v; boardAt[i] = t; }
        if (t - boardAt[i] < 20000) {
            int coming = 0;
            const float *hp0 = veh_pos(v);
            for (int o = 0; o < H->botCount; o++) if (hp0 && o != i && !g_bot[o].inVehicle && ((g_bot[o].takingAt && t - g_bot[o].takingAt < 5000 && dist2d(g_bot[o].lastPos, hp0) < 12) || (g_bot[o].boardHeli == v && t - g_bot[o].boardHeliAt < 2000))) coming++;
            if (coming && hp0 && air_below(hp0)<6 && t-h->startAt<5000) { h->startAt = t; return 1; }
        }
    }
    {   // A pilot with no control (seated through enterEntry, the helicopter answers nothing): not 3 m up after 20 s of
        // full collective - it gets out and the helicopter is left for 60 s (Siege 2026-10-30: 3 of 6 sat on their pads)
        static float y0[MAX_BOTS], yMax[MAX_BOTS], p0[MAX_BOTS][3]; static void *v0[MAX_BOTS];
        const float *hp = veh_pos(v);
        if (hp) {
            if (v0[i] != v || t - h->startAt < 100) { v0[i] = v; y0[i] = hp[1]; yMax[i] = hp[1]; memcpy(p0[i], hp, 12); }
            if (hp[1] > yMax[i]) yMax[i] = hp[1];
            if (t - h->startAt > 20000 && yMax[i] - y0[i] < 3 && dist2d(hp, p0[i]) < 5 && air_below(hp)<6) {   // (10 s, was 20: retried sooner - the tester "4 choppers in the air")   // (not moved at all - one flying level is fine)
                static unsigned fl; if (fl++ < 20) H->log("heli: %s has no control of the %s (not 3 m up in 20 s) - gets out", (char *)b->player + OFF_PLAYER_NAME, vehicle_name(v));
                known_veh_skip(v, t + 15000); vehicle_exit(b, t, &g_drv[i], "no control of the helicopter"); return 1;
            }
        }
    }
    heli_fly(i, b, v, team, t, h);
    return 1;
}

// A human flying a helicopter (seat 0): every 0.5 s its engine transform, how it is tilted, how fast it climbs, and the
// vehicle's fields that react to the pilot's input (+0x168 rises with the bots' throttle; +0x3e8 reads 120 with it),
// plus how many dwords of the vehicle changed since the last line - to compare a real flight with the bots' tries.
static void heli_watch_humans(void)
{
    static ULONGLONG at; static void *lastV; static float lastP[3];
    ULONGLONG t = now_ms();
    if (t - at < 500) return;
    for (int j = 0; j < g_playerCount; j++) {
        void *pl = g_players[j];
        if (is_bot_player(pl)) continue;
        int seat = -1; void *v = player_vehicle(pl, &seat);
        if (!v || !vehicle_is_aircraft(vehicle_name(v))) continue;
        const float *m = vehicle_engine_xf(v);
        if (!m) continue;
        at = t;
        if (v != lastV) { lastV = v; memcpy(lastP, m + 12, 12); heli_snap_take(v); H->log("helirec: %s in %s seat %d", (char *)pl + OFF_PLAYER_NAME, vehicle_name(v), seat); return; }
        const float *f = (const float *)v;
        int self = 0;
        if (g_heliSnap && g_heliSnapVeh == v) for (int o = 0; o < 0x2400; o += 4) self += *(unsigned *)((char *)v + o) != g_heliSnap[o / 4];
        H->log("helirec: seat %d at %.1f %.1f %.1f (moved %.1f, up %.1f), heading %.2f pitch %.2f roll %.2f | +0x168 %.2f +0x16c %.2f | +0x3e0 %g %g %g %g | +0x240 %g %g %g %g | %d dwords changed",
               seat, m[12], m[13], m[14], dist2d(m + 12, lastP), m[13] - lastP[1], atan2f(m[8], m[10]), asinf(fmaxf(-1, fminf(1, m[9]))), asinf(fmaxf(-1, fminf(1, m[1]))),
               f[0x168 / 4], f[0x16c / 4], f[0x3e0 / 4], f[0x3e4 / 4], f[0x3e8 / 4], f[0x3ec / 4], f[0x240 / 4], f[0x244 / 4], f[0x248 / 4], f[0x24c / 4], self);
        memcpy(lastP, m + 12, 12);
        heli_snap_take(v);
        return;
    }
}
