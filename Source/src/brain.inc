// Thugbot brain (included by core.c): what each pseudo-player does in "play" mode.
//
//   Conquest (the level has takeable flags): head for the nearest flag the team doesn't own (a per-bot jitter spreads
//   the team over the nearest few), hold it by milling inside it, then move on. TDM: hunt the nearest enemy.
//   Routes come from AltBotMod's raycast grid (nav.c), built in the background on the first round of a level and saved
//   per level; until it is done bots go straight at the target.
//   Stuck (under 0.8 m of progress in 2 s): back off and strafe, block the grid link it was trying, replan, and record
//   the spot in the level's learned file (learn.c) - spots that keep failing stay blocked on the next rounds.
//   Doors and glass: a thin panel across the route (back face within 30 cm, room behind it) is tried with E (a door),
//   then the knife (glass), then a few shots. What worked is remembered per level (Thugbot_learned\<level>.breach) and the
//   nav grid treats thin panels as crossable (at a cost) unless one was learned to stay shut.
#include "nav.h"
#include "learn.h"

#define BRAIN_PATH_MAX 128
typedef struct Bot {
    void *player;
    float path[BRAIN_PATH_MAX * 3];
    int npts, wp;
    float target[3];
    int targetFlag;                 // flag index, -1 = an enemy / milling point
    ULONGLONG planAt, progressAt, unstickUntil, millAt;
    float progressPos[3], progressYaw;
    float fwd, strafe, turn;
    float unstickStrafe;
    int action;                     // pseudo-player action id (1..20) pressed this frame, 0 none
    unsigned buttons;               // BTN_* held this frame (pressed through the input-copy hook)
    float pitch;
    float doorBack[20*3];int doorBackN;ULONGLONG doorClearAt,doorLookAt,doorStable;
    int doorId,doorAccess,doorHelper,doorStandby;ULONGLONG doorWait;float accessIn[3],accessOut[3]; ULONGLONG fixedDetourUntil, doorCheck,doorUntil,doorPressed;
    float doorProbe[3];
    float doorNear[3],doorFar[3],doorStance[3],doorPath[20*3]; int doorPathN,doorWp,doorRouted,doorReturning,doorRetry;
    ULONGLONG openingCheck, openingUntil, crossedUntil, brFacingAt;
    float openingNear[3], openingFar[3], crossedAt[3]; int openingIn,doorCross;
    int brStage;                    // breaching a panel: 0 no, 1 E (door), 2 knife, 3 shots
    int brShut;                     // stage 1: still shut after the first E
    ULONGLONG brAt, brNext;         // stage start; no new breach before brNext
    float brHit[3], brFrom[3], brDir[2];
    float directFrom[3],directTo[3]; ULONGLONG directAt, noRouteSince; // no route yet: when the straight line was last checked / since when
    int directOk;
    float planTo[3];                // the target the last plan was for
    ULONGLONG sideAt; float sideNudge; int sideFloorOk;   // wall at the side: which way to step, floor there
    ULONGLONG lookAheadAt;
    const char *why;                // what it is doing this frame ("bots" dump)
    ULONGLONG approachAfter,crowdSample,skySince;float crowdAnchor[3];int crowdFlag;
    int attackFlag;                 // flag index + 1 it last chose to attack (0 none) - kept across target resets
    ULONGLONG attackChooseAt;       // next time it may change the flag it attacks
    float steerPrev, flipYaw, flipWant, flipDist; unsigned flips;
    float stuckAt[3], escape[3]; int stuckRepeat; ULONGLONG stuckFirst, escapeUntil;   // repeated stuck -> escape point
    ULONGLONG boardReleaseUntil;
    ULONGLONG takingAt;             // pressing E at a car it is taking
    void *crewVeh; int crewFlag, crewGo; ULONGLONG crewAt; float crewPos[3];   // the vehicle it left to walk to a flag: only ever compared, never read
    void *noVeh; ULONGLONG noVehUntil;   // a car it couldn't get into (4 s of E): left alone for a minute
    void *roofVeh; ULONGLONG roofAt, roofSince; float roofPos[3];
    void *pursuitTarget;
    ULONGLONG pursuitUntil;
    void *jobCar;
    float jobDest[3];
    ULONGLONG jobRideUntil, jobWalkUntil;
    void *takeVeh;   // the vehicle takingAt belongs to (0.4.3: the 12 s ran on across vehicles)   // a helicopter above it (on a roof) it is walking to
    ULONGLONG seatedSince, seatedStillSince;   // standing still inside a known car (a passenger seat); the car stopped too
    ULONGLONG scrapeAt, trailRetryAt; float scrapePos[3];
    float wallContact[3],retreat[3];
    ULONGLONG contactAt,retreatUntil,queueSince;
    ULONGLONG slowSince, slideUntil; float bypass[3], bypassGoal[3]; int slides;   // scraping along a wall

    ULONGLONG spawnAt; float spawnPos[3];   // when / where it last spawned (spawn vehicles)
    int route;                      // the saved route it is on (routes.inc), -1 none
    int brClass;                    // index into g_panelClass: what kind of physics body the panel is
    void *enemy;                    // soldier being engaged
    int stuckSpot;
    ULONGLONG idleAt; float idlePos[3];   // watchdog: where it was 25 s ago
    int avoidFlag;                  // a flag it gave up on (watchdog), -1 none
    ULONGLONG avoidUntil;
    int alive;
    float lastPos[3];
    unsigned seed;
    int routeWaiting;
    int onFootRoute;                 // the final movement inputs came from an ordinary foot route
    int inVehicle;                  // seated in a vehicle this frame (reverse / brake input allowed)
    ULONGLONG poolSince, poolCool, poolOutAt; int poolWet, poolLoops; float poolRim[3], poolBest, poolOutPos[3], poolOutRim[3];   // in a pool, heading for the rim to climb out
    void *boardHeli; ULONGLONG boardHeliAt;   // walking to a teammate's helicopter on the ground (its pilot waits)
    int heliPilot;                  // flying a helicopter this frame: core.c's hook owns pitch, yaw and roll
    float roll, yawIn, throttleIn;  // extra analog inputs through the input hook (EIARoll, EIAYaw): aircraft
    // explore (no real progress for 12 s): walking an open direction picked by rays
    ULONGLONG progAt, exploreUntil, exploreBlockedAt; float progPos[3], exploreDir, exploreFrom[3], tried[3]; int exploreN, triedN;
    int objRoute;                   // the target is an objective (CTF base / flag): plan with known routes like a flag
    int lroute;                     // the learned route it took for its target (human_routes.inc), -1 none
    ULONGLONG spaceAt, spaceFloorAt; float spacePush; int spaceAhead, spaceHeld, spaceFloorOk;   // (unused since the spacing steer came out)
    ULONGLONG waitDirAt; float waitDir; int waitDirOk;
    ULONGLONG crowdSince, pushUntil, pushAt, passCheck;
    float crowdPos[3],pushPos[3],passYaw,passSign;
    ULONGLONG poolTry, poolJumpAt, pitLookAt; float poolWall; int poolJumped;   // getting out of a pool / pit (pool.inc)   // stepping round people: since when, and a push-through spell   // no route yet: the open way towards the target it walks meanwhile
} Bot;
static Bot g_bot[MAX_BOTS];
static void door_index_reset(void);
static void survey_level_reset(void);   // survey.inc
static const unsigned char *drive_mask(void);   // drive.inc
static void camp_level_reset(void);     // camp.inc
static void ctf_level_reset(void);      // ctf.inc
static void bank_reset(void);
static void jobs_reset(void);
static void jobs_marker(int,int,int,int,const float *);
static void rescue_level_reset(void);   // rescue.inc
static float air_below(const float *p);   // parachute.inc
static int pool_exit(Bot *b, void *soldier, const float *pos, ULONGLONG t);   // pool.inc
static int soldier_in_pit(const float *p);   // pool.inc
static void jumps_level_reset(void);   // parachute.inc
static void *g_apHoldV; static ULONGLONG g_apHoldUntil; static int g_apHoldKick;   // aimprobe.inc: a vehicle kept free of bots while a person measures its gun
static void *g_kickVeh; static ULONGLONG g_kickUntil;   // "!out" (editor.inc): bots in that vehicle get out
static int vehicle_known_stopped_human(int k);   // drive.inc
static unsigned g_jitterTurn, g_jitterStrafe, g_jitterTurnFight, g_jitterSteer;   // jitter meter (perf)
static unsigned g_routesShared;   // routes copied from a teammate (plan)
static Bot *g_stTraceBot; static int g_stTraceFrames;   // 30 frames of the top flipper's steering
static void jitter_dump(void)   // the bots whose steering flipped most since the last "perf"
{
    for (int r = 0; r < 4; r++) {
        int best = -1;
        for (int i = 0; i < H->botCount; i++) if (g_bot[i].flips && (best < 0 || g_bot[i].flips > g_bot[best].flips)) best = i;
        if (best < 0) break;
        Bot *b = &g_bot[best];
        if (r == 0) { g_stTraceBot = b; g_stTraceFrames = 30; }
        H->log("perf: flips %u: %s - last at yaw %.2f want %.2f, %.1f m from its aim point, route %d/%d, target flag %d", b->flips,
               (char *)H->bots[best] + OFF_PLAYER_NAME, b->flipYaw, b->flipWant, b->flipDist, b->wp, b->npts, b->targetFlag);
        b->flips = 0;
    }
    for (int i = 0; i < H->botCount; i++) g_bot[i].flips = 0;
}
// [combat.inc hook] defined in objectives.inc / combat.inc (included after the breach code)
static int objective_target(int i, Bot *b, int team, const float *pos);
static void combat_level_reset(void);
static void routes_level_reset(void);   // routes.inc
static void center_path(float *pts, int n, int from);
static int target_dead(const float *p);
static volatile LONG g_unblockAll;   // "unblock": every temporary grid block back now
static void target_mark_alive(const float *p);
static int ladder_tick(int i,Bot *b,void *s,const float *p,ULONGLONG t);
static int repair_halt(int i,Bot *b,void *v,ULONGLONG t);
static int repair_exit(int i,void *v,ULONGLONG t);
static int field_service(int i,Bot *b,void *soldier,const float *pos,int team,ULONGLONG t);
static void lifts_level_reset(void);   // lifts.inc
static int tower_lobby(int i,Bot *b,void *life,const float *p,const float *goal,ULONGLONG t);
static int lift_ride(Bot *b, void *soldier, const float *pos, ULONGLONG t, int activeOnly);
static int parachute_fall(int i, Bot *b, void *soldier, const float *pos, ULONGLONG t, const float *aim);
static int parachute_tick(int i, Bot *b, void *soldier, const float *pos, ULONGLONG t);   // parachute.inc
static ULONGLONG g_airAt[MAX_BOTS];   // last time each bot was aboard an aircraft (heli.inc): leaving one opens the chute at once
static void vehicles_level_reset(void);   // drive.inc
static int vehicle_to_take(int i, const float *pos, const float *target, float *vpOut, const char **nameOut);
static int getin_target(int i, float *vpOut, const char **nameOut); static void getin_stop(int i, const char *why);   // drive.inc: Get In!
static int crew_follow_out_k(int i, int k, ULONGLONG t);   // drive.inc: the human this bot rode with got out
static void help_reset(void);
static void help_use_gear(int i, Bot *b, const float *pos, const float *to, ULONGLONG t);
static int help_target(int i, const float *pos, float *out, int *nearOut);   // drive.inc: Follow me / Need backup
static int name_is_air(const char *nm);   // drive.inc
static int trunk_find(const float *pos, float *rear, void **car);   // drive.inc
static void airlift_reset(void);
static int drop_descent(int i, Bot *b, void *soldier, const float *pos, ULONGLONG t);
static int heli_ledge(int i, Bot *b, void *soldier, const float *pos, int team, ULONGLONG t);   // heli.inc
static const float *veh_pos(void *v); static void veh_lead(void *v, float *q, float dist, float shotSpeed);   // drive.inc
static int playarea_route_ok(const float (*pts)[3], int n); static int playarea_may_drop(int drop, int total, const char *what, const char *path);   // playarea.inc
static void vehicle_onfoot_reset(int i);   // drive.inc
static const char *vehicle_name(void *v);
static int is_bot_player(void *pl);   // human_routes.inc
static void vehicle_taken_note(void);
static void *vehicle_known_ptr(int k);
static int soldier_seated(const float *pos);
static int soldier_riding(const float *pos, const float *vel);
static int vehicle_known_has(void *v);
static int known_index(void *v);
static void getin_boarded(int i, void *v);
static void *player_in_vehicle(void *p);
static const float *vehicle_xf(void *v);   // drive.inc
static int vehicle_near(const float *p, float r);   // drive.inc
static int pax_think(int i, Bot *b, void *soldier, void *v, int team);
static void human_gun_hit(void *giver, const float *victim, const char *what);   // gunner_heli.inc
static int vehicle_has_driver(int k);
static void *player_vehicle(void *pl, int *seatOut);   // vehicles.inc
static int vehicle_think(int i, Bot *b, void *v, int seat, int team);   // drive.inc
static void combat_frame(void);
static void combat_dump(void);
static void combat_tick(int i, Bot *b, void *soldier, int team);

static NavGrid *g_nav;
static int g_navBuilding;
static int g_stairPass;             // 0 = the staircase re-check of this grid still to run
static BLStore *g_learn;
static ULONGLONG g_learnSavedAt;
static int g_learnBlocked;          // grid links blocked from learned bad spots this level
static int g_testAction;            // "act N": pseudo-player action id N held on every bot (live tests)
static volatile LONG g_navRebuild;
static int g_breachN, g_breachLoaded;   // learned door / pane spots (defined with the breach code below)
static float g_strafeSign = -1;  // which way +strafe goes relative to the heading (-1: checked live on locked bots)
static unsigned g_seenInRange, g_seenBlocked;   // engage() since the last "bots": enemies within 60 m / behind walls

static ULONGLONG now_ms(void) { return GetTickCount64(); }
static float dist2d(const float *a, const float *b) { float dx = a[0] - b[0], dz = a[2] - b[2]; return sqrtf(dx * dx + dz * dz); }
static float wrap_pi(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
// The turn input that brings heading `yaw` round to `want`. A pseudo-player's heading can't be turned UP across 0 (in
// our convention; negative turn input raises it): it sticks at exactly 0 and stays there while the input keeps pushing
// that way - the "locked heading" bots that faced one way and walked sideways (turntest, 2026-10-23: at 0, turn -1
// moved none of the stuck soldiers, +1 freed all of them). So a turn that would cross 0 upwards goes the long way round.
static float turn_input(float yaw, float want, float gain)
{
    float err = wrap_pi(want - yaw);
    if (err > 0 && yaw <= 0.001f && yaw + err > 0) err -= 6.2831853f;
    return fmaxf(-1, fminf(1, -err * gain));
}

// A player's soldier, or NULL when it has none - or when it is down. Hardline keeps a downed soldier (waiting for a
// revive) in the world: before this, bots kept fighting bodies, walked right up to them and ignored live enemies, and
// the bodies themselves were the "locked heading" bots (they take no input). Down = health 0, or the engine's own
// "takes input" test says no (that test is switched off if it ever says no for most soldiers: see combat_frame).
static void *bot_soldier_raw(void *player) { return player ? FIELD(player, OFF_PLAYER_SOLDIER, void *) : NULL; }
static float soldier_health(void *soldier);
static int g_downTestOk = 1;
static int soldier_up(void *s)
{
    if (soldier_health(s) == 0) return 0;
    return !g_downTestOk || soldier_takes_input(s);
}
static void *bot_soldier(void *player) { void *s = bot_soldier_raw(player); return s && soldier_up(s) ? s : NULL; }
static const float *soldier_pos(void *soldier) { return (const float *)((char *)soldier + OFF_SOLDIER_POSITION); }
// Heading from the rotation matrix (its 0x550 row points opposite the walking direction). The float at
// OFF_SOLDIER_YAW matched on the first bot tested but reads 0 on others.
static float soldier_yaw(void *soldier)
{
    const float *r = (const float *)((char *)soldier + OFF_SOLDIER_ROT_FWD);
    if (r[0] != 0 || r[2] != 0) return atan2f(-r[0], -r[2]);
    return FIELD(soldier, OFF_SOLDIER_YAW, float);   // same convention; both read 0 on some soldiers
}

// ---- level key, nav grid and learned file ----
// Per-map data files, shared by every mode of a map (the tester 2026-10-25: "why aren't routes shared across modes? Some
// routes can help go from base to flag"). The level key is "<map>_<Mode>" (xp4_snowcrash_CaptureTheFlag0); the map part
// names the file. The first time a map-wide file is wanted, the biggest per-mode file of that map is copied in.
static void map_key(char *out, size_t n)
{
    snprintf(out, n, "%s", g_levelKey);
    char *u = strrchr(out, '_');
    if (u && u > out && u[1] && isdigit((unsigned char)u[strlen(u) - 1])) *u = 0;   // drop "_TurfWarLarge0" etc.
}
static void map_path(char *out, size_t n, const char *dir, const char *suffix)
{
    char key[64]; map_key(key, sizeof key);
    CreateDirectoryA(dir, NULL);
    snprintf(out, n, "%s\\%s%s", dir, key, suffix);
    if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return;
    char pat[200], best[200] = ""; ULONGLONG bestSize = 0;
    snprintf(pat, sizeof pat, "%s\\%s_*%s", dir, key, suffix);
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        ULONGLONG sz = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        if (sz > bestSize) { bestSize = sz; snprintf(best, sizeof best, "%s\\%s", dir, fd.cFileName); }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (best[0] && CopyFileA(best, out, TRUE)) H->log("files: %s is now shared by every mode of the map (copied from %s)", out, best);
}

static void brain_paths(char *nav, size_t navSize, char *learn, size_t learnSize)
{
    CreateDirectoryA("Thugbot_nav", NULL);
    CreateDirectoryA("Thugbot_learned", NULL);
    if(strstr(g_levelKey,"_Heist0") || !strcmp(g_levelKey,"mp_bank_BloodMoney0"))
        snprintf(nav,navSize,"Thugbot_nav\\%s.objectives.nav",g_levelKey);
    else snprintf(nav,navSize,"Thugbot_nav\\%s.v8.nav",g_levelKey);
    // Only explicitly reviewed profiles take precedence over shared map learning.
    // The training workers live elsewhere and never write into this directory.
    if(g_levelKey[0] && strspn(g_levelKey,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")==strlen(g_levelKey)){
        int len=snprintf(learn,learnSize,"Thugbot_profiles\\%s.v2.learn",g_levelKey);
        if(len>0 && (size_t)len<learnSize && GetFileAttributesA(learn)!=INVALID_FILE_ATTRIBUTES)return;
    }
    map_path(learn, learnSize, "Thugbot_learned", ".v2.learn");   // v2: fresh - v1 learned downed bodies as stuck spots
}

static void learn_save(void)
{
    if (!g_learn || !g_learn->dirty || !g_levelKey[0]) return;
    char nav[160], path[160];
    brain_paths(nav, sizeof nav, path, sizeof path);
    size_t n = bl_text_size(g_learn);
    char *buf = malloc(n + 1);
    if (!buf) return;
    n = bl_write(g_learn, buf, n + 1);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(buf, 1, n, f); fclose(f); bl_mark_saved(g_learn); }
    free(buf);
    H->log("learn: saved %s (%d stuck spot(s), %d heat cell(s))", path, g_learn->nSpots, g_learn->nHeat);
}

#include "motion_memory.inc"

static void service_reset(void);
static const char *botOutcome[MAX_BOTS];
static ULONGLONG botOutcomeAt[MAX_BOTS];

static void bot_outcome(int i, const char *message, ULONGLONG now)
{
    botOutcome[i] = message;
    botOutcomeAt[i] = now;
    if (H->bots[i]) H->log("outcome: %s - %s", (char *)H->bots[i] + OFF_PLAYER_NAME, (char *)message);
}
static ULONGLONG roundStarted;
static int teamChatEnabled=1,botBanter=1;
static struct {ULONGLONG at; char text[144];} teamRadio[3];
static ULONGLONG radioSpeakerAfter[MAX_BOTS],radioTacticalAfter[3];
static int radio_line(Bot *b,const char *message)
{
    int team=FIELD(b->player,OFF_PLAYER_TEAM,int);
    ULONGLONG now=now_ms();
    int speaker=(int)(b-g_bot);
    if(!teamChatEnabled || team<1 || team>2 || speaker<0 || speaker>=MAX_BOTS ||
       now<radioSpeakerAfter[speaker] || now-teamRadio[team].at<7000)return 0;
    radioSpeakerAfter[speaker]=now+22000;
    snprintf(teamRadio[team].text,sizeof teamRadio[team].text,"%.40s: %s",(char*)b->player+OFF_PLAYER_NAME,message);
    teamRadio[team].at=now;
    return 1;
}
static void brain_level_reset(void)
{
    memset(radioSpeakerAfter,0,sizeof radioSpeakerAfter);memset(radioTacticalAfter,0,sizeof radioTacticalAfter);
    memset((void *)botOutcome,0,sizeof botOutcome);memset(botOutcomeAt,0,sizeof botOutcomeAt);
    service_reset();roundStarted=now_ms();memset(teamRadio,0,sizeof teamRadio);
    learn_save();
    if (g_nav) { nav_cancel_paths(); nav_free(g_nav); g_nav = NULL; }
    g_navBuilding = 0;
    g_learnBlocked = 0;
    if (g_learn) { bl_free(g_learn); free(g_learn); g_learn = NULL; }
    memset(g_bot, 0, sizeof g_bot);
    airlift_reset();
    combat_level_reset();   // [combat.inc hook]
    routes_level_reset();
    lifts_level_reset();
    vehicles_level_reset();
    help_reset();
    nav_clear_links();   // (extra links point into the old grid)
    g_breachLoaded = 0; g_breachN = 0;
    door_index_reset();
    survey_level_reset();
    jumps_level_reset();
    camp_level_reset();
    ctf_level_reset();
    rescue_level_reset();bank_reset();jobs_reset();
}

#include "playarea.inc"
static void learn_open(void)
{
    if (g_learn || !g_levelKey[0]) return;
    g_learn = calloc(1, sizeof *g_learn);
    if (!g_learn) return;
    bl_init(g_learn, g_levelKey);
    char nav[160], path[160];
    brain_paths(nav, sizeof nav, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        char *buf = malloc(n + 1);
        if (buf && fread(buf, 1, n, f) == (size_t)n) { buf[n] = 0; H->log("learn: %s - %d record(s)", path, bl_load_text(g_learn, buf, n)); }
        free(buf);
        fclose(f);
        bl_fade(g_learn);
        {   // routes that leave the play area (a bot once wandered or fell out, a tester drove out)
            int drop = 0;
            for (int r = 0; r < g_learn->nRoutes; r++) if (!playarea_route_ok((const float (*)[3])g_learn->routes[r].pts, g_learn->routes[r].n)) drop++;
            if (playarea_may_drop(drop, g_learn->nRoutes, "learned route(s)", path)) {
                for (int r = g_learn->nRoutes - 1; r >= 0; r--) if (!playarea_route_ok((const float (*)[3])g_learn->routes[r].pts, g_learn->routes[r].n)) bl_delete(g_learn, 'r', r);
                g_learn->dirty = 1;
            }
        }
    }
    g_learnSavedAt = now_ms();
}

// Learned spots nobody gets through: block the grid links into them for this level.
static void learn_block_bad(void)
{
    if (!g_learn || !g_nav || g_learnBlocked) return;
    for (int i = 0; i < g_learn->nSpots; i++) {
        BLSpot *s = &g_learn->spots[i];
        if (s->kind != BL_FOOT || !bl_spot_bad(s)) continue;
        float tx = s->p[0] + s->h[0] * 4, tz = s->p[2] + s->h[1] * 4;
        g_learnBlocked += nav_block_towards(g_nav, s->p[0], s->p[1], s->p[2], tx, tz);
    }
    H->log("learn: %d grid link(s) blocked at learned bad spots", g_learnBlocked);
    if (!g_learnBlocked) g_learnBlocked = -1;   // done, nothing to block
}

static void nav_start(void)
{
    g_stairPass = 0;   // a new or loaded grid gets the staircase re-check
    if (g_nav || !g_levelKey[0]) return;
    float probe[3] = { 0, 0, 0 };
    if (!ray_cast(probe, probe, NULL, NULL) && !g_rayCaster) return;   // no physics world yet: a grid now would be empty
    char path[160], learn[160];
    brain_paths(path, sizeof path, learn, sizeof learn);
    // The Block's narrow landings disappear between two-metre samples.
    const float spacing = (!strncmp(g_levelKey,"mp_bloodout_",12) ||
        !strcmp(g_levelKey,"mp_eastside_Hostage0") || !strcmp(g_levelKey,"mp_bank_Hostage0") ||
        !strcmp(g_levelKey,"mp_hills_Hostage0") || !strcmp(g_levelKey,"xp3_traindodge_Hostage0") ||
        !strcmp(g_levelKey,"mp_desert05_Hostage0")) ? 1.0f : 2.0f;
    g_nav = nav_load(path);
    if(g_nav && g_nav->cell>spacing+.01f){
        H->log("nav: rebuilding %s at %.1fm for narrow stairs",path,spacing);
        nav_free(g_nav);g_nav=NULL;
    }
    // A copied or renamed grid may describe an entirely different mode.
    if(g_nav && strncmp(g_nav->level,g_levelKey,sizeof g_nav->level-1)){
        H->log("nav: rebuilding %s, header belongs to %.31s",path,g_nav->level);
        nav_free(g_nav);g_nav=NULL;
    }
    playarea_load();
    for(int a=0;g_nav && a<g_paN;a++)for(int k=0;k<g_pa[a].n;k++){
        const float *v=g_pa[a].p[k];
        if(!isfinite(v[0]) || !isfinite(v[1]) || fabsf(v[0])>10000 || fabsf(v[1])>10000)continue;
        if(!nav_covers(g_nav,v[0],v[1],0)){
            H->log("nav: rebuilding %s to include the full mode boundary",path);
            nav_free(g_nav);g_nav=NULL;break;
        }
    }
    if (g_nav) { H->log("nav: loaded %s (%dx%d cells)", path, g_nav->w, g_nav->h); return; }
    // New level: cover the flags and everyone alive, plus a margin.
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
    int n = 0;
    for (int i = 0; i < g_cpCount; i++) {
        const float *p = (const float *)((char *)g_cps[i] + OFF_CP_POSITION);
        if (p[0] == 0 && p[2] == 0) continue;
        if (p[0] < lo[0]) lo[0] = p[0]; if (p[2] < lo[1]) lo[1] = p[2]; if (p[0] > hi[0]) hi[0] = p[0]; if (p[2] > hi[1]) hi[1] = p[2]; n++;
    }
    for (int i = 0; i < H->botCount; i++) {
        void *s = bot_soldier(H->bots[i]);
        if (!s) continue;
        const float *p = soldier_pos(s);
        if (p[0] < lo[0]) lo[0] = p[0]; if (p[2] < lo[1]) lo[1] = p[2]; if (p[0] > hi[0]) hi[0] = p[0]; if (p[2] > hi[1]) hi[1] = p[2]; n++;
    }
    // Include the mode boundary even before the teams have spread out.
    // A lone human on a zero-bot server can trigger the first build too.
    for(int a=0;a<g_paN;a++)for(int k=0;k<g_pa[a].n;k++){
        const float *v=g_pa[a].p[k];
        if(!isfinite(v[0]) || !isfinite(v[1]) || fabsf(v[0])>10000 || fabsf(v[1])>10000)continue;
        for(int d=0;d<2;d++){lo[d]=fminf(lo[d],v[d]);hi[d]=fmaxf(hi[d],v[d]);}
        n++;
    }
    for(int i=0;i<g_playerCount;i++){
        void *s=bot_soldier(g_players[i]);
        if(!s)continue;
        const float *p=soldier_pos(s);
        if(!p || !isfinite(p[0]) || !isfinite(p[2]))continue;
        for(int d=0;d<2;d++){lo[d]=fminf(lo[d],p[2*d]);hi[d]=fmaxf(hi[d],p[2*d]);}
        n++;
    }
    if (!n) return;
    const float margin = g_paN ? 48.0f : 150.0f;
    g_nav = nav_create(g_levelKey, lo[0] - margin, lo[1] - margin, hi[0] + margin, hi[1] + margin, spacing);
    g_navBuilding = g_nav != NULL;
    if (g_nav) H->log("nav: building %s, %dx%d cells (%.0f x %.0f m)", g_levelKey, g_nav->w, g_nav->h, g_nav->w * g_nav->cell, g_nav->h * g_nav->cell);
}

static int save_mode_grid(const NavGrid *grid, const char *path)
{
    char temp[MAX_PATH];
    snprintf(temp,sizeof temp,"%s.%lu.tmp",path,(unsigned long)GetCurrentProcessId());
    if(nav_save(grid,temp) && MoveFileExA(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return 1;
    DeleteFileA(temp);
    return 0;
}
static void nav_tick(void)
{
    if (!g_nav) { nav_start(); return; }
    if (g_navBuilding) {
        int phase = g_nav->phase;
        if (nav_build_step(g_nav, ray_cast, 4000, 4.0)) {   // (4000 rays / 4 ms a frame, was 12000 / 7: earlier prototype measured 30 ms slices - hitches while a grid builds, the tester 2026-11-12)
            g_navBuilding = 0;
            char path[160], learn[160];
            brain_paths(path, sizeof path, learn, sizeof learn);
            H->log("nav: built %s - %u rays in %.0f ms, %u vault link(s) -> %s", g_levelKey, g_nav->raysCast, g_nav->buildMs, nav_vault_links(), save_mode_grid(g_nav, path) ? "saved" : "SAVE FAILED");
            g_stairPass = 0;
        } else if (phase != g_nav->phase || H->frame % 600 == 0) {
            int cells = g_nav->w * g_nav->h;
            H->log("nav: phase %d %.0f%% (%u rays)", g_nav->phase, 100.0 * g_nav->cursor / (g_nav->phase ? cells * 4.0 : cells), g_nav->raysCast);
        }
        return;
    }
    // AltBotMod's staircase re-check (real stairs show intermediate heights, a wall face does not), a few thousand rays
    // a frame until done - once per grid.
    if (g_stairPass == 0) {
        int removed = 0;
        if (nav_fix_stairs_step(g_nav, ray_cast, 3000, &removed)) {
            g_stairPass = 1;
            H->log("nav: stairs checked - %d false staircase link(s) dropped, %d added, %d handrail top(s) made unwalkable",
                   removed, nav_stairs_added(), nav_rails_removed());
        }
        return;
    }
    // Grow the grid only for a human on foot outside it, two looks running (earlier prototype: a bot off at the map edge grew it and every
    // bot lost its route each time). Routes are world points: kept while the bigger grid is built.
    if (H->frame % 300 == 0) {
        float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }; int out = 0;
        static int outLooks;
        for (int j = 0; j < g_playerCount; j++) {
            void *s = bot_soldier(g_players[j]);
            if (!s || player_vehicle(g_players[j], NULL) || is_bot_player(g_players[j])) continue;
            const float *p = soldier_pos(s);
            if (nav_covers(g_nav, p[0], p[2], 20)) continue;
            out++;
            lo[0] = fminf(lo[0], p[0]); lo[1] = fminf(lo[1], p[2]); hi[0] = fmaxf(hi[0], p[0]); hi[1] = fmaxf(hi[1], p[2]);
        }
        outLooks = out ? outLooks + 1 : 0;
        if (out && outLooks >= 2) {
            outLooks = 0;
            float gx1 = g_nav->x0 + (g_nav->w - 1) * g_nav->cell, gz1 = g_nav->z0 + (g_nav->h - 1) * g_nav->cell;
            NavGrid *ng = nav_expand_bounds(g_nav, fminf(g_nav->x0, lo[0] - 80), fminf(g_nav->z0, lo[1] - 80), fmaxf(gx1, hi[0] + 80), fmaxf(gz1, hi[1] + 80));
            if (ng) {
                H->log("nav: %d player(s) outside the grid - growing it from %dx%d to %dx%d cells", out, g_nav->w, g_nav->h, ng->w, ng->h);
                nav_cancel_paths(); nav_free(g_nav); g_nav = ng; g_navBuilding = 1;
                return;
            }
        }
    }
    learn_block_bad();
    nav_unblock_expired(g_nav, InterlockedExchange(&g_unblockAll, 0) ? 1 : 0);
    // The planner runs in slices each frame. With 60 bots it took 4 ms of every 16.7 ms frame (perf, 2026-10-23) and the
    // server had no time left: 1.5 ms (2.5 when the queue is long) above 40 bots.
    // (2026-10-26: 63 bots kept 14 requests queued and bots stood "waiting for a route" - more time when the queue is long)
    nav_process_paths(H->botCount > 40 ? (nav_pending_paths() > 12 ? 6.0 : nav_pending_paths() > 4 ? 4.0 : 2.5) : (nav_pending_paths() > 4 ? 6.0 : 4.0));
}


// ---- targets ----
static int flag_takeable(int f)
{
    const float *p = (const float *)((char *)g_cps[f] + OFF_CP_POSITION);
    return p[0] != 0 || p[2] != 0;
}

static int conquest_flags(void)
{
    int n = 0;
    for (int f = 0; f < g_cpCount; f++) n += flag_takeable(f);
    return n;
}

static int tdm_mode(void)
{
    const char *mode=strrchr(g_levelKey,'_');
    return mode && !_stricmp(mode+1,"TeamDeathMatch0");
}

static void choose_target(int i, Bot *b, int team, const float *pos)
{
    if (objective_target(i, b, team, pos)) return;   // [combat.inc hook] roles, cover and chase (objectives.inc)
    ULONGLONG t = now_ms();
    if (conquest_flags()) {
        // The nearest flag not ours; jitter (0..60 m per bot and flag) spreads the team. All ours: a random one.
        int best = -1; float bestScore = 1e9f;
        for (int f = 0; f < g_cpCount; f++) {
            if (!flag_takeable(f) || FIELD(g_cps[f], OFF_CP_OWNER_TEAM, int) == team) continue;
            const float *p = (const float *)((char *)g_cps[f] + OFF_CP_POSITION);
            float score = dist2d(pos, p) + (float)((b->seed * 2654435761u + f * 40503u) % 60);
            if (score < bestScore) { bestScore = score; best = f; }
        }
        if (best < 0) {
            int k = (int)((b->seed + t / 30000) % (unsigned)conquest_flags());
            for (int f = 0; f < g_cpCount; f++) if (flag_takeable(f) && k-- == 0) { best = f; break; }
        }
        if (best >= 0) {
            const float *p = (const float *)((char *)g_cps[best] + OFF_CP_POSITION);
            float d = dist2d(pos, p);
            if (best == b->targetFlag && d < 8) {
                // On the flag: mill around inside it (a new spot within 6 m every few seconds) until it is ours.
                if (t > b->millAt) {
                    float a = (float)((b->seed + (unsigned)t) % 628) / 100.0f, r = 2.0f + (float)((b->seed ^ (unsigned)t) % 40) / 10.0f;
                    b->target[0] = p[0] + r * sinf(a); b->target[1] = p[1]; b->target[2] = p[2] + r * cosf(a);
                    b->millAt = t + 3000 + (b->seed % 2000);
                    b->npts = 0;
                }
                return;
            }
            if (best != b->targetFlag) b->npts = 0;
            b->targetFlag = best;
            memcpy(b->target, p, sizeof b->target);
            return;
        }
    }
    // TDM (or no flags): the nearest enemy bot.
    b->targetFlag = -1;
    float bestD = 1e9f;
    for (int j = 0; j < H->botCount; j++) {
        if (j == i || FIELD(H->bots[j], OFF_PLAYER_TEAM, int) == team) continue;
        void *s = bot_soldier(H->bots[j]);
        if (!s) continue;
        float d = dist2d(pos, soldier_pos(s));
        if (d < bestD) { bestD = d; memcpy(b->target, soldier_pos(s), sizeof b->target); }
    }
}

// ---- combat: face the nearest enemy in sight (60 m, chest-to-chest ray) and fire ----
static void engage(int i, Bot *b, void *soldier, int team)
{
    (void)i;
    b->action = g_testAction;
    b->enemy = NULL;
    const float *p = soldier_pos(soldier);
    float best = 60;
    void *pick = NULL;
    for (int j = 0; j < g_playerCount; j++) {
        void *pl = g_players[j];
        int t = FIELD(pl, OFF_PLAYER_TEAM, int);
        void *s = bot_soldier(pl);
        if (!s || s == soldier || !t || t == team) continue;
        float d = dist2d(p, soldier_pos(s));
        if (d >= best) continue;
        g_seenInRange++;
        const float *q = soldier_pos(s);
        float a[3] = { p[0], p[1] + 1.4f, p[2] }, e[3] = { q[0], q[1] + 1.2f, q[2] }, hit[3];
        // Line of sight: the ray ignores characters, so any hit short of the enemy is a wall in the way.
        if (ray_cast(a, e, hit, NULL) && dist2d(a, hit) < d - 0.8f) { g_seenBlocked++; continue; }
        best = d; pick = s;
    }
    if (!pick) return;
    b->enemy = pick;
    const float *q = soldier_pos(pick);
    float want = atan2f(q[0] - p[0], q[2] - p[2]), err = wrap_pi(want - soldier_yaw(soldier));
    b->turn = turn_input(soldier_yaw(soldier), want, 3.0f);
    if (best < 25) b->fwd = 0.3f;        // close: slow down and shoot
    // Fire in bursts when roughly on target (pulsed: semi-automatic weapons need the trigger released between shots).
    if (fabsf(err) < 0.12f && ((H->frame / 3) & 1)) b->buttons |= BTN_FIRE;
}

// ---- doors and glass ----
#define MAX_BREACH 4096
// 'o' opens with E, 'b' breaks (knife / shots), 'n' stays shut (two failed tries), '?' failed once (not saved)
typedef struct Breach { float p[3]; char kind; unsigned char fails; ULONGLONG openedAt; } Breach;   // openedAt: run time, not saved
static Breach g_breach[MAX_BREACH];
static int g_breachN, g_breachLoaded;
static unsigned g_breachTried, g_breachOpened, g_breachBroken;
static unsigned char g_lastHitAtPanel[0x20];   // the panel ray's hit record past position / normal

static void breach_path(char *out, size_t n) { map_path(out, n, "Thugbot_learned", ".breach"); }
static int breach_find(const float *p, float r)
{
    int best = -1; float bd = r * r;
    for (int k = 0; k < g_breachN; k++) {
        float dx = g_breach[k].p[0] - p[0], dy = g_breach[k].p[1] - p[1], dz = g_breach[k].p[2] - p[2], d = dx * dx + dy * dy + dz * dz;
        if (d < bd) { bd = d; best = k; }
    }
    return best;
}
static void breach_load(void)
{
    if (g_breachLoaded || !g_levelKey[0]) return;
    g_breachLoaded = 1;
    g_breachN = 0;
    char path[160], line[96];
    breach_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f) && g_breachN < MAX_BREACH) {
        Breach *e = &g_breach[g_breachN];
        if (sscanf(line, " %c %f %f %f", &e->kind, &e->p[0], &e->p[1], &e->p[2]) == 4) g_breachN++;
    }
    fclose(f);
    H->log("breach: %s - %d learned door / pane spot(s)", path, g_breachN);
}
// Takes the knifeable-panel crossings (fences[] even bits) out of the grid within 2.5 m of p, both sides. The builder
// takes any thin body (30 cm or less) for a pane / fence - on Code Blue that is every hospital wall (class 0x2819d40):
// routes went straight through walls and groups of bots stood pushing at them (the tester 2026-10-25: "groups of bots all get
// stuck behind walls or objects and don't try to find routes"). Spots written off ('n') and walls bots got stuck at
// are cut; the next plans go round. Not saved with the grid: re-applied from the learned 'n' spots on each load.
static unsigned g_fenceCuts;
static void routes_cut_near(const float *p);   // routes.inc
static unsigned g_fenceCuts;
// A low wall a soldier vaults (the tester, mp_hills 2026-10-26: "a lot of cops are stuck behind a vaultable wall... vaulting is
// still broken"): something within 1.5 m at knee height (0.6 m over the floor) in one of 8 directions, nothing at 1.8 m
// in that direction. p: a point at the obstacle (any height within 2 m of the floor next to it).
static int low_wall_at(const float *p)
{
    float fl[3], up[3] = { p[0], p[1] + 1.0f, p[2] }, dn[3] = { p[0], p[1] - 2.5f, p[2] };
    if (!ray_cast(up, dn, fl, NULL)) return 0;
    for (int d = 0; d < 8; d++) {
        float a = d * 0.785398f, dx = sinf(a) * 1.5f, dz = cosf(a) * 1.5f;
        float k0[3] = { fl[0] - dx, fl[1] + 0.6f, fl[2] - dz }, k1[3] = { fl[0] + dx, fl[1] + 0.6f, fl[2] + dz };
        float h0[3] = { fl[0] - dx, fl[1] + 1.8f, fl[2] - dz }, h1[3] = { fl[0] + dx, fl[1] + 1.8f, fl[2] + dz };
        if (ray_cast(k0, k1, NULL, NULL) && !ray_cast(h0, h1, NULL, NULL)) return 1;
    }
    return 0;
}

static unsigned door_edges(const NavGrid *g,int node);
static int fence_cut_at(const float *p, const char *why)
{
    NavGrid *g = g_nav;
    if (!g || g_navBuilding || !g->fences) return 0;
    int r = (int)(2.5f / g->cell) + 1, n = 0;
    for (int dz = -r; dz <= r; dz++)
        for (int dx = -r; dx <= r; dx++) {
            int cell = nav_cell_index(g, p[0] + dx * g->cell, p[2] + dz * g->cell);
            if (cell < 0) continue;
            for (int l = 0; l < NAV_LAYERS; l++) {
                int node = cell * NAV_LAYERS + l;
                if (!(g->flags[node] & NAV_WALKABLE) || fabsf(g->height[node] - p[1]) > 2.0f) continue;
                if (g->fences[node] & 0x55) {
                    unsigned cut=g->fences[node] & 0x55 & ~door_edges(g,node);
                    if(cut){g->fences[node]&=(unsigned char)~cut;n++;}
                }
            }
        }
    if (n) routes_cut_near(p);
    if (n) { g_fenceCuts += n; static unsigned logged; if (logged++ < 40) H->log("grid: %d panel crossing(s) cut at %.0f %.0f %.0f (%s)", n, p[0], p[1], p[2], why); }
    return n;
}
static void breach_learn(const float *p, char kind)
{
    int k = breach_find(p, 1.2f);
    if (k >= 0) {
        if (kind != 'n') g_breach[k].fails = 0;   // it opened / broke: start counting failures again
        if (g_breach[k].kind == kind) return;
        // Written off after a second failure - also a door that opened once before (the tester 2026-10-25: "there are doors that
        // cannot be opened, why are bots trying?" - a spot that ever opened used to be tried for ever; some doors are
        // locked for the round, some were "opened" by a player walking past a doorway next to them). Not within 10 min of
        // opening this run.
        if (kind == 'n') {
            if (++g_breach[k].fails < 2) return;
            if (g_breach[k].openedAt && now_ms() - g_breach[k].openedAt < 600000) return;
        }
        g_breach[k].kind = kind;
        if (kind == 'n') fence_cut_at(g_breach[k].p, "written off");
    } else if (g_breachN < MAX_BREACH) {
        k = g_breachN++;
        memcpy(g_breach[k].p, p, 12); g_breach[k].kind = kind == 'n' ? '?' : kind; g_breach[k].fails = kind == 'n';
        if (kind == 'n') return;
    } else return;
    char path[160];
    breach_path(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < g_breachN; i++) if (g_breach[i].kind != '?') fprintf(f, "%c %.2f %.2f %.2f\n", g_breach[i].kind, g_breach[i].p[0], g_breach[i].p[1], g_breach[i].p[2]);
    fclose(f);
}
// Something thin within `reach` along (fx, fz) at chest height from pos (a door, a pane), with room behind it: the back
// face within 30 cm (a wall is thicker), clear for a metre beyond, floor there near our level.
static int panel_dir(const float *pos, float fx, float fz, float reach, float *hitOut, float *fromOut)
{
    float a[3] = { pos[0], pos[1] + 1.2f, pos[2] }, b[3] = { pos[0] + fx * reach, pos[1] + 1.2f, pos[2] + fz * reach }, h[3], h2[3], g[3], nrm[3];
    if (!ray_cast(a, b, h, nrm)) return 0;
    // Facing us: an open door's leaf, hit edge-on or at a glancing angle beside the doorway, is not "shut".
    float facing = -(nrm[0] * fx + nrm[2] * fz) / fmaxf(0.01f, sqrtf(nrm[0] * nrm[0] + nrm[2] * nrm[2]));
    if (facing < 0.6f) return 0;
    // Shut across its width: 35 cm to either side is blocked at about the same distance too (a half-open door or a
    // gap beside the leaf: walk through instead of pressing E, which would close it).
    {
        float hitD = (h[0] - a[0]) * fx + (h[2] - a[2]) * fz;
        for (int side = -1; side <= 1; side += 2) {
            float ox = -fz * 0.35f * side, oz = fx * 0.35f * side, h3[3];
            float a2[3] = { a[0] + ox, a[1], a[2] + oz }, b2[3] = { b[0] + ox, b[1], b[2] + oz };
            if (!ray_cast(a2, b2, h3, NULL)) return 0;
            if (fabsf((h3[0] - a2[0]) * fx + (h3[2] - a2[2]) * fz - hitD) > 0.5f) return 0;
        }
    }
    if (!ray_cast(a, b, h, NULL)) return 0;   // (again: the side rays replaced the last hit record)
    memcpy(g_lastHitAtPanel, g_lastHit.rest, sizeof g_lastHitAtPanel);
    float back[3] = { h[0] + fx * 0.45f, h[1], h[2] + fz * 0.45f }, front[3] = { h[0] - fx * 0.05f, h[1], h[2] - fz * 0.05f };
    if (ray_cast(back, front, h2, NULL) && (h2[0] - h[0]) * fx + (h2[2] - h[2]) * fz > 0.30f) return 0;
    float beyond[3] = { back[0] + fx, back[1], back[2] + fz };
    if (ray_cast(back, beyond, NULL, NULL)) return 0;
    float down[3] = { back[0], pos[1] - 1.5f, back[2] };
    if (!ray_cast(back, down, g, NULL) || fabsf(g[1] - pos[1]) > 1.2f) return 0;
    memcpy(hitOut, h, 12); memcpy(fromOut, a, 12);
    return 1;
}

// For the nav builder: the ray that just hit met a thin panel (door, glass) - crossable at a price - unless that spot was
// learned to stay shut.
// Water: the sea's physics body class. Riptide 2026-10-23 ("groundprobe"): bots in the sea had the surface 0.2 - 0.7 m
// above their feet, on a body of class RVA 0x2808500. Learned again live (a submerged soldier's surface class) in case
// another map's water differs.
static uintptr_t g_waterVtRva = 0x2808500;
static int last_hit_is_water(void)
{
    uintptr_t body = *(uintptr_t *)g_lastHit.rest;
    return body && !IsBadReadPtr((void *)body, 8) && *(uintptr_t *)body == H->image + g_waterVtRva;
}
static void water_learn(void)
{
    static ULONGLONG at; static int k;
    ULONGLONG t = now_ms();
    if (t - at < 500 || !H->botCount) return;
    at = t;
    void *s = bot_soldier(H->bots[k++ % H->botCount]);
    if (!s) return;
    const float *p = soldier_pos(s);
    float a[3] = { p[0], p[1] + 2, p[2] }, b[3] = { p[0], p[1] - 1, p[2] }, h[3];
    if (!ray_cast(a, b, h, NULL) || h[1] - p[1] < 0.3f || h[1] - p[1] > 1.6f) return;   // something 0.3 - 1.6 m above its feet that the ray stops at: the surface it is under
    uintptr_t body = *(uintptr_t *)g_lastHit.rest, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body - H->image : 0;
    // Water is a wide flat sheet: the same class at the same height 2.5 m away on all four sides (a ceiling, a door,
    // a table or a stair a bot stood under passed the old test and was taken for water - doors became "swimming").
    for (int d = 0; d < 4 && vt; d++) {
        float a2[3] = { p[0] + (d == 0 ? 2.5f : d == 1 ? -2.5f : 0), h[1] + 1.0f, p[2] + (d == 2 ? 2.5f : d == 3 ? -2.5f : 0) }, b2[3] = { a2[0], h[1] - 0.5f, a2[2] }, h2[3];
        uintptr_t bd = ray_cast(a2, b2, h2, NULL) ? *(uintptr_t *)g_lastHit.rest : 0;
        if (!bd || IsBadReadPtr((void *)bd, 8) || *(uintptr_t *)bd - H->image != vt || fabsf(h2[1] - h[1]) > 0.08f) vt = 0;
    }
    if (vt && vt != g_waterVtRva && vt < 0x6000000) { H->log("water: a bot is under a surface of class %#llx - taking that for water", (unsigned long long)vt); g_waterVtRva = vt; }
}

static int nav_hit_class(void)
{
    if (last_hit_is_water()) return NAV_HIT_WATER;
    RayHit savedHit = g_lastHit;
    float from[3], to[3], h[3], h2[3];
    memcpy(from, g_lastFrom, 12); memcpy(to, g_lastTo, 12);
    memcpy(h, &g_lastHit.pos, 12);
    float dx = to[0] - from[0], dz = to[2] - from[2], l = sqrtf(dx * dx + dz * dz);
    int thin = 0; float thick = 1;
    if (l > 0.01f) {
        dx /= l; dz /= l;
        float back[3] = { h[0] + dx * 0.45f, h[1], h[2] + dz * 0.45f }, front[3] = { h[0] - dx * 0.05f, h[1], h[2] - dz * 0.05f };
        int backHit = ray_cast(back, front, h2, NULL);
        thick = backHit ? (h2[0] - h[0]) * dx + (h2[2] - h[2]) * dz : 0;
        thin = !backHit || thick <= 0.30f;
        if (thin) { int k = breach_find(h, 1.2f); if (k >= 0 && g_breach[k].kind == 'n') thin = 0; }
        // Only doors (classes that opened with E) and panels bots or players actually got through count as crossable.
        // Any thin body used to: Code Blue's hospital walls (0x2819d40, 10 - 30 cm) were all "panes", routes ran through
        // them and groups of bots walked into walls beside open doors (the tester 2026-10-25). Grids v7.
        if (thin) {
            uintptr_t body = *(uintptr_t *)savedHit.rest, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body - H->image : 0;
            int k = breach_find(h, 1.5f);
            // (glass - a pane under 8 cm - stays crossable whatever its class: Code Blue's club lounge (flag B) has glass
            // doors, and without them its floor was a 61-node pocket no route reached. Walls are 10 cm and more.)
            if (vt != 0x2808310 && vt != 0x2819780 && thick > 0.08f && !(k >= 0 && (g_breach[k].kind == 'o' || g_breach[k].kind == 'b'))) thin = 0;
        }
    }
    g_lastHit = savedHit; memcpy(g_lastFrom, from, 12); memcpy(g_lastTo, to, 12);
    return thin ? NAV_HIT_FENCE : 0;
}

// What kind of physics body a panel ray hit (the vtable of the body pointer in the hit record), and how breaching each
// kind has gone. A kind that is tried again and again and never opens or breaks is a wall, not a door: skipped.
#define MAX_PANEL_CLASSES 32
typedef struct PanelClass { uintptr_t vt; unsigned tries, opened, broken, failed; } PanelClass;
static PanelClass g_panelClass[MAX_PANEL_CLASSES];
static int g_panelClassN;
static int panel_class_of_last_hit(void)
{
    uintptr_t body = *(uintptr_t *)g_lastHitAtPanel, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body - H->image : 0;
    for (int k = 0; k < g_panelClassN; k++) if (g_panelClass[k].vt == vt) return k;
    if (g_panelClassN >= MAX_PANEL_CLASSES) return -1;
    memset(&g_panelClass[g_panelClassN], 0, sizeof g_panelClass[0]);
    g_panelClass[g_panelClassN].vt = vt;
    H->log("doors: new body kind vt %#llx", (unsigned long long)vt);
    return g_panelClassN++;
}
static int panel_class_hopeless(int k)
{
    if (k < 0) return 0;
    PanelClass *c = &g_panelClass[k];
    return c->tries >= 15 && c->opened + c->broken == 0;
}
static void doors_dump(void)
{
    H->log("doors: %d body kind(s) met by panel rays (vt = class of the physics body)", g_panelClassN);
    for (int k = 0; k < g_panelClassN; k++) {
        PanelClass *c = &g_panelClass[k];
        H->log("doors: vt %#llx - %u tries, %u opened with E, %u broken, %u stayed shut%s", (unsigned long long)c->vt, c->tries, c->opened,
               c->broken, c->failed, panel_class_hopeless(k) ? " - skipped now (never opens: a wall)" : c->opened > c->broken ? " - DOORS" : c->broken ? " - GLASS" : "");
    }
}

#include "survey.inc"

// A thin panel across the way to `aim`: start trying it (E, then the knife, then shots). Checked every 250 ms per bot.
static int indexed_panel(const float *hit);
static int breach_start(Bot *b, const float *pos, const float *aim, ULONGLONG t)
{
    if (t < b->brNext) return 0;
    // The vault switch also responds to a generic door interaction.
    // Leave it exclusively to the operator, even after the doors open.
    if((strstr(g_levelKey,"mp_bank") || !strcmp(g_levelKey,"xp25_bank_Heist0")) && fabsf(pos[1]-65.45f)<.75f &&
       hypotf(pos[0]-36.12f,pos[2]+11.12f)<2.15f)return 0;
    b->brNext = t + 250;
    float dx = aim[0] - pos[0], dz = aim[2] - pos[2], dl = sqrtf(dx * dx + dz * dz);
    if (dl < 0.5f) return 0;
    dx /= dl; dz /= dl;
    float h[3], a[3];
    float tip[3]={pos[0]+dx*1.85f,pos[1],pos[2]+dz*1.85f};
    if (nav_fixed_wall_blocks(pos,tip)) return 0;
    if (!panel_dir(pos, dx, dz, fminf(1.8f, dl + 0.5f), h, a)) return 0;
    if (indexed_panel(h)) return 0;
    int k = breach_find(h, 1.2f);
    if (k >= 0 && g_breach[k].kind == 'n') return 0;
    // Opened in the last 10 s (a door still swinging, or one whose open leaf the ray meets): pressing E would shut it.
    if (k >= 0 && g_breach[k].openedAt && t - g_breach[k].openedAt < 10000) { b->brNext = t + 1000; return 0; }
    int cls = panel_class_of_last_hit();
    if (panel_class_hopeless(cls) && !(k >= 0 && g_breach[k].kind != 'n')) return 0;   // that kind of body never opens
    b->brClass = cls;
    if (cls >= 0) g_panelClass[cls].tries++;
    // Someone else is already opening this door: wait for them (two E presses cancel each other out).
    for (int o = 0; o < MAX_BOTS; o++)
        if (&g_bot[o] != b && g_bot[o].brStage && dist2d(g_bot[o].brHit, h) < 1.5f && fabsf(g_bot[o].brHit[1] - h[1]) < 1.5f) { b->brNext = t + 600; return 0; }
    b->brStage = k >= 0 && g_breach[k].kind == 'b' ? 2 : 1;   // a known pane: straight to the knife (by body class it was wrong: "glass" classes are walls too)
    b->brShut = 1; b->brFacingAt = t;
    b->brAt = t;
    memcpy(b->brHit, h, 12); memcpy(b->brFrom, a, 12);
    b->brDir[0] = dx; b->brDir[1] = dz;
    if (g_breachTried++ < 40) {   // with what the ray met (the hit record past the normal: body, material - being mapped)
        unsigned *r = (unsigned *)g_lastHitAtPanel;
        uintptr_t body = *(uintptr_t *)r, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body : 0;
        H->log("breach: %s tries %s at %.1f %.1f %.1f - body %p vt %#llx rest %08x %08x %08x %08x %08x %08x", (char *)b->player + OFF_PLAYER_NAME,
               b->brStage == 1 ? "E" : "the knife", h[0], h[1], h[2], (void *)body, (unsigned long long)(vt ? vt - H->image : 0), r[2], r[3], r[4], r[5], r[6], r[7]);
    }
    return 1;
}

static int foot_connector(const float *a,const float *b);
static int breach_is_clear(const Bot *b)
{
    float a[3]={b->brHit[0]-b->brDir[0]*0.7f,b->brFrom[1]-1.2f,b->brHit[2]-b->brDir[1]*0.7f};
    float e[3]={b->brHit[0]+b->brDir[0]*0.75f,a[1],b->brHit[2]+b->brDir[1]*0.75f};
    return foot_connector(a,e);
}
static void breach_tick(Bot *b, void *soldier, ULONGLONG t)
{
    static const ULONGLONG kStageMs[4] = { 0, 2600, 1600, 900 };
    float want = atan2f(b->brDir[0], b->brDir[1]);
    // Still shut after two presses: some doors open from a keypad on the wall beside them - face 35 degrees to one
    // side, press E, then the other side (1.1 - 2.5 s into the E stage).
    if (b->brFacingAt) {
        if (fabsf(wrap_pi(want-soldier_yaw(soldier))) > 0.42f && t-b->brFacingAt < 1400) {
            b->fwd = b->strafe = 0; b->turn = turn_input(soldier_yaw(soldier),want,3);
            b->buttons |= BTN_USE_RELEASE; b->brAt = t; return;
        }
        b->brFacingAt = 0; b->brAt = t;
    }
    ULONGLONG el0 = t - b->brAt;
    if (b->brStage == 1 && b->brShut && el0 >= 1100) want += el0 < 1800 ? 0.6f : -0.6f;
    b->turn = turn_input(soldier_yaw(soldier), want, 3.0f);
    b->fwd = b->brStage == 1 ? 0.25f : 0;   // lean on a door (some swing open when pushed)
    b->strafe = 0;
    b->pitch = 0;
    unsigned phase = (unsigned)((t - b->brAt) / 120);
    // E: one press (held 250 ms); a second one after 800 ms only if the door is still shut. Tapping on (as before) shut
    // the door again as soon as it had opened.
    ULONGLONG el = t - b->brAt;
    if (b->brStage == 1 && (el < 250 || (b->brShut && ((el >= 800 && el < 1050) || (el >= 1450 && el < 1700) || (el >= 2150 && el < 2400))))) b->buttons |= BTN_INTERACT;
    else if (b->brStage == 1) b->buttons |= BTN_USE_RELEASE;
    if (b->brStage == 1 && el >= 300) {   // open yet? stop at once
        b->brShut = !breach_is_clear(b);
        if (!b->brShut) el = kStageMs[1];   // go straight to the result below
    }
    if (b->brStage == 1 && el >= kStageMs[1]) b->brAt = t - kStageMs[1];
    if (b->brStage == 2 && (phase % 4) == 0) b->buttons |= BTN_MELEE;
    if (b->brStage == 3 && (phase & 1)) b->buttons |= BTN_FIRE;
    if (t - b->brAt < kStageMs[b->brStage]) return;
    if (breach_is_clear(b)) {
        breach_learn(b->brHit, b->brStage == 1 ? 'o' : 'b');
        { int k = breach_find(b->brHit, 1.2f); if (k >= 0) g_breach[k].openedAt = t; }
        if (b->brStage == 1) g_breachOpened++; else g_breachBroken++;
        if (b->brClass >= 0) { if (b->brStage == 1) g_panelClass[b->brClass].opened++; else g_panelClass[b->brClass].broken++; }
        H->log("breach: %s got through (%s) - body vt %#llx", (char *)b->player + OFF_PLAYER_NAME, b->brStage == 1 ? "door opened" : b->brStage == 2 ? "knifed" : "shot",
               (unsigned long long)(b->brClass >= 0 ? g_panelClass[b->brClass].vt : 0));
        b->brStage = 0; b->brNext = t + 2000;
        return;
    }
    if (b->brStage < 3) { b->brStage++; b->brAt = b->brFacingAt = t; return; }
    if (b->brClass >= 0) g_panelClass[b->brClass].failed++;
    breach_learn(b->brHit, 'n');
    if (g_nav && !g_navBuilding) nav_block_towards(g_nav, b->brFrom[0], b->brFrom[1] - 1.2f, b->brFrom[2], b->brHit[0], b->brHit[2]);
    b->brStage = 0; b->openingUntil = 0; b->brNext = t + 1200; b->npts = 0; b->planAt = 0;
}

// [combat.inc hook]
static int bot_block_towards(float x, float y, float z, float tx, float tz);   // (below: not when stuck in a crowd)
#include "kits.inc"
static int foot_connector(const float *a, const float *b);
static void steer_towards(Bot *b, void *soldier, const float *to);
static int supply_flag_site(const float *pos);
#include "motion.h"
#include "combat.inc"
#include "tdm_hunt.inc"
#include "objectives.inc"
#include "movement.inc"
#include "camp.inc"
static int floor_continuous(const float *a, const float *b);
static int foot_connector(const float *a, const float *b)
{
    float distance = dist2d(a, b);
    if (distance < 0.15f) return fabsf(a[1] - b[1]) < 0.45f;
    if (distance > 40 || fabsf(a[1] - b[1]) > 1.0f + distance * 0.85f) return 0;
    return (nav_segment_clear(ray_cast, a, b) && floor_continuous(a, b)) || nav_stair_clear(ray_cast,a,b);
}
static void resume_drop(int i);
#include "door_index.inc"

// A slow uphill stride alone is insufficient evidence of a wall.
static int scrape_wall_ahead(const float *pos, float yaw)
{
    float eye[3] = {pos[0], pos[1] + 1.15f, pos[2]};
    for (int i = -1; i <= 1; i++) {
        float angle = yaw + i * 0.6f;
        float end[3] = {eye[0] + sinf(angle), eye[1], eye[2] + cosf(angle)}, normal[3];
        if (ray_cast(eye, end, NULL, normal) && fabsf(normal[1]) < 0.7f) return 1;
    }
    return 0;
}

static int walk_side(const float *p,float angle,float distance,float *q)
{
    float top[3]={p[0]+sinf(angle)*distance,p[1]+0.8f,p[2]+cosf(angle)*distance};
    float bottom[3]={top[0],p[1]-1,top[2]},normal[3];
    return ray_cast(top,bottom,q,normal) && normal[1]>0.65f && foot_connector(p,q);
}
// A nearby player can be backed against a solid corner. Probe the
// diagonal actually used by the strafe and reject occupied landings.
static int crowd_landing(void *self,const float *pos,float angle,float length,float *out)
{
    if(!walk_side(pos,angle,length,out) || fabsf(out[1]-pos[1])>.48f ||
       !playarea_inside(out[0],out[2],1))return 0;
    for(int j=0;j<g_playerCount;j++){
        void *s=bot_soldier(g_players[j]);
        if(!s || s==self)continue;
        const float *p=soldier_pos(s);
        if(p && fabsf(out[1]-p[1])<1.25f && dist2d(out,p)<.8f)return 0;
    }
    return 1;
}
static const float *foot_passing_room(int i,Bot *b,int team,const float *pos,const float *aim,ULONGLONG t)
{
    static struct {float p[3];ULONGLONG probe,until;int flag;} lanes[MAX_BOTS];
    if(t<lanes[i].until && lanes[i].flag==b->targetFlag && dist2d(pos,lanes[i].p)>1.2f &&
       dist2d(pos,lanes[i].p)<9 && !nav_fixed_wall_blocks(pos,lanes[i].p))return lanes[i].p;
    lanes[i].until=0;
    if(t<lanes[i].probe)return aim;
    lanes[i].probe=t+750+(i%7)*80;
    float ahead[3];memcpy(ahead,aim,12);
    for(int k=b->wp+1;k<b->npts && dist2d(pos,ahead)<5;k++)memcpy(ahead,b->path+3*k,12);
    float len=dist2d(pos,ahead);
    if(len<3 || fabsf(pos[1]-ahead[1])>3)return aim;
    float dx=(ahead[0]-pos[0])/len,dz=(ahead[2]-pos[2])/len;
    int count=0,obstructed=0;float left=0,right=0;
    for(int j=0;j<H->botCount;j++){
        Bot *o=&g_bot[j];if(i==j || !o->alive || !o->player || FIELD(o->player,OFF_PLAYER_TEAM,int)!=team)continue;
        const float *p=o->lastPos;if(o->inVehicle || fabsf(p[1]-pos[1])>2 || dist2d(pos,p)>9)continue;
        float x=p[0]-pos[0],z=p[2]-pos[2],along=x*dx+z*dz,side=x*dz-z*dx;
        count++;if(along>=-0.4f && along<7 && fabsf(side)<2.6f)obstructed=1;
        if(along>=-1){if(side>0)right++;else left++;}
        if(t<lanes[j].until){if((lanes[j].p[0]-pos[0])*dz-(lanes[j].p[2]-pos[2])*dx>0)right++;else left++;}
    }
    if(count<2 || !obstructed)return aim;
    int side=right==left?(i%2?1:-1):right<left?1:-1;
    float back[3],u=fminf(1,8/len);
    for(int k=0;k<3;k++)back[k]=pos[k]+u*(ahead[k]-pos[k]);
    for(int trial=0;trial<2;trial++,side=-side){
        float a=atan2f(dx,dz)+side*0.72f,q[3];
        if(!walk_side(pos,a,5.25f,q) || !foot_connector(q,back))continue;
        memcpy(lanes[i].p,q,12);lanes[i].flag=b->targetFlag;lanes[i].until=t+2000;
        return lanes[i].p;
    }
    return aim;
}

// Only commit to a sidestep if it connects back to the route. Sample
// ground and full body clearance on both legs, including the inside corner.
static int walk_bypass(const float *pos,const float *goal,float *via)
{
    float d=dist2d(pos,goal);
    if(d<.6f || d>10 || fabsf(pos[1]-goal[1])>1.1f)return 0;
    float yaw=atan2f(goal[0]-pos[0],goal[2]-pos[2]);
    float best=1e6f;
    for(int k=0;k<3;k++)for(int side=-1;side<=1;side+=2){
        float q[3],r=1.1f+.65f*k;
        if(!walk_side(pos,yaw+side*(k==1?1.48f:1.02f),r,q) ||
           fabsf(q[1]-pos[1])>.48f || !door_walk(q,goal))continue;
        float cost=r+dist2d(q,goal);
        if(cost<best){best=cost;memcpy(via,q,12);}
    }
    return best<1e6f;
}

// Project onto the outgoing segment in XZ and compare height at that position, not at the
// corner or its distant endpoint. A vertically stacked street must fail the height check.
static int passed_on_grade(const float *p, const float *a, const float *b, float width, float height,
                           float stride, float maxGrade, float *ahead)
{
    float dx=b[0]-a[0], dz=b[2]-a[2], length=hypotf(dx,dz);
    if (length<1 || fabsf(b[1]-a[1])>maxGrade*length) return 0;
    float x=p[0]-a[0], z=p[2]-a[2];
    float along=(x*dx+z*dz)/length;
    if (along<0.4f || along>=length || fabsf(x*dz-z*dx)>width*length ||
        fabsf(p[1]-(a[1]+(b[1]-a[1])*along/length))>height) return 0;
    float u=fminf(1,(along+stride)/length);
    for (int j=0;j<3;j++) ahead[j]=a[j]+u*(b[j]-a[j]);
    return 1;
}
// Find the usable part of a nearby wall by sampling along its face. A doorway needs both
// an accessible approach on this side and supported ground on the far side.
static const float *wall_opening(Bot *b, const float *p, const float *goal, ULONGLONG t)
{
    if (t>=b->openingUntil) b->openingUntil=0;
    if (t < b->openingUntil) {
        float remaining=dist2d(p,b->openingFar);
        int passed=0;
        // A sprint or teammate push can carry us past the far marker
        // between ticks. Do not turn back through an already cleared door.
        if(b->openingIn && remaining<2.5f && remaining>=.55f &&
           fabsf(p[1]-b->openingFar[1])<.8f){
            float dx=b->openingFar[0]-b->openingNear[0],dz=b->openingFar[2]-b->openingNear[2];
            float x=p[0]-b->openingFar[0],z=p[2]-b->openingFar[2];
            float cross=x*dz-z*dx;
            passed=x*dx+z*dz>0 && cross*cross<.81f*(dx*dx+dz*dz) && door_walk(p,b->openingFar);
        }
        if ((passed || remaining < (b->doorCross?0.55f:0.95f)) && fabsf(p[1]-b->openingFar[1]) < 1.1f) {
            H->log(b->doorCross?"door index: %s crossed at %.1f %.1f %.1f":"opening: %s crossed the passage at %.1f %.1f %.1f", (char *)b->player+OFF_PLAYER_NAME,
                   b->openingFar[0],b->openingFar[1],b->openingFar[2]);
            if(!b->doorCross && b->wp>=0 && b->wp<b->npts){
                // The temporary opening has taken us beyond the old
                // corner. Resume on the exit side, never across a wall.
                const float *step=b->path+3*b->wp;
                float dx=b->openingFar[0]-b->openingNear[0],dz=b->openingFar[2]-b->openingNear[2];
                if((step[0]-p[0])*dx+(step[2]-p[2])*dz<-.5f &&
                   fabsf(step[1]-p[1])<1 && dist2d(p,step)<6){
                    int advanced=0;
                    for(int j=b->wp+1;j<b->npts && j<=b->wp+4;j++){
                        const float *q=b->path+3*j;
                        if(fabsf(q[1]-p[1])>1 || dist2d(q,p)>10)break;
                        if((q[0]-p[0])*dx+(q[2]-p[2])*dz>=0 && foot_connector(p,q)){
                            b->wp=j;advanced=1;break;
                        }
                    }
                    if(!advanced){
                        int i=(int)(b-g_bot);resume_drop(i);nav_cancel_path(i);
                        b->fixedDetourUntil=t+5000;b->npts=b->wp=0;b->planAt=0;
                    }
                }
            }
            if(b->doorCross){
                int i=(int)(b-g_bot);
                b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);resume_drop(i);
            }
            b->openingUntil=0;b->doorCross=0; b->openingCheck=t+850; b->crossedUntil=t+8000;
            memcpy(b->crossedAt,p,12); return NULL;
        }
        if (dist2d(p,b->openingNear)<(b->doorCross?.38f:.8f) ||
            (b->doorCross && dist2d(p,b->openingFar)<1.55f && door_walk(p,b->openingFar))) b->openingIn=1;
        // A side opening may be a closed panel. Once aligned, release
        // the walking override so Use / breach can actually run.
        if(b->openingIn && !b->doorCross && !foot_connector(p,b->openingFar)){
            b->openingUntil=0;b->openingCheck=t+1200;b->doorCheck=0;
            return b->openingFar;
        }
        return b->openingIn ? b->openingFar : b->openingNear;
    }
    if (t<b->openingCheck || b->brStage || dist2d(p,goal)<1.1f || fabsf(goal[1]-p[1])>12) return NULL;
    b->openingCheck=t+550+(b->seed%180);
    float length=dist2d(p,goal), dx=(goal[0]-p[0])/length, dz=(goal[2]-p[2])/length;
    float reach=fminf(length,3.0f), eye[3]={p[0],p[1]+1.15f,p[2]}, end[3]={p[0]+dx*reach,eye[1],p[2]+dz*reach},hit[3],normal[3];
    if (!ray_cast(eye,end,hit,normal) || fabsf(normal[1])>0.35f) return NULL;
    uintptr_t body=*(uintptr_t *)g_lastHit.rest;
    uintptr_t cls=body && !IsBadReadPtr((void *)body,8) ? *(uintptr_t *)body-H->image : 0;
    if ((cls==0x2808310 || cls==0x2819780) && !nav_fixed_wall_blocks(p,goal)) return NULL; // a door directly in front already has an opener
    float flat=hypotf(normal[0],normal[2]);
    if (flat<0.6f) return NULL;
    dx=-normal[0]/flat; dz=-normal[2]/flat;
    int first=(goal[0]-hit[0])*(-dz)+(goal[2]-hit[2])*dx>0 ? 1 : -1;
    for (int k=0;k<8;k++) {
        float side=(k%2 ? -first : first)*(1.15f+1.0f*(k/2));
        float x=hit[0]-dz*side,z=hit[2]+dx*side;
        float approach[3]={x-dx*1.0f,p[1],z-dz*1.0f},exitPoint[3]={x+dx*1.4f,p[1],z+dz*1.4f};
        float top[3]={exitPoint[0],p[1]+0.95f,exitPoint[2]},bot[3]={exitPoint[0],p[1]-1.0f,exitPoint[2]};
        if (t<b->crossedUntil && fabsf(b->crossedAt[1]-p[1])<1.5f && dist2d(b->crossedAt,approach)<2.8f) continue;
        if (!foot_connector(p,approach) || !ray_cast(top,bot,exitPoint,NULL)) continue;
        if (!foot_connector(approach,exitPoint)) {
            float door[3],from[3];
            if (!panel_dir(approach,dx,dz,1.9f,door,from)) continue;
            int c=panel_class_of_last_hit(), spot=breach_find(door,1.2f);
            if ((spot>=0 && g_breach[spot].kind=='n') || (c<0 ||
                (g_panelClass[c].vt!=0x2808310 && g_panelClass[c].vt!=0x2819780 && !(spot>=0 && g_breach[spot].kind=='o')))) continue;
        }
        memcpy(b->openingNear,approach,12); memcpy(b->openingFar,exitPoint,12);
        b->openingIn=dist2d(p,approach)<0.8f; b->openingUntil=t+6500;
        return b->openingIn ? b->openingFar : b->openingNear;
    }
    return NULL;
}
#include "routes.inc"
#include "human_routes.inc"
#include "route_refine.inc"
static void bank_marker(int,int,int,const float*);
#include "support_slots.inc"
#include "ctf.inc"
static int ladder_supported(const float *p); // defined with the lift and ladder helpers below
// A rooftop runner can shoot a visible blocker straight ahead without
// acquiring a new movement objective, taking cover or turning around.
static void runner_fire(int i,Bot *b,void *life,int team)
{
    if(!g_set.combat || b->fwd<.45f || fabsf(b->turn)>.35f ||
       (b->buttons&(BTN_JUMP|BTN_INTERACT|BTN_MELEE|BTN_BAG_USE)) ||
       g_gear[i].kind!=GS_NONE)return;
    Fight *f=g_fight+i;
    float d=0;
    void *target=pick_enemy(i,f,life,team,&d);
    if(!target || d>24 || d<.4f)return;
    void *enemy=bot_soldier(target);
    if(!enemy)return;
    const float *p=soldier_pos(life),*q=soldier_pos(enemy);
    if(fabsf(wrap_pi(atan2f(q[0]-p[0],q[2]-p[2])-soldier_yaw(life)))>.30f)return;
    float ye,pe;
    aim_at(b,f,life,enemy,d,&ye,&pe);
    fire_control(b,f,d,ye,pe,0);
    if(b->buttons&BTN_FIRE)b->buttons&=~BTN_SPRINT;
}
#include "bank.inc"
// Single-file stair traffic. Keep the follower on the same line, and
// release a stalled queue after a short grace period. Never delay combat.
static int stair_queue(int i,Bot *b,int team,const float *p,const float *q,ULONGLONG t)
{
    float d=dist2d(p,q);
    if(d<.25f || d>5 || b->enemy || b->doorId || b->openingUntil ||
       b->brStage || t<g_mx[i].vaultUntil || g_fight[i].state!=CS_IDLE)return 0;
    float dx=(q[0]-p[0])/d,dz=(q[2]-p[2])/d;
    for(int j=0;j<H->botCount;j++){
        Bot *mate=g_bot+j;
        if(j==i || !mate->alive || !mate->player || mate->inVehicle ||
           FIELD(mate->player,OFF_PLAYER_TEAM,int)!=team)continue;
        float x=mate->lastPos[0]-p[0],z=mate->lastPos[2]-p[2];
        float along=x*dx+z*dz;
        if(along<.15f || along>1.8f || fabsf(x*dz-z*dx)>.78f ||
           fabsf(mate->lastPos[1]-p[1])>1.6f)continue;
        if(!b->queueSince || b->queueSince<=b->spawnAt)b->queueSince=t;
        if(t-b->queueSince>1050)return 0;
        b->fwd=b->strafe=0;b->buttons&=~BTN_SPRINT;
        b->why="spacing on stairs";return 1;
    }
    b->queueSince=0;return 0;
}
#include "rescue.inc"
#include "mode_jobs.inc"

static int lr_users(int r)
{
    int n = 0;
    for (int o = 0; o < H->botCount; o++) if (g_bot[o].alive && g_bot[o].lroute == r && g_bot[o].npts && g_bot[o].wp < g_bot[o].npts) n++;
    return n;
}

static void nav_rebuild(void)
{
    char path[160], learn[160];
    brain_paths(path, sizeof path, learn, sizeof learn);
    DeleteFileA(path);
    if (g_nav) { nav_cancel_paths(); nav_free(g_nav); g_nav = NULL; }
    g_navBuilding = 0; g_learnBlocked = 0;
    for (int i = 0; i < MAX_BOTS; i++) g_bot[i].npts = 0;
}

// ---- movement ----
// Floor all the way from a to b: a ray down every metre finds ground within 0.7 m of the straight line between their
// heights. Rays alone only see walls: shortcuts and centring used to step off the open side of stairs without rails.
static int floor_continuous(const float *a, const float *b)
{
    float d = dist2d(a, b);
    int steps = d<3.f ? (int)(d/.45f)+1 : (int)d+1;
    for (int k = 1; k < steps; k++) {
        float f = (float)k / steps, x = a[0] + (b[0] - a[0]) * f, z = a[2] + (b[2] - a[2]) * f, y = a[1] + (b[1] - a[1]) * f, h[3];
        float up[3] = { x, y + 1.0f, z }, dn[3] = { x, y - 1.2f, z };
        if (!ray_cast(up, dn, h, NULL) || fabsf(h[1] - y) > 0.7f) return 0;
    }
    return 1;
}

// Pull route points away from walls: chest-height rays in 8 directions (3 m); walls closer than that push the point
// away (both walls of a hallway push equally - it settles in the middle). The moved point must still have floor under
// it and a clear line from the point before and to the point after. Up to 1.2 m per point, from point `from` on.
static unsigned g_centered, g_centerRays;
static void center_path(float *pts, int n, int from)
{
    for (int k = from > 1 ? from : 1; k < n - 1; k++) {
        // Keep stair steps and landings on their original surfaces.
        if(fabsf(pts[3*k+1]-pts[3*k-2])>.45f ||
           fabsf(pts[3*k+1]-pts[3*k+4])>.45f)continue;
        float *p = &pts[k * 3], c[3] = { p[0], p[1] + 1.2f, p[2] }, push[2] = { 0, 0 };
        for (int d = 0; d < 8; d++) {
            float a = d * 0.785398f, dx = sinf(a), dz = cosf(a), e[3] = { c[0] + dx * 3, c[1], c[2] + dz * 3 }, h[3];
            g_centerRays++;
            if (!ray_cast(c, e, h, NULL)) continue;
            float dist = sqrtf((h[0] - c[0]) * (h[0] - c[0]) + (h[2] - c[2]) * (h[2] - c[2])), w = (3 - dist) / 3;
            push[0] -= dx * w; push[1] -= dz * w;
        }
        float len = sqrtf(push[0] * push[0] + push[1] * push[1]);
        if (len < 0.15f) continue;
        float move = fminf(1.2f, len * 1.1f), q[3] = { p[0] + push[0] / len * move, p[1], p[2] + push[1] / len * move };
        float up[3] = { q[0], p[1] + 1.5f, q[2] }, dn[3] = { q[0], p[1] - 1.5f, q[2] }, floor[3];
        if (!ray_cast(up, dn, floor, NULL) || fabsf(floor[1] - p[1]) > 0.6f) continue;
        q[1] = floor[1];
        const float *prev = &pts[(k - 1) * 3], *next = &pts[(k + 1) * 3];
        float a1[3] = { prev[0], prev[1] + 1.2f, prev[2] }, b1[3] = { q[0], q[1] + 1.2f, q[2] }, a2[3] = { next[0], next[1] + 1.2f, next[2] };
        float k1[3] = { prev[0], prev[1] + 0.6f, prev[2] }, k2[3] = { q[0], q[1] + 0.6f, q[2] }, k3[3] = { next[0], next[1] + 0.6f, next[2] };
        if (ray_cast(a1, b1, NULL, NULL) || ray_cast(b1, a2, NULL, NULL) || ray_cast(k1, k2, NULL, NULL) || ray_cast(k2, k3, NULL, NULL)) continue;
        if (!nav_segment_clear(ray_cast,prev,q) || !nav_segment_clear(ray_cast,q,next) ||
            !floor_continuous(prev,q) || !floor_continuous(q,next))continue;   // (not off the side of a stair or a ledge)
        memcpy(p, q, 12);
        g_centered++;
    }
}

// Targets the planner just found unreachable (A* went through every node it could reach): asking again within 30 s
// fails at once instead of tying up the shared planner for seconds.
#define MAX_DEAD_TARGETS 32
static struct { float p[3],from[3]; ULONGLONG until,round; int owner; } g_deadTargets[MAX_DEAD_TARGETS];
static int g_deadNext;
static unsigned g_deadSkips;
static int target_dead(const float *p)
{
    ULONGLONG t = now_ms();
    int first=-1;
    for(int k=0;k<MAX_DEAD_TARGETS;k++){
        if(g_deadTargets[k].round!=roundStarted || g_deadTargets[k].until<=t ||
           dist2d(g_deadTargets[k].p,p)>3 || fabsf(g_deadTargets[k].p[1]-p[1])>1.45f)continue;
        if(first<0){first=k;continue;}
        if(g_deadTargets[k].owner!=g_deadTargets[first].owner &&
           dist2d(g_deadTargets[k].from,g_deadTargets[first].from)>8)return 1;
    }
    return 0;
}
static void target_mark_dead(int owner,const float *from,const float *p)
{
    // A disconnected start or a planner deadline says nothing about
    // reachability from a different part of the map.
    int k=g_deadNext++%MAX_DEAD_TARGETS;
    memcpy(g_deadTargets[k].p,p,12);memcpy(g_deadTargets[k].from,from,12);
    g_deadTargets[k].owner=owner;g_deadTargets[k].round=roundStarted;
    g_deadTargets[k].until=now_ms()+10000;
}
static void target_mark_alive(const float *p)
{
    for (int k = 0; k < MAX_DEAD_TARGETS; k++) if (dist2d(g_deadTargets[k].p, p) < 6 && fabsf(g_deadTargets[k].p[1] - p[1]) < 4) g_deadTargets[k].until = 0;
}

// A bot stuck in a crowd is stuck on bodies, not on the map: blocking the grid there cut a whole flag area off (Hollywood
// Heights, 2026-10-24: 15 SWAT bots by their flag in a pocket the planner couldn't leave - "A* exhausted after 1 node").
// (someone in the way: within 2 m, in the 60 degrees ahead - bots side by side at a glass railing are still stuck on
// the railing)
static int crowded_at(const float *p, float dx, float dz)
{
    float len = sqrtf(dx * dx + dz * dz);
    if (len < 0.01f) return 0;
    for (int j = 0; j < g_playerCount; j++) {
        void *s = bot_soldier(g_players[j]);
        if (!s) continue;
        const float *q = soldier_pos(s);
        float ox = q[0] - p[0], oz = q[2] - p[2], od = sqrtf(ox * ox + oz * oz);
        if (od < 0.05f || od > 2.0f || fabsf(p[1] - q[1]) > 2) continue;
        if ((ox * dx + oz * dz) / (od * len) > 0.5f) return 1;
    }
    return 0;
}
static int bot_block_towards(float x, float y, float z, float tx, float tz)
{
    float p[3] = { x, y, z };
    if (!g_nav || g_navBuilding || crowded_at(p, tx - x, tz - z)) return 0;
    return nav_block_towards(g_nav, x, y, z, tx, tz);
}
static int g_planTrace;
// the tester 2026-10-26: "make sure bots are always assigned routes". While its own plan is still being searched (the shared
// planner queue: 63 bots), a bot with no route used to stand "waiting for a route" or walk straight at the target.
// Now it takes a known route meanwhile - a learned one to the target, a saved one, or a learned one that gets it closer -
// and asks again in 5 s (the planner's answer then replaces it).
int nav_find_path_sync(const NavGrid *g, NavRayFn ray, float sx, float sy, float sz, float tx, float ty, float tz, float *out, int maxPts);   // nav.c
static unsigned g_stopgaps;
static ULONGLONG g_planDeferAt[MAX_BOTS];   // last time this bot's plan was left waiting in the planner queue
static char g_stopgapRoute[MAX_BOTS];   // walking a stand-in route: the planner's answer may still replace it
static int share_foot_route(const Bot *b,const Bot *other,int slot)
{
    return other!=b && other->alive && !other->inVehicle && other->wp<other->npts &&
        other->player && other->player==H->bots[slot] && b->player &&
        FIELD(other->player,OFF_PLAYER_TEAM,int)==FIELD(b->player,OFF_PLAYER_TEAM,int) &&
        fabsf(other->target[1]-b->target[1])<=1.5f;
}
static int plan_stopgap(int i, Bot *b, const float *pos, ULONGLONG t)
{
    g_planDeferAt[i] = t;
    if (b->npts && b->wp < b->npts) return 0;   // still has one
    int n = 0, k = -1;
    g_lrSeed = b->seed; g_lrPick = -1;
    if (b->targetFlag >= 0 || b->objRoute) n = human_route_to_flag(pos, b->target, b->path, BRAIN_PATH_MAX);
    if (n) b->lroute = g_lrPick;
    if (!n && (b->targetFlag >= 0 || b->objRoute)) { g_routePickSeed = route_seed(i, b); n = routes_pick(pos, b->target, b->path, BRAIN_PATH_MAX, &k); }
    if (!n) n = human_route_pick(pos, b->target, b->path, BRAIN_PATH_MAX);
    if (!n && b->targetFlag>=0 && b->noRouteSince>b->spawnAt && t>b->noRouteSince+1000 &&
        !b->stuckRepeat && nav_pending_paths()>=3){
        // Reuse a fresh, completed mesh route under load. A checked
        // same-floor entry is required. Limit followers per source and
        // never circulate provisional paths from follower to follower.
        static struct {ULONGLONG at;int borrowers;} used[MAX_BOTS];
        int donor=-1,first=0;float best=1e9f;
        for(int o=0;o<H->botCount;o++){
            Bot *other=g_bot+o;
            if(!share_foot_route(b,other,o) || other->targetFlag!=b->targetFlag ||
               g_stopgapRoute[o] || other->wp<0 || other->wp+2>=other->npts ||
               t>other->planAt+18000 || other->stuckRepeat || other->enemy ||
               dist2d(other->target,b->target)>5)continue;
            const float *end=other->path+3*(other->npts-1);
            if(dist2d(end,b->target)>9 || fabsf(end[1]-b->target[1])>1.8f)continue;
            if(used[o].at!=other->planAt){used[o].at=other->planAt;used[o].borrowers=0;}
            if(used[o].borrowers>=2)continue;
            for(int k=other->wp;k<other->npts-1 && k<other->wp+5;k++){
                const float *p=other->path+3*k;
                float gap=dist2d(pos,p);
                if(gap>10 || fabsf(pos[1]-p[1])>1.15f || dist2d(p,b->target)>dist2d(pos,b->target)+2)continue;
                float value=gap+used[o].borrowers*3-.35f*(k-other->wp);
                if(value>=best || nav_fixed_wall_blocks(pos,p) || !foot_connector(pos,p))continue;
                best=value;donor=o;first=k;
            }
        }
        if(donor>=0){
            Bot *other=g_bot+donor;
            n=other->npts-first;
            memcpy(b->path,other->path+3*first,(size_t)n*12);
            b->lroute=-1;used[donor].borrowers++;
            bot_outcome(i,"Joined a checked team route",t);
        }
    }
    if (!n) {   // a teammate going to the same place with a route that passes within 25 m, reachable in a straight line
        int best = -1, bestK = 0; float bd = 25;
        for (int o = 0; o < H->botCount; o++) {
            Bot *ob = &g_bot[o];
            if (nav_approach_side() || !share_foot_route(b,ob,o) || ob->npts < 2 || dist2d(ob->target, b->target) > 8) continue;
            if (ob->route < 0 && ob->lroute < 0) continue;   // (only a teammate on a real route, 2026-11-15)
            for (int q = ob->wp > 0 ? ob->wp - 1 : 0; q < ob->npts; q++) {
                float d = dist2d(pos, &ob->path[q * 3]);
                if (d < bd && fabsf(ob->path[q * 3 + 1] - pos[1]) < 2.5f) { bd = d; best = o; bestK = q; }
            }
        }
        if (best >= 0 && foot_connector(pos, &g_bot[best].path[bestK * 3])) {
            n = g_bot[best].npts - bestK;
            memcpy(b->path, &g_bot[best].path[bestK * 3], (size_t)n * 12);
            k = g_bot[best].route; b->lroute = g_bot[best].lroute;
        }
    }
    if (!n && (b->targetFlag >= 0 || b->objRoute)) {
        // (earlier prototype) any learned route towards the target, however far off: joined in a straight line when that line is
        // clear, else the grid's way to its nearest point (60 m at most, one such search a frame, capped)
        static float tail[BRAIN_PATH_MAX * 3]; float join[3];
        int nt = human_route_far(pos, b->target, join, tail, BRAIN_PATH_MAX - 1);
        if (nt && foot_connector(pos, join)) {
            memcpy(b->path, pos, 12); memcpy(&b->path[3], tail, (size_t)nt * 12); n = nt + 1;
            b->lroute = g_lrPick;
        } else if (nt && dist2d(pos, join) < 60) {
            static unsigned gridFrame;
            if (gridFrame != H->frame) {
                gridFrame = H->frame;
                static float lead[BRAIN_PATH_MAX * 3];
                extern int g_syncMaxExpanded; g_syncMaxExpanded = 8000;
                int nl = nav_find_path_sync(g_nav, ray_cast, pos[0], pos[1], pos[2], join[0], join[1], join[2], lead, BRAIN_PATH_MAX / 2); g_syncMaxExpanded = 0;
                if (nl >= 2 && nl + nt <= BRAIN_PATH_MAX && foot_connector(&lead[3 * (nl - 1)], join)) {
                    memcpy(b->path, lead, (size_t)nl * 12); memcpy(&b->path[nl * 3], tail, (size_t)nt * 12); n = nl + nt;
                    b->lroute = g_lrPick;
                }
            }
        }
    }
    if (!n) return 0;
    b->npts = n; b->wp = 0; b->route = k; b->noRouteSince = 0;
    g_stopgapRoute[i] = 1;
    b->planAt = t - ((b->targetFlag >= 0 || b->objRoute) ? 15000 : 1000);   // (plan() looks again in 5 s)
    g_stopgaps++;
    return 1;
}

// (the tester 2026-11-15: "make sure bots will always stick to routes") the last known route (saved / learned, or a teammate's
// one) each bot was on for its flag. After anything that took it off (cover, a chase, an unstick, a wall scrape, a car it
// walked to, exploring, or the route's keep time running out) it goes back onto that same route at the nearest point
// ahead of where it left it (in plain view, its floor, 35 m), instead of picking a route again from scratch.
typedef struct Resume { float path[BRAIN_PATH_MAX * 3]; int npts, wp, route, lroute, flag; ULONGLONG planAt, at; } Resume;
static Resume g_resume[MAX_BOTS];
static unsigned g_resumed;
static void resume_drop(int i) { if (i >= 0 && i < MAX_BOTS) g_resume[i].npts = 0; }
static void resume_note(int i, Bot *b)   // after plan(), every frame: remember the known route it is on
{
    Resume *r = &g_resume[i];
    if (b->npts && b->wp >= b->npts && r->planAt == b->planAt) { r->npts = 0; return; }   // walked to its end: nothing to go back to
    if (!b->npts || b->wp >= b->npts || b->targetFlag < 0 || (b->route < 0 && b->lroute < 0)) return;
    if (r->planAt != b->planAt || r->npts != b->npts || r->flag != b->targetFlag) {
        memcpy(r->path, b->path, (size_t)b->npts * 12); r->npts = b->npts;
        r->route = b->route; r->lroute = b->lroute; r->flag = b->targetFlag; r->planAt = b->planAt;
    }
    r->wp = b->wp; r->at = now_ms();
}
static int resume_route(int i, Bot *b, const float *pos, ULONGLONG t)
{
    Resume *r = &g_resume[i];
    if (r->npts < 2 || b->targetFlag < 0 || r->flag != b->targetFlag || t - r->at > 180000 || b->stuckRepeat >= 2) return 0;
    if (r->route >= 0 && (r->route >= g_routeN || g_routes[r->route].fails >= 3)) { r->npts = 0; return 0; }   // (cut / given up since)
    if (r->lroute >= 0 && lr_blocked(r->lroute)) { r->npts = 0; return 0; }
    if (fabsf(r->path[(r->npts-1)*3+1]-b->target[1])>1.6f || dist2d(&r->path[(r->npts - 1) * 3], b->target) > 15) return 0;   // (not this target any more: a capture-area spot is within 12 m)
    int best = -1; float bd = 35;
    for (int k = r->wp > 0 ? r->wp - 1 : 0; k < r->npts - 1; k++) {
        const float *q = &r->path[k * 3]; float d = dist2d(pos, q);
        if (d < bd && fabsf(q[1] - pos[1]) < 2.5f) { bd = d; best = k; }
    }
    if (best < 0) return 0;
    if (best + 1 < r->npts - 1 && fabsf(r->path[(best + 1) * 3 + 1] - pos[1]) < 2.5f && foot_connector(pos, &r->path[(best + 1) * 3])) best++;   // (the next one in view: on, not back)
    else if (!foot_connector(pos, &r->path[best * 3])) return 0;
    int n = r->npts - best;
    memcpy(b->path, &r->path[best * 3], (size_t)n * 12);
    b->npts = n; b->wp = 0; b->route = r->route; b->lroute = r->lroute; b->planAt = t; b->noRouteSince = 0;
    r->planAt = t; r->npts = n; memcpy(r->path, b->path, (size_t)n * 12); r->wp = 0; r->at = t;
    nav_cancel_path(i);
    g_resumed++;
    { static unsigned rl; if (rl++ < 80) H->log("route: %s back on its route (%s %d) %.0f m away, %d points to go (%u so far)", (char *)b->player + OFF_PLAYER_NAME, b->route >= 0 ? "saved" : "learned", b->route >= 0 ? b->route : b->lroute, bd, n, g_resumed); }
    return 1;
}

// Test a stalled segment at two heights. A short detour penalty can expire
// if a destructible wall opens. Do not delete recorded routes or alter vehicle paths.
static int stalled_wall(int i, Bot *b, const float *p, const float *q, ULONGLONG t)
{
    if (!g_nav || g_navBuilding || b->doorId || b->openingUntil || b->brStage ||
        b->takingAt || b->doorCross || t < g_mx[i].vaultUntil || b->enemy ||
        (b->buttons & BTN_INTERACT)) return 0;
    float gap=dist2d(p,q);
    if(gap<.4f || gap>9 || fabsf(p[1]-q[1])>4.1f) return 0;
    float scale=fminf(1,3.6f/gap);
    float from[]={p[0],p[1]+1.1f,p[2]};
    float to[]={p[0]+scale*(q[0]-p[0]),from[1],p[2]+scale*(q[2]-p[2])},hit[3],normal[3];
    if(!ray_cast(from,to,hit,normal) || fabsf(normal[1])>.32f || vehicle_near(hit,3))return 0;
    // A single chest-height blocker can be a beam. Allow the
    // replan even when the head-height ray passes over it.
    int k=breach_find(hit,1.2f);
    if(k>=0 && g_breach[k].kind=='o')return 0;
    // Try the existing pane interaction before marking a stalled route blocked.
    if(dist2d(p,hit)<1.8f && breach_start(b,p,q,t))return 1;
    for(int j=0;j<g_playerCount;j++){
        void *s=bot_soldier(g_players[j]);
        if(!s || g_players[j]==b->player)continue;
        const float *a=soldier_pos(s);
        if(a && fabsf(a[1]-p[1])<1.6f && dist2d(a,hit)<.55f)return 0;
    }
    // Penalize the obstructed waypoint and the obstacle itself so
    // nearby candidate paths can pass around either side.
    float obstacle[]={hit[0],p[1],hit[2]};
    // Replanning on the same side of the same obstacle often snaps back
    // to the same grid cell. Move to a clear, grounded start before retrying.
    if(b->contactAt>b->spawnAt && t-b->contactAt<5500 &&
       dist2d(obstacle,b->wallContact)<1.4f && fabsf(obstacle[1]-b->wallContact[1])<.7f){
        float away=atan2f(p[0]-hit[0],p[2]-hit[2]),best=1e9f;
        for(int k=0;k<5;k++){
            float angle=away+(k%2?1:-1)*((k+1)/2)*.59f,candidate[3];
            if(!walk_side(p,angle,2.1f,candidate) || fabsf(candidate[1]-p[1])>.5f ||
               !playarea_inside(candidate[0],candidate[2],1))continue;
            float cost=dist2d(candidate,b->target);
            if(!door_walk(candidate,q))cost+=4;
            if(cost<best){best=cost;memcpy(b->retreat,candidate,12);}
        }
        if(best<1e9f)b->retreatUntil=t+1350;
        b->contactAt=0;
    }else{
        memcpy(b->wallContact,obstacle,12);b->contactAt=t;
    }
    nav_avoid_foot_point(g_nav,obstacle);
    nav_avoid_foot_point(g_nav,q);
    b->fixedDetourUntil=t+9000;
    b->npts=b->wp=0; b->route=b->lroute=-1; b->planAt=0;
    b->directAt=0; b->slowSince=b->slideUntil=0;
    resume_drop(i);nav_cancel_path(i);
    static unsigned reports;
    if(reports++<48)H->log("wall detour: %s at %.1f %.1f %.1f avoiding %.1f %.1f %.1f",
        (char*)b->player+OFF_PLAYER_NAME,p[0],p[1],p[2],q[0],q[1],q[2]);
    return 1;
}

// A bot can run at full speed and keep returning to the same patch.
// Compare a short history with the current floor and the same destination.
typedef struct {
    float p[28][3],goal[3];
    int count,head;
    ULONGLONG sample,cool;
} WalkHistory;
static WalkHistory walkHistory[MAX_BOTS];
static void check_walk_loop(int i,Bot *b,const float *p,ULONGLONG t){
    WalkHistory *w=walkHistory+i;
    if(!g_nav || g_navBuilding)return;
    if(w->sample<=b->spawnAt)w->cool=0;
    // A brief gap between paths is not a new journey. Keep points
    // across a replan but never count an intentional stay on a flag.
    if(!rescue_mode() && ((dist2d(p,b->target)<3 && fabsf(p[1]-b->target[1])<1.5f) ||
       (b->targetFlag>=0 && b->targetFlag<g_cpCount &&
        fabsf(p[1]-g_fi[b->targetFlag].pos[1])<1.65f && in_area(p,&g_fi[b->targetFlag],.75f)))){
        w->count=w->head=0;return;
    }
    if(w->sample<=b->spawnAt || t>w->sample+950 || b->doorId || b->doorCross ||
       b->takingAt || b->brStage || b->enemy || g_fight[i].state!=CS_IDLE ||
       t<g_mx[i].vaultUntil || t<b->openingUntil || (b->buttons&BTN_INTERACT) ||
       dist2d(w->goal,b->target)>3 || fabsf(w->goal[1]-b->target[1])>1){
        w->head=w->count=0;memcpy(w->goal,b->target,12);
        w->sample=t;return;
    }
    if(t<w->sample+400 || t<w->cool || (!rescue_mode() && b->wp>=b->npts))return;
    w->sample=t;
    float walked=0,spread=0;
    const float *prev=p;
    for(int j=1;j<=w->count;j++){
        const float *q=w->p[(w->head+28-j)%28];
        walked+=dist2d(prev,q);prev=q;
        spread=fmaxf(spread,fabsf(q[1]-p[1]));
        if(j<8 || walked<7 || spread>1.1f || dist2d(p,q)>(j>=15?2.5f:1.65f))continue;
        if(b->wp>=0 && b->wp<b->npts){
            const float *bad=b->path+3*b->wp;
            if(dist2d(p,bad)<6 && dist2d(bad,b->target)>3 && (!door_walk(p,bad) || fabsf(p[1]-bad[1])>.55f))
                nav_avoid_foot_point(g_nav,bad);
        }
        H->log("walk loop: %s walked %.1f m back to %.1f %.1f %.1f, replanning for %.1f %.1f %.1f",
            (char*)b->player+OFF_PLAYER_NAME,walked,p[0],p[1],p[2],b->target[0],b->target[1],b->target[2]);
        for(int k=1;k<=j;k++)
            nav_walk_loop(i,g_nav,w->p[(w->head+28-k)%28]);
        if(rescue_mode()){
            // The eastern street turns north before the western junction.
            if(rescueUse[i].corridor>0 && !rescueUse[i].inbound &&
               (p[2]<-112 || (rescueUse[i].corridor==2 && p[0]>270 && p[2]<-90)) &&
               !strcmp(g_levelKey,"mp_desert05_Hostage0") && !rescueUse[i].carrier)
                rescueUse[i].inbound=-1;
            RescueUse *use=rescueUse+i;
            if(!use->carrier && use->assigned){
                for(int h=0;h<g_hostageN;h++){
                    if(hostageIds[h]!=use->assigned || dist2d(p,g_hostage[h])>14 ||
                       fabsf(p[1]-g_hostage[h][1])>1.6f || dist2d(g_hostageHome[h],g_hostage[h])>2)continue;
                    if(use->entryValid){
                        memcpy(use->stance,use->entry,12);use->stanceUntil=t+8000;
                    }
                    memcpy(use->failedRoom,g_hostage[h],12);use->roomFailures=1;
                    use->entryUntil=0;use->entryValid=0;
                    break;
                }
            }
            if(rescueUse[i].postId){
                memcpy(rescueUse[i].failedPost,rescueUse[i].post,12);
                rescueUse[i].avoidPostUntil=t+45000;
                rescueUse[i].review=0;
                rescueUse[i].postId=NULL;
            }
        }
        resume_drop(i);bank_clear_plan(i,b);
        b->directAt=b->exploreUntil=b->escapeUntil=b->slideUntil=b->slowSince=0;
        b->fixedDetourUntil=t+11000;b->trailRetryAt=t+12000;
        w->cool=t+7000;w->count=0;return;
    }
    memcpy(w->p[w->head],p,12);w->head=(w->head+1)%28;
    if(w->count<28)w->count++;
}

// Compare complete routes on equal terms. Avoid trading a short, clear
// approach for a long detour or a path that ends in a different room.
static float approach_length(const float *pos,const float *pts,int n,const float *target)
{
    float len=0;
    for(int j=0;j<n;j++){len+=foot_gap(pos,pts+3*j);pos=pts+3*j;}
    return len+foot_gap(pos,target);
}

static void plan_foot(int i, Bot *b, const float *pos)
{
    ULONGLONG t = now_ms();
    // Compare to the planned destination, including cumulative movement
    // by a carrier or escort target over many small updates.
    if(b->npts && b->planAt && (b->objRoute || b->targetFlag>=0) &&
       ((fabsf(b->target[1]-b->planTo[1])>1.6f && dist2d(b->target,b->planTo)<4) ||
        (b->objRoute && b->targetFlag<0 && t>=b->planAt+900 && dist2d(b->target,b->planTo)>8))){
        g_planDeferAt[i]=0;g_stopgapRoute[i]=0;
        b->wp=b->npts=0;b->planAt=0;resume_drop(i);nav_cancel_path(i);
    }
    int runner=bank_mode()>=2 && bankJobs[i].player==b->player &&
        (bankJobs[i].haul || bankJobs[i].roofGuard || bankJobs[i].retrieving || bankJobs[i].clearFor || bankJobs[i].action==BANK_CHASE || (bankJobs[i].action==BANK_PICK && dist2d(pos,b->target)<48));
    // The same protection applies to non-bank carriers, regardless of route age.
    if((rescue_mode() && rescueUse[i].carrier) || jobs.runner[i].carry>t ||
       (b->why && (!strcmp(b->why,"VIP escaping") || !strcmp(b->why,"carrying the flag home"))))
        runner=1;
    // A learned trail ending several rooms away must not replace a short
    // indoor move, a stair entry, or a specific approach waypoint.
    if(rescue_mode() && (rescueUse[i].guideId || rescueUse[i].lane==5 || rescueUse[i].corridor || fabsf(pos[1]-b->target[1])>1.5f || dist2d(pos,b->target)<24 || (rescueUse[i].lane && !rescueUse[i].finished)))
        runner=1;
    // Route choice is made once per plan. Never send runners, escorts,
    // door users or a bot correcting an indoor approach off to the side.
    const char *role=b->why?b->why:"";
    if(!runner && (b->targetFlag>=0 || b->objRoute || tdm_mode()) && t>=b->fixedDetourUntil &&
       !b->takingAt && !b->brStage && !b->doorCross && !b->openingUntil &&
       !strstr(role,"escort") && !strstr(role,"carrying") && !strstr(role,"intercept") &&
       !strstr(role,"chasing") && !strstr(role,"reviv") && !strstr(role,"delivering") &&
       !(b->npts && b->wp<b->npts && !g_stopgapRoute[i] && !b->stuckRepeat && t<b->planAt+6000)){
        unsigned wave=(unsigned)(b->spawnAt/12000);
        // Split large squads into pairs. A spawn wave retains the same
        // preference for the whole life, including planner queue retries.
        unsigned roll=route_seed(i,b) ^ (wave*2246822519u) ^ ((unsigned)(i/2)*3266489917u);
        roll=(roll^(roll>>16))*2654435761u;
        int side=(roll%5u)<2u?((roll&256u)?1:-1):0;
        if(fabsf(pos[1]-b->target[1])>7 || b->stuckRepeat)side=0;
        nav_begin_approach(g_nav,i,FIELD(b->player,OFF_PLAYER_TEAM,int),side,pos,b->target);
    }
    if (!g_nav || g_navBuilding) {   // no grid yet (a new map): a saved route if one passes close by, else nothing
        if ((b->targetFlag >= 0 || b->objRoute) && !(b->npts && t < b->planAt + 8000)) {
            g_routePickSeed=route_seed(i,b);g_stopgapRoute[i]=0;
            int k = -1, n = routes_pick(pos, b->target, b->path, BRAIN_PATH_MAX, &k);
            b->npts = n; b->wp = 0; b->planAt = t; b->route = k;
        }
        return;
    }
    if (t<b->fixedDetourUntil && (!b->npts || b->wp>=b->npts)) {
        if(b->planAt && t-b->planAt<(rescue_mode()?90:350) && dist2d(b->target,b->planTo)<2)return;
        nav_set_path_owner(i);
        b->npts=nav_find_path(g_nav,ray_cast,pos[0],pos[1],pos[2],b->target[0],b->target[1],b->target[2],b->path,BRAIN_PATH_MAX);
        nav_set_path_owner(-1);
        b->wp=0;b->planAt=t;memcpy(b->planTo,b->target,12);
        if(!b->npts && !nav_last_deferred()){
            // A fresh mesh request really failed. Re-enable alternate
            // routes instead of issuing the same request every 350 ms.
            b->fixedDetourUntil=0;
            b->planAt=t>1100?t-1100:0;
        }
        return;
    }
    // Committed: a real route to a flag is walked to its end, not swapped every 20 s for another pick (the tester 2026-11-06: "they change their minds all the time").
    // Only being stuck on it, or 2 minutes on it, opens it up again; a new flag clears the route where the flag is chosen.
    if (b->npts && b->wp < b->npts && (b->targetFlag >= 0 || b->objRoute) && !g_stopgapRoute[i] && !b->stuckRepeat && t < b->planAt + 120000) return;
    if (b->npts && b->wp < b->npts && t < b->planAt + ((b->targetFlag >= 0 || b->objRoute) ? 20000 : 6000)) return;   // (a route still being walked: re-planned every 20 s for a flag, 6 s for anything else - was 8 / 3: the planner never caught up)
    if (!b->npts && b->planAt && t < b->planAt + 1500 && dist2d(b->target, b->planTo) < 3) return;   // none found: retry in 1.5 s
    // At the end of its route and at the target (or as near as the route got): nothing to plan. It used to plan again every
    // frame there - about one plan a second per bot on Code Blue, each a fresh learned / saved route.
    if (b->npts && b->wp >= b->npts && dist2d(pos, b->target) < 3 && foot_connector(pos,b->target) && fabsf(pos[1] - b->target[1]) < 1.6f && dist2d(b->target, b->planTo) < 1) return;
    if (b->npts && b->wp >= b->npts && t < b->planAt + 1500 && dist2d(b->target, b->planTo) < 3) return;   // (ended short of it: not every frame either)
    // (earlier prototype) waiting on the planner queue: look again in 0.3 s, not every frame
    if (g_planDeferAt[i] && t < g_planDeferAt[i] + (rescue_mode()?75:300) && dist2d(b->target, b->planTo) < 3) return;
    g_stopgapRoute[i] = 0;
    if (!runner && resume_route(i, b, pos, t)) { memcpy(b->planTo, b->target, 12); return; }   // (2026-11-15: back onto the route it was on)
    g_planWhy[!b->npts ? 0 : b->wp >= b->npts ? 1 : 2]++;
    {   // (trace: "plantrace": the next 40 plans begun by bot 5 - what it was doing, where it was going)
        if (g_planTrace > 0 && i == 5) { g_planTrace--; H->log("plantrace: %s npts %d wp %d target %.1f %.1f %.1f planTo %.1f %.1f %.1f flag %d why %s fight %d", (char *)b->player + OFF_PLAYER_NAME,
            b->npts, b->wp, b->target[0], b->target[1], b->target[2], b->planTo[0], b->planTo[1], b->planTo[2], b->targetFlag, b->why ? b->why : "", g_fight[i].state); }
    }
    memcpy(b->planTo, b->target, 12);
    b->lroute = -1; g_lrSeed = b->seed; g_lrPick = -1;
    // Carriers use their own path to extraction. Other bots prefer learned and saved routes.
    int own = runner;
    if ((b->targetFlag >= 0 || b->objRoute) && own) g_plansOwn++;
    if ((b->targetFlag >= 0 || b->objRoute) && !own) {
        int n = human_route_to_flag(pos, b->target, b->path, BRAIN_PATH_MAX);
        if(nav_approach_side()){
            // A popular learned trail otherwise masks all saved side streets.
            float alt[BRAIN_PATH_MAX*3];int ri=-1;
            g_routePickSeed=route_seed(i,b);
            int na=routes_pick(pos,b->target,alt,BRAIN_PATH_MAX,&ri);
            if(na>=2 && foot_gap(alt+3*(na-1),b->target)<3.f){
                float d=approach_length(pos,alt,na,b->target);
                float base=n?approach_length(pos,b->path,n,b->target):dist2d(pos,b->target)*1.3f;
                float score=d+nav_route_pressure((const float (*)[3])alt,0,na-1);
                if(d<=1.35f*base+4 && (!n || score+2 < base+nav_route_pressure((const float (*)[3])b->path,0,n-1))){
                    memcpy(b->path,alt,na*3*sizeof(float));
                    nav_cancel_path(i);b->planAt=t;b->npts=na;b->wp=0;b->route=ri;b->lroute=-1;
                    return;
                }
            }
        }
        if (n) { nav_cancel_path(i); b->planAt = t; b->npts = n; b->wp = 0; b->route = -1; b->lroute = g_lrPick; g_learnedFirst++; return; }
        n = human_route_leg(pos, b->target, b->path, BRAIN_PATH_MAX);   // a learned route part of the way (plans on from its end)
        if (n) { nav_cancel_path(i); b->planAt = t; b->npts = n; b->wp = 0; b->route = -1; b->lroute = g_lrPick; return; }
        int k = -1; g_routePickSeed = route_seed(i, b);
        n = routes_pick(pos, b->target, b->path, BRAIN_PATH_MAX, &k);
        if (n) { nav_cancel_path(i); b->planAt = t; b->npts = n; b->wp = 0; b->route = k; return; }
    }
    b->route = -1;
    // A teammate already walking to the same target with a route that passes within 6 m of us (a clear straight line
    // to it): share it from that point. With 63 bots a third of them were standing waiting for the planner, mostly
    // right next to someone who already had the route (spawn waves going to the same flag).
    if (!runner && !nav_approach_side() && (b->targetFlag >= 0 || b->objRoute)) {
        int best = -1, bestK = 0; float bd = 6;
        for (int o = 0; o < H->botCount; o++) {
            Bot *ob = &g_bot[o];
            if (!share_foot_route(b,ob,o) || ob->npts < 3 || ob->targetFlag != b->targetFlag || dist2d(ob->target, b->target) > 4) continue;
            if (ob->route < 0 && ob->lroute < 0) continue;   // (the tester 2026-11-15: "always stick to routes") only a teammate on a real route - not its grid walk
            for (int k = ob->wp > 0 ? ob->wp - 1 : 0; k < ob->npts && k < ob->wp + 8; k++) {
                float d = dist2d(pos, &ob->path[k * 3]);
                if (d < bd && fabsf(ob->path[k * 3 + 1] - pos[1]) < 2) { bd = d; best = o; bestK = k; }
            }
        }
        if (best >= 0 && foot_connector(pos, &g_bot[best].path[bestK * 3])) {
            Bot *ob = &g_bot[best];
            int n = ob->npts - bestK;
            memcpy(b->path, &ob->path[bestK * 3], (size_t)n * 12);
            b->npts = n; b->wp = 0; b->planAt = t; b->noRouteSince = 0; b->route = ob->route; b->lroute = ob->lroute;   // (its route ids too: kept like any route)
            g_routesShared++;
            return;
        }
    }
    if (!runner && target_dead(b->target) && nav_path_state(i,NULL)==0) {   // known unreachable for now: a route a human walked, else wait for the retry
        g_deadSkips++;
        int h = human_route_pick(pos, b->target, b->path, BRAIN_PATH_MAX);
        b->planAt = t; b->npts = h; b->wp = 0;
        return;
    }
    // A learned route to the flag further off (250 m): plan to its nearest point and follow it from there.
    if (t>=b->trailRetryAt && (b->targetFlag >= 0 || b->objRoute) && !own) {
        static float tail[BRAIN_PATH_MAX * 3]; float join[3];
        int nt = human_route_far(pos, b->target, join, tail, BRAIN_PATH_MAX / 2);
        if (nt) {
            nav_set_path_owner(i);
            int onJoin = dist2d(pos, join) < 2 && foot_connector(pos, join);
            int n = onJoin ? 0 : nav_find_path(g_nav, ray_cast, pos[0], pos[1], pos[2], join[0], join[1], join[2], b->path, BRAIN_PATH_MAX - nt);
            int deferred = !n && !onJoin && nav_last_deferred();
            nav_set_path_owner(-1);
            if (deferred) { plan_stopgap(i, b, pos, t); return; }
            if (onJoin || (n && foot_connector(&b->path[(n - 1) * 3], join))) {
                memcpy(&b->path[n * 3], tail, (size_t)nt * 12); n += nt;
                b->planAt = t; b->npts = n; b->wp = 0; b->route = -1; b->noRouteSince = 0; b->lroute = g_lrPick; g_learnedFar++;
                return;
            }
            b->trailRetryAt=t+7500;
        }
    }
    // A saved route to the flag further off: plan to its nearest point and follow it from there.
    if (t>=b->trailRetryAt && (b->targetFlag >= 0 || b->objRoute) && !own) {
        int jk = 0, jrev = 0; float join[3];
        int jr = routes_far_join(pos, b->target, &jk, &jrev, join);
        if (jr >= 0) {
            nav_set_path_owner(i);
            int n = nav_find_path(g_nav, ray_cast, pos[0], pos[1], pos[2], join[0], join[1], join[2], b->path, BRAIN_PATH_MAX - 8);
            int deferred = !n && nav_last_deferred();
            nav_set_path_owner(-1);
            if (deferred) { plan_stopgap(i, b, pos, t); return; }
            if (n && foot_connector(&b->path[(n - 1) * 3], join)) {
                n = routes_append(jr, jk, jrev, b->path, n, BRAIN_PATH_MAX, b->target);
                b->planAt = t; b->npts = n; b->wp = 0; b->route = jr; b->noRouteSince = 0;
                static unsigned logged; if (logged++ < 30) H->log("routes: %s plans %.0f m to saved route %s -> %s and follows it", (char *)b->player + OFF_PLAYER_NAME, dist2d(pos, join), g_routes[jr].from, g_routes[jr].to);
                return;
            }
            b->trailRetryAt=t+7500;
        }
    }
    nav_set_path_owner(i);
    int n = nav_find_path(g_nav, ray_cast, pos[0], pos[1], pos[2], b->target[0], b->target[1], b->target[2], b->path, BRAIN_PATH_MAX);
    int deferred = !n && nav_last_deferred();
    nav_set_path_owner(-1);
    if (deferred && runner) { g_planDeferAt[i]=t; memcpy(b->planTo,b->target,12); return; }
    if (deferred) { plan_stopgap(i, b, pos, t); return; }   // still planning: keep the old route, else a known one meanwhile
    if(!n && strstr(nav_last_error(),"A* exhausted"))target_mark_dead(i,pos,b->target);
    if (!n) {   // lost: a route a human player walked that gets us closer, if there is one
        int h = human_route_pick(pos, b->target, b->path, BRAIN_PATH_MAX);
        if (h) { b->planAt = t; b->npts = h; b->wp = 0; return; }
    }
    if (!n) {
        static unsigned logged;
        if (logged++ < 60) H->log("route: %s found none from %.0f %.0f %.0f to %.0f %.0f %.0f (%s)", (char *)b->player + OFF_PLAYER_NAME,
                                  pos[0], pos[1], pos[2], b->target[0], b->target[1], b->target[2], nav_last_error());
    }
    // keep the first 40 m of a new route off the walls (the rest is centred when it is planned again)
    if (n > 2) {
        int upto = 1; float run = 0;
        while (upto < n - 1 && run < (H->botCount > 40 ? 25 : 40)) { run += dist2d(&b->path[(upto - 1) * 3], &b->path[upto * 3]); upto++; }
        center_path(b->path, upto + 1 < n ? upto + 1 : n, 1);
    }
    b->planAt = t;
    b->npts = n;
    b->wp = 0;
    // The route starts where the bot was when it asked; it may have moved on since. Pick up at the nearest of the first
    // points (and the one after it when that is still reachable in a straight line).
    if (n > 2) {
        float best = dist2d(pos, b->path);
        for (int k = 1; k < n && k < 12; k++) {
            const float *q = &b->path[k * 3];
            float d = dist2d(pos, q);
            if (d < best && fabsf(q[1] - pos[1]) < 2 && foot_connector(pos, q)) { best = d; b->wp = k; }
        }
    }
}

static void steer_towards(Bot *b, void *soldier, const float *to)
{
    const float *p = soldier_pos(soldier);
    float want = atan2f(to[0] - p[0], to[2] - p[2]);
    float err = wrap_pi(want - soldier_yaw(soldier));
    // Positive turn input lowers this heading (the live loop settled facing exactly away with the other sign). Facing
    // almost away, the error flips sign from frame to frame across +-pi: keep turning the way we already were (unless
    // that way runs into the stop at 0 - turn_input).
    // Close to the point it is heading for, a small step sideways swings the direction to it a lot: turn gently then
    // (gain falls off inside 3 m), or it twitches left / right around the point.
    float pd = dist2d(p, to), gain = 2.5f * (pd < 3 ? fmaxf(0.25f, pd / 3) : 1.0f);
    float turnWanted = turn_input(soldier_yaw(soldier), want, gain);
    {   // jitter meter: flips in what steering alone asks for
        if ((turnWanted > 0.3f && b->steerPrev < -0.3f) || (turnWanted < -0.3f && b->steerPrev > 0.3f)) {
            g_jitterSteer++; b->flips++;
            b->flipYaw = soldier_yaw(soldier); b->flipWant = want; b->flipDist = dist2d(p, to);
        }
        if (g_stTraceFrames > 0 && b == g_stTraceBot) {
            g_stTraceFrames--;
            H->log("steertrace: frame %u pos %.1f %.1f yaw %.3f aim %.1f %.1f want %.3f turn %.2f target %.0f %.0f flag %d route %d/%d", H->frame, p[0], p[2],
                   soldier_yaw(soldier), to[0], to[2], want, turnWanted, b->target[0], b->target[2], b->targetFlag, b->wp, b->npts);
        }
        b->steerPrev = turnWanted;
    }
    if (fabsf(err) > 2.6f && b->turn != 0 && (b->turn > 0) != (turnWanted > 0) && !(soldier_yaw(soldier) <= 0.001f && b->turn < 0)) b->turn = b->turn > 0 ? 1.0f : -1.0f;
    else b->turn = turnWanted;
    // Walk the wanted way whatever the facing: forward / strafe split of the error. Some soldiers' heading locks at 0
    // and ignores turn input (translation still works), so they get there sideways; the rest also turn to face it.
    b->fwd = cosf(err);
    b->strafe = g_strafeSign * sinf(err);
    float m = fmaxf(fabsf(b->fwd), fabsf(b->strafe));
    if (m > 0.01f) { b->fwd /= m; b->strafe /= m; }
    // Brake into a turn instead of applying full lateral acceleration
    // after passing a close waypoint. Preserve combat and vault inputs.
    if(!b->inVehicle && !b->enemy && !b->brStage && pd<2.25f && fabsf(err)>.65f){
        float speed=fmaxf(.42f,pd/2.25f);
        b->fwd*=speed;b->strafe*=speed;
    }
}

// Short one-way links descend farther than the ordinary toe-height
// floor probe can see. Accept only the planned landing, with a clear
// body corridor and verified support below it. Never infer a drop from
// the height of an objective or an arbitrary missing patch of ground.
typedef struct {
    ULONGLONG life,round,start,next,avoidUntil;
    float landing[3],from[3],failed[3];
    int active;
} WalkDescent;
static WalkDescent descent[MAX_BOTS];

static int landing_clear(const float *p,const float *q)
{
    float d=dist2d(p,q);
    if(d<.1f || d>4.4f || nav_fixed_wall_blocks(p,q))return 0;
    float dx=(q[0]-p[0])/d,dz=(q[2]-p[2])/d;
    for(int k=-1;k<=1;k++){
        float ox=.28f*k*dz,oz=-.28f*k*dx;
        for(int j=0;j<2;j++){
            float h=p[1]+(j?1.42f:.52f);
            float a[]={p[0]+ox,h,p[2]+oz},b[]={q[0]+ox,h,q[2]+oz};
            if(ray_cast(a,b,NULL,NULL))return 0;
        }
        float top[]={q[0]+ox,p[1]+1.65f,q[2]+oz};
        float end[]={top[0],q[1]-.55f,top[2]},hit[3],normal[3];
        if(!ray_cast(top,end,hit,normal) || last_hit_is_water() ||
           normal[1]<.65f || fabsf(hit[1]-q[1])>.45f)return 0;
    }
    return 1;
}
static int walk_descent(int i,Bot *b,void *s,const float *pos,ULONGLONG t)
{
    WalkDescent *a=descent+i;
    if(a->life!=b->spawnAt || a->round!=roundStarted){
        memset(a,0,sizeof *a);a->life=b->spawnAt;a->round=roundStarted;
    }
    if(!g_nav || g_navBuilding || b->wp<0 || b->wp>=b->npts ||
       b->doorId || b->openingUntil || b->brStage || b->doorCross || b->takingAt ||
       b->action || t<g_mx[i].vaultUntil || (b->buttons&BTN_INTERACT)){
        a->active=0;return 0;
    }
    int k=b->wp;
    const float *q=b->path+3*k;
    if(k+1<b->npts && dist2d(pos,q)<1.85f && fabsf(q[1]-pos[1])<.6f &&
       q[1]-q[4]>1.04f && dist2d(q,q+3)<3.15f){q+=3;k++;}
    if(a->active && (dist2d(a->landing,q)>.35f || fabsf(q[1]-a->landing[1])>.35f ||
       t-a->start>2200 || dist2d(pos,q)>4.5f || pos[1]<=q[1]+.45f))a->active=0;
    if(!a->active){
        float drop=pos[1]-q[1],gap=dist2d(pos,q);
        if(drop<1.04f || drop>3.15f || gap>4.2f || gap<.2f || t<a->next ||
           (t<a->avoidUntil && dist2d(q,a->failed)<3 && fabsf(q[1]-a->failed[1])<1))return 0;
        a->next=t+260;
        if((tdm_mode() && !tdm_segment_inside(pos,q)) || nav_is_water(g_nav,q[0],q[1],q[2]) ||
           !landing_clear(pos,q))return 0;
        memcpy(a->landing,q,12);memcpy(a->from,pos,12);
        a->start=t;a->active=1;a->next=t+240;
    }else if(t-a->start>1250 && pos[1]>a->from[1]-.45f && dist2d(a->from,pos)<.7f){
        a->active=0;a->avoidUntil=t+12000;memcpy(a->failed,q,12);
        nav_walk_loop(i,g_nav,q);nav_cancel_path(i);resume_drop(i);
        b->npts=b->wp=0;b->planAt=0;b->fixedDetourUntil=t+7000;
        b->fwd=b->strafe=0;return 1;
    }else if(t>=a->next && pos[1]>a->from[1]-.35f){
        a->next=t+230;
        if(!landing_clear(pos,q)){a->active=0;return 0;}
    }
    b->wp=k;steer_towards(b,s,q);
    b->buttons&=~BTN_SPRINT;
    b->why="descending to checked landing";
    return 1;
}

static void bot_think(int i)
{
    Bot *b = &g_bot[i];
    void *player = H->bots[i];
    b->onFootRoute=b->routeWaiting=0;
    if (b->player != player) { botOutcome[i]=NULL;botOutcomeAt[i]=0;memset(b, 0, sizeof *b); b->player = player; b->targetFlag = -1; b->lroute = -1; b->stuckSpot = -1; b->seed = (unsigned)(uintptr_t)player >> 4; }
    {   // in a vehicle: drive.inc
        int seat = -1;
        void *veh = player_vehicle(player, &seat);
        b->inVehicle = veh != NULL;
        if (!veh) { b->heliPilot = 0; b->roll = b->yawIn = b->throttleIn = 0; vehicle_onfoot_reset(i); }   // (out of a helicopter: no yaw / roll left held on foot)
        if (veh) getin_boarded(i, veh);
        if (veh && b->takingAt && b->takeVeh == veh) {
            bot_outcome(i,"Vehicle boarding confirmed",now_ms());
            H->log("boarding: %s entered %s seat %d from its door", (char *)player + OFF_PLAYER_NAME, vehicle_name(veh), seat);
            b->boardReleaseUntil = now_ms() + 300; b->takingAt = 0; b->takeVeh = NULL;
        }
        if (veh) { b->alive = 1; vehicle_think(i, b, veh, seat, FIELD(player, OFF_PLAYER_TEAM, int)); return; }
    }
    void *soldier = bot_soldier(player);
    ULONGLONG t = now_ms();
    if (!soldier) {
        if(b->alive){bank_loss(i,t);jobs_drop(i,b,t);}
        if (b->alive && g_learn) bl_note_death(g_learn, b->lastPos);
        if (b->alive && !b->inVehicle && !g_navBuilding)
            nav_note_loss(g_nav,FIELD(player,OFF_PLAYER_TEAM,int),b->lastPos);
        b->trailRetryAt = b->scrapeAt = b->slowSince = b->slideUntil = 0;
        b->doorId=0;b->doorCheck=b->fixedDetourUntil=0;
        b->pursuitTarget=NULL;b->pursuitUntil=0;
        b->jobCar=NULL;b->jobRideUntil=b->jobWalkUntil=0;
        b->alive = 0; b->openingUntil=0; b->npts = 0; b->fwd = b->strafe = b->turn = 0; b->buttons = 0; b->brStage = 0; resume_drop(i);
        return;
    }
    const float *pos = soldier_pos(soldier);
    b->buttons = 0; if(b->action==4)b->action=0; b->why = "walking";
    int team = FIELD(player, OFF_PLAYER_TEAM, int);
    if (!b->alive && rescue_mode()) deployed[i]=player;
    if (!b->alive) {
        // Reset the assignment once, before the first vote of this life.
        b->attackFlag=0;b->attackChooseAt=0;
        g_defendUntilFlag[i]=0;g_defendChooseAt[i]=0;
        b->pushAt=b->pushUntil=b->crowdSince=b->passCheck=0; b->directAt=b->waitDirAt=b->sideAt=b->noRouteSince=0; b->retreatUntil=b->contactAt=0; b->alive = 1; memcpy(b->progressPos, pos, 12); b->progressAt = t; b->targetFlag = -1; b->route = -1; b->lroute = -1; routes_note_spawn(team, pos); b->spawnAt = t; memcpy(b->spawnPos, pos, 12); }
    if (heli_ledge(i, b, soldier, pos, team, t)) { b->alive = 1; return; }
    memcpy(b->lastPos, pos, 12);
    // Sitting in a passenger seat (a shooting seat keeps the soldier as the controllable): stay while someone drives
    // (and fight from there), else get out - E and the change-vehicle key in turn.
    {
        void *attached = player_in_vehicle(player);
        int k = attached ? known_index(attached) : -1;
        if (k >= 0 && !b->seatedSince) {
            b->seatedSince = t; getin_boarded(i,attached);
            if (b->takeVeh == attached && b->takingAt) {
                bot_outcome(i,"Passenger boarding confirmed",t);
                H->log("boarding: %s entered a passenger seat in %s from its door", (char *)player + OFF_PLAYER_NAME, vehicle_name(attached));
                b->boardReleaseUntil = t + 300; b->takeVeh = NULL; b->takingAt = 0;
            }
        }
        if (k < 0) b->seatedSince = 0;
        if (k >= 0) {
            void *kv = vehicle_known_ptr(k);
            int told = kv && kv == g_kickVeh && t < g_kickUntil;
            if (!told && repair_exit(i,kv,t)) { b->buttons=(t/250)%2 ? BTN_EXIT : BTN_BOARD_RELEASE; b->fwd=b->strafe=0; return; }
            if (!told && crew_follow_out_k(i, k, t)) { told = 1; static unsigned cl; static ULONGLONG clAt[MAX_BOTS]; if (t - clAt[i] > 6000 && cl++ < 30) { clAt[i] = t; H->log("drive: %s gets out (out with the player, passenger seat)", (char *)player + OFF_PLAYER_NAME); } }
            if (told) { b->noVeh = kv; b->noVehUntil = t + 30000; }
            if (!told && (vehicle_has_driver(k) || t - b->seatedSince < 3000)) { b->why = "passenger"; b->buttons = 0; if (!pax_think(i, b, soldier, kv, team)) combat_tick(i, b, soldier, team); b->fwd = b->strafe = 0; b->buttons |= BTN_LEAN; return; }
            b->fwd = b->strafe = b->turn = 0;
            if ((t / 300) % 5 == 0) b->buttons |= ((t / 1500) & 1) ? BTN_EXIT : BTN_INTERACT;
            static unsigned logged;
            if (t - b->seatedSince < 1600 && logged++ < 30) H->log("drive: %s is sitting in a car nobody drives - gets out", (char *)player + OFF_PLAYER_NAME);
            return;
        }
    }


    // Combat, route search and breach animations can skip the interaction
    // tick. Observe the crossing on the movement tick while still nearby.
    if(b->doorId>0 && b->doorId<=mapDoorCount && b->doorRetry==2 && b->doorPressed){
        MapDoor *gate=&mapDoors[b->doorId-1];
        float x=pos[0]-gate->gate[0],z=pos[2]-gate->gate[2];
        float start=(b->doorProbe[0]-gate->gate[0])*gate->nx+(b->doorProbe[2]-gate->gate[2])*gate->nz;
        float end=x*gate->nx+z*gate->nz;
        if(gate->paired && !gate->remote && !b->doorAccess &&
           fabsf(pos[1]-b->doorProbe[1])<1.1f && fabsf(x*gate->nz-z*gate->nx)<1.65f &&
           start*end<0 && fabsf(end)>.35f && fabsf(end)<7.f){
            H->log("door index: %s crossed after local interaction at %.1f %.1f",(char*)player+OFF_PLAYER_NAME,pos[0],pos[2]);
            b->doorId=0;b->doorCheck=t+900;gate->busyUntil=t;gate->failedAt=0;
        }
    }
    if (drop_descent(i, b, soldier, pos, t)) return;
    if (parachute_fall(i, b, soldier, pos, t, b->target)) { b->why = "parachuting"; b->progressAt = t; return; }

    if (lift_ride(b, soldier, pos, t, 1)) {
        b->idleAt = b->progAt = b->progressAt = t;
        memcpy(b->progressPos, pos, 12);
        return;
    }
    int urgentBag=bank_mode()>=2 && bankJobs[i].player==player && bankJobs[i].life==soldier &&
        (bankJobs[i].haul || bankJobs[i].retrieving);
    // Keep the switch route alive even when the main objective planner replans.
    if(!urgentBag && !b->doorId && !b->enemy && g_fight[i].state==CS_IDLE && g_gear[i].kind==GS_NONE)
        door_assist(b,pos,t);
    if (b->doorId && !b->enemy && g_fight[i].state==CS_IDLE &&
        mapped_door_tick(b,soldier,pos,b->target,t)) return;
    // Commit to the verified gap before a new squad order replaces the approach.
    if(b->doorCross && (!b->openingUntil || t>=b->openingUntil))b->doorCross=0;
    if(b->doorCross && !b->enemy && g_fight[i].state==CS_IDLE){
        const float *step=wall_opening(b,pos,b->target,t);
        if(step){
            if(!door_walk(b->openingNear,b->openingFar) && !foot_connector(b->openingNear,b->openingFar) && !door_walk(pos,b->openingFar)){
                b->openingUntil=0;b->doorCross=0;b->planAt=0;
            }else{
                b->buttons|=BTN_USE_RELEASE;
                b->why="crossing open door";steer_towards(b,soldier,step);return;
            }
        }
    }
    if(!b->enemy && !b->brStage && g_fight[i].state==CS_IDLE && g_gear[i].kind==GS_NONE &&
       !urgentBag && vault_yield(b,soldier,pos,t))return;
    int job=bank_target(i,b,team,pos,soldier,t);
    int flagRun=0;
    if(!job && rescue_mode()){
        job=rescue_target(i,b,team,pos,soldier,t);
        if(job==2)return;
        if(job){b->objRoute=1;flagRun=rescueUse[i].carrier;}
    }
    if(!job && ctf_mode() && team>=1 && team<=2){
        void *holder=NULL;
        float drop[3]={0};
        if(ctf_state(team,&holder,drop)==1 && holder==b->player && ctf_target(i,b,team,pos)){
            // A carrier must keep the home route even if combat or a supply request intervenes.
            flagRun=job=b->objRoute=1;
        }
    }
    int extra=job?0:jobs_target(i,b,team,pos,soldier,t);
    if(extra==2)return;
    int protectedRole=flagRun || (extra && ((jobs.mode==MJ_SQUAD && jobs.runner[i].carry>t) ||
                               (jobs.mode==MJ_CROSS && !strcmp(b->why,"VIP escaping"))));
    if(extra)job=extra;
    int rush=job && bank_mode()>=2 && (bankJobs[i].haul || (bankJobs[i].retrieving && bankJobs[i].action==BANK_PICK));
    if(!(job && rescue_mode()) && !rush && !protectedRole && job!=2 && (!job || (!bankJobs[i].haul && !bankJobs[i].escortOf && !bankJobs[i].clearFor && !bankJobs[i].roofGuard && bankJobs[i].action!=BANK_CHASE)) && field_service(i,b,soldier,pos,team,t))return;
    if(job==2)return;
    int courier=rush || protectedRole || (job && bankJobs[i].haul);
    int defendRun=courier && !rush && bankJobs[i].action==BANK_ESCAPE && bankJobs[i].leg==2 && bank_mode()!=3;
    if(courier && !defendRun){b->enemy=NULL;g_fight[i].state=CS_IDLE;b->pitch=0;}
    if(!job)choose_target(i, b, team, pos);
    if (b->target[0] == 0 && b->target[2] == 0) { b->fwd = b->strafe = b->turn = 0; return; }

    bot_trail_tick(i, b, pos, t);   // learning mode: its own trips become routes
    // Watchdog: alive, not fighting, but within 5 m of where it was 25 s ago (and not holding a flag): it is doing
    // nothing useful. Forget its route and send it to another flag for a while.
    if (!b->idleAt || dist2d(pos, b->idlePos) > 5) { b->idleAt = t; memcpy(b->idlePos, pos, 12); }
    else if (t - b->idleAt > 25000 && g_fight[i].state == CS_IDLE && !(b->targetFlag >= 0 && dist2d(pos, b->target) < 15)) {
        static unsigned logged;
        if (logged++ < 40) H->log("watchdog: %s idle 25 s at %.0f %.0f %.0f (target %.0f %.0f, route %d/%d) - new target", (char *)player + OFF_PLAYER_NAME,
                                  pos[0], pos[1], pos[2], b->target[0], b->target[2], b->wp, b->npts);
        g_botTrail[i].bad = 1;
        b->avoidFlag = b->targetFlag >= 0 ? b->targetFlag : -1;
        b->avoidUntil = t + 30000;
        b->npts = 0; b->planAt = 0; b->targetFlag = -1; b->route = -1; resume_drop(i);
        b->idleAt = t; memcpy(b->idlePos, pos, 12);
        nav_cancel_path(i);
    }

    // Explore (the tester 2026-10-25: "groups of bots all get stuck behind walls or objects" / "if no major movement is
    // happening, have them move around objects"). Not 3 m from where it was 12 s ago, not fighting, not holding a flag or
    // a camp spot: look round 16 ways (knee and chest rays 6 m, floor 3 m out) and walk the open way that points most
    // towards the target (not one tried in the last few goes) for 2.5 s, sprinting - vaulting, E-ing doors and knifing
    // glass in the way - then plan again from there. Three goes that get nowhere (8 m): another flag for a while.
    if (!b->progAt || dist2d(pos, b->progPos) > 3 || g_fight[i].state != CS_IDLE || b->enemy) { b->progAt = t; memcpy(b->progPos, pos, 12); }
    else if (t - b->progAt > 12000 && !b->exploreUntil && !(b->takingAt && t - b->takingAt < 15000) && !(b->targetFlag >= 0 && dist2d(pos, b->target) < 12) &&
             !(g_camp[i].flag >= 0 && g_camp[i].arrived) && dist2d(pos, b->target) > 4) {
        float best = -1e9f, want = atan2f(b->target[0] - pos[0], b->target[2] - pos[2]);
        {   // what is in the way: the next route point, and what a chest-height ray towards it hits (class, distance)
            static unsigned wlog;
            if (b->npts && b->wp < b->npts && wlog++ < 60) {
                const float *w = &b->path[b->wp * 3];
                float c0[3] = { pos[0], pos[1] + 1.2f, pos[2] }, c1[3] = { w[0], w[1] + 1.2f, w[2] }, h[3];
                int hit = ray_cast(c0, c1, h, NULL);
                uintptr_t body = hit ? *(uintptr_t *)g_lastHit.rest : 0, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body - H->image : 0;
                H->log("explore: %s at %.1f %.1f %.1f, next route point %d/%d at %.1f %.1f %.1f (%.1f m): %s%.1f m, class 0x%llx", (char *)player + OFF_PLAYER_NAME,
                       pos[0], pos[1], pos[2], b->wp, b->npts, w[0], w[1], w[2], dist2d(pos, w), hit ? "blocked at " : "clear ", hit ? dist2d(pos, h) : 0.0f, (unsigned long long)vt);
            }
            if (b->npts && b->wp < b->npts) {
                const float *w = &b->path[b->wp * 3];
                float c0[3] = { pos[0], pos[1] + 1.2f, pos[2] }, c1[3] = { w[0], w[1] + 1.2f, w[2] }, h[3];
                if (ray_cast(c0, c1, h, NULL) && dist2d(pos, h) < 1.6f) {
                    uintptr_t body = *(uintptr_t *)g_lastHit.rest, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body - H->image : 0;
                    int person = 0;
                    for (int j = 0; j < g_playerCount && !person; j++) { void *s2 = bot_soldier(g_players[j]); if (s2 && s2 != soldier && dist2d(soldier_pos(s2), h) < 1.0f) person = 1; }
                    if (vt != 0x2808310 && vt != 0x2819780 && !person && !low_wall_at(h) && !vehicle_near(h, 5.0f)) { fence_cut_at(h, "a bot stuck 12 s at it"); breach_learn(h, 'n');   // (0.4.3: not a parked car)
                        // (0.4.9, from earlier prototype) and the routes that led it here: saved ones through the spot cut, learned ones set aside 10 min, the grid link that way
                        // closed, a new plan
                        float hf[3] = { h[0], pos[1], h[2] }; routes_cut_near(hf); int lrs = lr_block_near(hf);
                        if (g_nav && !g_navBuilding) nav_block_towards(g_nav, pos[0], pos[1], pos[2], w[0], w[2]);
                        b->npts = 0; b->planAt = 0;
                        static unsigned sl; if (sl++ < 60) H->log("explore: %s stuck at a wall on its route at %.0f %.0f %.0f - %d learned route(s) set aside, re-planning", (char *)player + OFF_PLAYER_NAME, h[0], h[1], h[2], lrs);
                    }
                }
            }
        }
        if (dist2d(b->exploreFrom, pos) > 8) { b->exploreN = 0; b->triedN = 0; memcpy(b->exploreFrom, pos, 12); }
        for (int k = 0; k < 16; k++) {
            float a = k * 0.3927f, dx = sinf(a), dz = cosf(a), clear = 6, h[3];
            for (int hgt = 0; hgt < 2; hgt++) {
                float c0[3] = { pos[0], pos[1] + (hgt ? 1.3f : 0.5f), pos[2] }, c1[3] = { pos[0] + dx * 6, c0[1], pos[2] + dz * 6 };
                if (ray_cast(c0, c1, h, NULL)) clear = fminf(clear, dist2d(c0, h));
            }
            if (clear < 1.5f) continue;
            float next[3] = { pos[0]+dx*fminf(clear,3), pos[1], pos[2]+dz*fminf(clear,3) };
            if (nav_fixed_wall_blocks(pos,next)) continue;
            float f0[3] = { pos[0] + dx * fminf(clear, 3), pos[1] + 1.0f, pos[2] + dz * fminf(clear, 3) }, f1[3] = { f0[0], pos[1] - 1.5f, f0[2] };
            if (!ray_cast(f0, f1, h, NULL) || h[1] > pos[1] + 0.6f) continue;   // a drop / a step too high
            float score = clear * 1.5f + 4.0f * cosf(wrap_pi(a - want));
            for (int q = 0; q < b->triedN && q < 3; q++) if (fabsf(wrap_pi(a - b->tried[q])) < 0.8f) score -= 6;
            if (score > best) { best = score; b->exploreDir = a; }
        }
        static unsigned logged;
        if (best > -1e9f) {
            b->tried[b->triedN++ % 3] = b->exploreDir;
            b->exploreUntil = t + 2500; b->exploreN++; b->exploreBlockedAt = 0;
            if (logged++ < 40) H->log("explore: %s no progress 12 s at %.0f %.0f %.0f - walks the open way %.0f deg off its target (go %d)", (char *)player + OFF_PLAYER_NAME,
                                      pos[0], pos[1], pos[2], fabsf(wrap_pi(b->exploreDir - want)) * 57.3f, b->exploreN);
        } else if (logged++ < 40) H->log("explore: %s boxed in at %.0f %.0f %.0f - no open way", (char *)player + OFF_PLAYER_NAME, pos[0], pos[1], pos[2]);
        if (b->exploreN >= 3) {   // three goes and still here: another target for a while
            b->avoidFlag = b->targetFlag >= 0 ? b->targetFlag : -1; b->avoidUntil = t + 30000; b->targetFlag = -1; b->exploreN = 0;
        }
        b->progAt = t; memcpy(b->progPos, pos, 12);
        b->npts = 0; b->planAt = 0; b->route = -1; nav_cancel_path(i);
    }
    if (b->exploreUntil) {
        float next[3] = { pos[0]+sinf(b->exploreDir)*1.5f, pos[1], pos[2]+cosf(b->exploreDir)*1.5f };
        if (t >= b->exploreUntil || g_fight[i].state != CS_IDLE || nav_fixed_wall_blocks(pos,next)) { b->exploreUntil = 0; b->npts = 0; b->planAt = 0; }
        else {
            b->why = "exploring a way out";
            b->turn = turn_input(soldier_yaw(soldier), b->exploreDir, 3.0f);
            b->fwd = fabsf(wrap_pi(b->exploreDir - soldier_yaw(soldier))) < 0.6f ? 1.0f : 0.2f; b->strafe = 0;
            float aimPt[3] = { pos[0] + sinf(b->exploreDir) * 3, pos[1], pos[2] + cosf(b->exploreDir) * 3 };
            {   // something right in front at chest height: E (a door), then the knife (glass)
                float c0[3] = { pos[0], pos[1] + 1.3f, pos[2] }, c1[3] = { pos[0] + sinf(b->exploreDir) * 1.0f, c0[1], pos[2] + cosf(b->exploreDir) * 1.0f };
                float hb[3];
                int blocked = ray_cast(c0, c1, hb, NULL);
                int known = blocked ? breach_find(hb, 1.2f) : -1;
                if (blocked && !indexed_panel(hb) && !(known >= 0 && g_breach[known].kind == 'n')) {
                    if (!b->exploreBlockedAt) b->exploreBlockedAt = t;
                    ULONGLONG e = t - b->exploreBlockedAt;
                    if (e < 600) b->buttons |= BTN_INTERACT; else if (e < 1400 && (e / 200) % 2) b->buttons |= BTN_MELEE;
                } else b->exploreBlockedAt = 0;
            }
            combat_tick(i, b, soldier, team);
            movement_tick(i, b, soldier, aimPt);   // vault what is in the way, sprint
            b->progressAt = t; memcpy(b->progressPos, pos, 12);
            return;
        }
    }

    int assisting = 0;
    {   // (2026-11-16) Follow me / Need backup (commo rose, drive.inc help_*): go to the player; there, stay round them and fight
        float hp[3]; int nearP = 0;
        if (!courier && !(job && bankJobs[i].escortOf) && help_target(i, pos, hp, &nearP)) {
            assisting = 1;
            if (nearP) {
                b->fwd = b->strafe = 0; b->why = "with the player (commo rose)";
                b->progressAt = t; b->progAt = t; memcpy(b->progressPos, pos, 12);
                b->turn = turn_input(soldier_yaw(soldier), atan2f(hp[0] - pos[0], hp[2] - pos[2]), 3.0f);
                help_use_gear(i, b, pos, hp, t);
                combat_tick(i, b, soldier, team);
                return;
            }
            b->why = "going to the player (commo rose)";
            if (dist2d(b->planTo, hp) > 6) { b->npts = 0; b->planAt = 0; }
            memcpy(b->target, hp, 12);
            if (dist2d(pos, hp) > 30) b->buttons |= BTN_SPRINT;
        }
    }
    // (2026-11-16) Get In!: a bot a human called to their vehicle goes there first, fighting or not, and boards it the same way.
    float gvp[3]; const char *gname = "";
    int calledK = courier || (job && bankJobs[i].escortOf)?-1:getin_target(i, gvp, &gname);
    // Leave package carriers and their escorts together. Other long trips may use the shared road network.
    int jobRide=job && !extra && bank_mode() && !bankJobs[i].roofGuard && bankJobs[i].action!=BANK_CHASE && !courier && !bankJobs[i].escortOf &&
        !bankJobs[i].since && !b->doorId && !b->brStage && t>=b->jobWalkUntil && dist2d(pos,b->target)>90;
    b->jobCar=NULL;
    if (calledK >= 0 || (!assisting && (jobRide || b->targetFlag >= 0 || (extra && jobs.mode==MJ_HOT)) && g_fight[i].state == CS_IDLE && !b->enemy)) {
        float vp[3]; const char *vname = "";
        int k = calledK >= 0 ? calledK : vehicle_to_take(i, pos, b->target, vp, &vname);
        if (calledK >= 0) { memcpy(vp, gvp, 12); vname = gname; }
        if (k >= 0 && b->takeVeh != vehicle_known_ptr(k)) b->takingAt = 0;
        if (calledK >= 0 && b->takingAt && t - b->takingAt > 12000) getin_stop(i, "E did nothing at its doors for 12 s");
        // (the tester 2026-11-07: "when I'm sitting still in a vehicle, they walk slowly towards the car and never enter"; no helicopter was boarded on foot all day) Within 3.5 m of the
        // centre a bot crept at a fifth of walking speed pressing E, and gave up after 4 s. Now: from 6 m it goes to a door - one of four points beside the vehicle (1.5 m out,
        // 2.4 for a helicopter, front and back of the middle), the nearest first, the next every 3 s - presses E from 2.5 m of it, and gives up after 12 s. It runs there.
        if (k >= 0 && b->takingAt && t - b->takingAt > 12000) {   // E did nothing at any door (full, locked): give up on it
            b->noVeh = vehicle_known_ptr(k); b->noVehUntil = t + 60000; b->takingAt = 0; k = -1;
            bot_outcome(i,"Boarding attempt timed out",t);
            static unsigned gl; if (gl++ < 60) H->log("drive: %s couldn't get into the %s after 12 s at its doors", (char *)player + OFF_PLAYER_NAME, vname);
        }
        if (k >= 0) {
            if(jobRide && calledK<0){
                b->jobCar=vehicle_known_ptr(k);
                memcpy(b->jobDest,b->target,12);
                b->jobRideUntil=t+90000;
            }
            int vair = name_is_air(vname);
            if (dist2d(pos, vp) < 6.0f && fabsf(pos[1] - vp[1]) < 3.5f) {   // (and on its level: a roof helicopter is overhead from the floors below)
                if (b->takingAt && b->takeVeh != vehicle_known_ptr(k)) b->takingAt = 0;   // (another vehicle: its own 12 s, nearest door first)
                b->progAt = t; b->exploreUntil = 0;   // (working at the doors is progress: the stuck rule left it alone)
                if (!b->takingAt) { b->takingAt = t; b->takeVeh = vehicle_known_ptr(k); vehicle_taken_note(); static unsigned logged; if ((logged++ & 3) == 0 || logged < 400) H->log("drive: %s takes the %s at %.0f %.0f", (char *)player + OFF_PLAYER_NAME, vname, vp[0], vp[2]); }
                float ep[3]; memcpy(ep, vp, 12);
                void *vv = vehicle_known_ptr(k); const float *m = vv ? vehicle_xf(vv) : NULL;
                if (m) {
                    float rx = m[0], rz = m[2], fx = m[8], fz = m[10], rl = sqrtf(rx * rx + rz * rz), fl = sqrtf(fx * fx + fz * fz);
                    if (rl > 0.1f && fl > 0.1f) {
                        rx /= rl; rz /= rl; fx /= fl; fz /= fl;
                        float side = vair ? 2.4f : 1.5f, along = vair ? 0.8f : 0.6f, pts[4][2]; int ord[4] = { 0, 1, 2, 3 };
                        for (int q = 0; q < 4; q++) { float sd = (q & 1) ? -side : side, al = (q & 2) ? -along : along; pts[q][0] = vp[0] + rx * sd + fx * al; pts[q][1] = vp[2] + rz * sd + fz * al; }
                        for (int a = 0; a < 4; a++) for (int z = a + 1; z < 4; z++) {
                            float da = (pts[ord[a]][0] - pos[0]) * (pts[ord[a]][0] - pos[0]) + (pts[ord[a]][1] - pos[2]) * (pts[ord[a]][1] - pos[2]);
                            float dz = (pts[ord[z]][0] - pos[0]) * (pts[ord[z]][0] - pos[0]) + (pts[ord[z]][1] - pos[2]) * (pts[ord[z]][1] - pos[2]);
                            if (dz < da) { int tq = ord[a]; ord[a] = ord[z]; ord[z] = tq; }
                        }
                        static int door[MAX_BOTS]; static ULONGLONG doorAt[MAX_BOTS];
                        if (t - b->takingAt < 100) { door[i] = ord[0]; doorAt[i] = t; }   // the nearest door first
                        else if (t - doorAt[i] > 3000) { int cur = 0; while (cur < 4 && ord[cur] != door[i]) cur++; door[i] = ord[(cur + 1) % 4]; doorAt[i] = t; }
                        ep[0] = pts[door[i]][0]; ep[2] = pts[door[i]][1];
                    }
                }
                float de = dist2d(pos, ep), yaw = soldier_yaw(soldier);
                float toDoor = atan2f(ep[0] - pos[0], ep[2] - pos[2]);
                float toCabin = atan2f(vp[0] - pos[0], vp[2] - pos[2]);
                float walking = wrap_pi(toDoor - yaw);
                b->turn = turn_input(yaw, de < 2.2f ? toCabin : toDoor, 3.5f);
                b->action = 0; b->pitch = 0;
                b->fwd = de > 0.7f ? cosf(walking) : 0; b->strafe = de > 0.7f ? g_strafeSign * sinf(walking) : 0;
                ULONGLONG phase = (t - b->takingAt) % 900;
                if (de < 2.0f && fabsf(wrap_pi(toCabin - yaw)) < 0.95f && phase >= 180 && phase < 570)
                    b->buttons |= BTN_INTERACT | BTN_EXIT;
                else b->buttons |= BTN_BOARD_RELEASE;
                b->why = "boarding at vehicle door";
                return;
            }
            if (dist2d(b->target, vp) > 2) {
                if(!jobRide || dist2d(b->planTo,vp)>3)b->npts=0;
                memcpy(b->target,vp,12);
            }
            if (dist2d(pos, vp) < 60.0f) b->buttons |= BTN_SPRINT;   // (runs to it)
            // (the tester 2026-11-07: "there are choppers on roofs, make bots route there - stairs inside the buildings, sometimes knife windows") The planner takes it there over the
            // grid and the learned routes (stairs, lifts and glass included). A helicopter 4 m+ above the bot: watched, below.
            if (vp[1] - pos[1] > 4.0f) { void *rv = vehicle_known_ptr(k); if (b->roofVeh != rv) { b->roofVeh = rv; b->roofSince = t; b->roofAt = 0; memcpy(b->roofPos, vp, 12); } }
            else b->roofVeh = NULL;
        } else { b->takingAt = 0; b->roofVeh = NULL; }
    } else b->roofVeh = NULL;

    // Unsticking: back off and strafe for a moment, then replan.
    // Unsticking: back up and away to the roomier side for most of it, then sidestep; then plan again. (Backing up used to
    // pin headings - that was the turn-across-0 lock, fixed in turn_input.)
    if (t < b->unstickUntil) {
        b->why = "unstick";
        b->turn = 0;
        b->fwd = b->unstickUntil - t > 400 ? -1.0f : 0.0f;
        b->strafe = b->unstickStrafe;
        if (t < g_mx[i].vaultUntil) { b->fwd = 1; b->strafe = 0; if (t < g_mx[i].jumpUntil) { b->buttons |= BTN_JUMP; b->action = PP_ACT_JUMP; } }
        return;
    }
    // Escaping a spot it got stuck at three times: walk to a point 8 - 12 m back the way it came first.
    if (b->escapeUntil && t < b->escapeUntil && dist2d(pos, b->escape) > 2) memcpy(b->target, b->escape, 12);   // (targetFlag kept: changing it re-plans every frame)
    else if (b->escapeUntil) { b->escapeUntil = 0; b->npts = 0; b->planAt = 0; }

    if(b->retreatUntil){
        if(t<b->retreatUntil && !b->enemy && !b->doorId && !b->doorCross &&
           !b->openingUntil && !b->brStage && !b->takingAt && !(b->buttons&BTN_INTERACT) &&
           g_fight[i].state==CS_IDLE && t>=g_mx[i].vaultUntil &&
           dist2d(pos,b->retreat)>.5f && dist2d(pos,b->retreat)<3 &&
           fabsf(pos[1]-b->retreat[1])<.65f && foot_connector(pos,b->retreat)){
            steer_towards(b,soldier,b->retreat);b->buttons&=~BTN_SPRINT;
            b->why="stepping clear to replan";return;
        }
        b->retreatUntil=0;
    }
    // At the assigned cover point, face outwards. Never let a sidestep,
    // route retry, or stale retained path drag the soldier back out.
    if(!job && !extra && !assisting && !b->takingAt && !b->doorId && !b->brStage &&
       !b->openingUntil && !b->doorCross && b->targetFlag>=0 && b->targetFlag<g_cpCount &&
       g_fi[b->targetFlag].ok && b->millAt>t && fabsf(pos[1]-b->target[1])<.95f &&
       dist2d(pos,b->target)<2.45f && in_area(pos,g_fi+b->targetFlag,.85f) &&
       fabsf(pos[1]-g_fi[b->targetFlag].pos[1])<1.65f &&
       (dist2d(pos,b->target)<.6f || foot_connector(pos,b->target))){
        b->wp=b->npts;b->fwd=b->strafe=0;
        b->buttons&=~BTN_SPRINT;
        const float *center=g_fi[b->targetFlag].pos;
        float yaw=atan2f(pos[0]-center[0],pos[2]-center[2]);
        b->turn=turn_input(soldier_yaw(soldier),yaw+.65f*sinf((float)(t%20000)*.001256637f),1.7f);
        b->why="defending capture position";
        b->progressAt=b->idleAt=b->progAt=t;
        combat_tick(i,b,soldier,team);
        if(!b->enemy)ammo_trip(i,b,soldier,team,t);
        return;
    }
    check_walk_loop(i,b,pos,t);
    // Check before crowd separation and door handling can consume the tick.
    static struct { float from[3]; ULONGLONG since, next; } wallWatch[MAX_BOTS];
    if(wallWatch[i].since<=b->spawnAt || dist2d(pos,wallWatch[i].from)>2.4f ||
       fabsf(pos[1]-wallWatch[i].from[1])>1.25f || b->enemy){
        wallWatch[i].since=t; memcpy(wallWatch[i].from,pos,12);
    } else if(t>wallWatch[i].since+3000 && t>=wallWatch[i].next){
        wallWatch[i].next=t+750+(b->seed%250);
        const float *blockedTarget=b->wp>=0 && b->wp<b->npts
            ? b->path+3*b->wp : b->target;
        if(stalled_wall(i,b,pos,blockedTarget,t)){
            wallWatch[i].since=t;
            // Leave this frame stationary. The rejected direction must not
            // survive through the movement fallback below.
            b->fwd=b->strafe=b->turn=0;
            b->buttons &= ~BTN_SPRINT;
            if(!b->brStage)b->why="replanning around a wall";
            return;
        }
    }
    if (!b->doorId) {
        ULONGLONG before=b->planAt;
        plan_foot(i,b,pos);
        // Do not replay a short dead end immediately above or below a
        // flag. Keep real stair approaches, including paths leading away.
        if(b->npts>0 && b->planAt!=before && b->targetFlag>=0 && !job && !extra &&
           !assisting && !b->takingAt && !b->openingUntil && !b->doorCross &&
           t>=b->fixedDetourUntil && t>=b->trailRetryAt && dist2d(pos,b->target)<16 &&
           fabsf(pos[1]-b->target[1])>2.5f && g_nav && !g_navBuilding){
            const float *end=b->path+3*(b->npts-1);
            if(dist2d(end,pos)<5 && dist2d(end,b->target)<12 && fabsf(pos[1]-end[1])<1.1f &&
               fabsf(end[1]-b->target[1])>2.35f){
                b->wp=b->npts=0;b->planAt=0;b->route=b->lroute=-1;resume_drop(i);
                b->fixedDetourUntil=t+4800;b->trailRetryAt=t+11000;
                b->fwd=b->strafe=0;b->why="finding the flag floor";return;
            }
        }
        if(b->planAt && b->planAt!=before && b->npts>=2 && !g_stopgapRoute[i]){
            // Recorded trails bypass the grid. Check their one-way exits
            // before reserving a flank or saving a resume point.
            if(g_nav && !g_navBuilding && t>=b->fixedDetourUntil){
                for(int k=1;k<b->npts;k++){
                    const float *q=b->path+3*k,*a=q-3;
                    if(a[1]-q[1]<1.8f || a[1]-q[1]>4.1f || dist2d(a,q)>3.3f ||
                       !nav_drop_blocked(ray_cast,a,q))continue;
                    nav_end_approach();nav_cancel_path(i);resume_drop(i);
                    b->fixedDetourUntil=t+15000;b->npts=b->wp=0;b->route=b->lroute=-1;
                    b->planAt=0;b->fwd=b->strafe=0;b->why="checking another floor";
                    return;
                }
            }
            nav_commit_approach(b->path,b->npts);
            if(nav_approach_side()){
                static unsigned noted;
                if(noted++<100)H->log("approach: bot %d team %d preferred side %d from %.1f %.1f %.1f to %.1f %.1f %.1f, %d points, saved %d learned %d",
                    i,team,nav_approach_side(),pos[0],pos[1],pos[2],b->target[0],b->target[1],b->target[2],b->npts,b->route,b->lroute);
            }
        }
        nav_end_approach();
    }
    if (tdm_mode() && b->wp>=0 && b->wp<b->npts && !tdm_segment_inside(pos,b->path+3*b->wp)) {
        b->npts=b->wp=0;resume_drop(i);nav_cancel_path(i);b->planAt=0;
    }
    if (b->wp>=0 && b->wp<b->npts && nav_fixed_wall_blocks(pos,b->path+3*b->wp)) {
        // An older recorded trail can cut across a barred partition even after the grid is repaired.
        b->fixedDetourUntil=t+8000;b->npts=b->wp=0;b->route=b->lroute=-1;
        b->planAt=0;resume_drop(i);
    }
    if(!assisting && b->crowdSample>b->spawnAt && t>b->crowdSample+6500 && t>b->approachAfter &&
       !b->enemy && !b->takingAt && !b->doorId && !b->openingUntil && !b->escapeUntil && b->targetFlag>=0 &&
       b->wp>=0 && b->wp<b->npts){
        b->approachAfter=t+14000;
        const float *block=NULL;
        for(int j=0;j<H->botCount;j++){
            Bot *mate=g_bot+j;
            if(i==j || !mate->alive || !mate->player || mate->inVehicle || mate->targetFlag!=b->targetFlag ||
               FIELD(mate->player,OFF_PLAYER_TEAM,int)!=team || fabsf(mate->lastPos[1]-pos[1])>2 ||
               mate->crowdSample<=mate->spawnAt || t<mate->crowdSample+4500)continue;
            float gap=dist2d(pos,mate->lastPos);
            if(gap>=4.5f && gap<14 && dist2d(mate->lastPos,b->target)<dist2d(pos,b->target)){block=mate->lastPos;break;}
        }
        if(block){
            int ri=-1;float alt[BRAIN_PATH_MAX*3];
            int n=routes_pick_approach(pos,b->target,alt,BRAIN_PATH_MAX,&ri,b->route,block);
            if(n>1){
                nav_cancel_path(i);resume_drop(i);memcpy(b->path,alt,n*12);b->wp=0;b->npts=n;
                b->route=ri;b->lroute=-1;b->planAt=t;b->crowdSample=t;
                radio_line(b,"Taking another approach to the same flag.");
            }
        }
    }
    resume_note(i, b);
    if (b->roofVeh && t >= b->roofAt) {   // roof helicopter: does the plan reach its roof? Logged now and then; no way up after 25 s - left alone for 3 min, and the map noted for a drawn route
        b->roofAt = t + 8000;
        const float *end = b->npts ? &b->path[(b->npts - 1) * 3] : NULL;
        int up = end && fabsf(end[1] - b->roofPos[1]) < 4 && dist2d(end, b->roofPos) < 10;
        static unsigned rl; if (rl++ < 200) H->log("roofheli: %s to the %s %.0f m up at %.0f %.0f: %s (%d waypoints, the plan ends %.1f m below it, %.0f m from it)", (char *)player + OFF_PLAYER_NAME,
            vehicle_name(b->roofVeh), b->roofPos[1] - pos[1], b->roofPos[0], b->roofPos[2], up ? "the route reaches its roof" : end ? "the route doesn't reach the roof" : "no route", b->npts,
            end ? b->roofPos[1] - end[1] : 0.0f, end ? dist2d(end, b->roofPos) : 0.0f);
        if (!up && t - b->roofSince > 25000) {
            b->noVeh = b->roofVeh; b->noVehUntil = t + 180000; b->roofVeh = NULL; b->npts = 0; b->planAt = 0;
            static char said[96]; if (strcmp(said, g_levelKey)) { snprintf(said, sizeof said, "%s", g_levelKey); H->log("roofheli: on %s bots find no way up to a roof helicopter - walk or draw a route from the street to the roof (the bots learn it)", g_levelKey); }
        }
    }
    const float *aim = b->target;
    // (2.2 m: at 1.6 bots circled points they had all but reached, flipping left / right.) And on the same floor: in
    // Downtown's garage the route ran along the level below - bots "reached" each point from the floor above it, then
    // walked into the walls up there (the tester, 2026-10-25). A point more than 2.2 m above / below isn't reached yet.
    while(b->wp<b->npts){
        const float *step=b->path+3*b->wp;
        float rise=fabsf(pos[1]-step[1]);
        // A moving soldier can miss the centre by a body width.
        // Accept the corner only when the next leg is on this floor
        // and walkable from here. Do not cut through a door or stair.
        if(dist2d(pos,step)>=.75f || rise>=1.1f){
            if(rise<.48f && dist2d(pos,step)<1.65f && b->wp+1<b->npts &&
               fabsf(step[4]-pos[1])<.55f && dist2d(step,step+3)<9 &&
               !b->doorId && !b->doorCross && !b->brStage && !b->openingUntil &&
               !nav_fixed_wall_blocks(pos,step+3) && foot_connector(pos,step+3)){
                b->wp++;continue;
            }
            break;
        }
        // A landing directly overhead is still a different surface.
        if(rise>.55f && !foot_connector(pos,step))break;
        b->wp++;
    }
    int recoveringLoop= t<walkHistory[i].cool;
    int gradeLock=b->wp>=0 && b->wp<b->npts && on_stairs(b,pos);
    // Look ahead: when the point after the next one is in plain view (body-wide, knee and chest), head for it instead -
    // round corners smoothly rather than walking out to each route point and turning there. Every 300 ms.
    if (!recoveringLoop && !gradeLock && !b->doorId && !b->openingUntil && !b->brStage && b->npts && b->wp + 1 < b->npts && t >= b->lookAheadAt && dist2d(pos, &b->path[b->wp * 3]) < 6) {
        b->lookAheadAt = t + (rush?130:300);
        if(rush && !b->doorId && !b->openingUntil && !b->brStage){
            // Cut only clear, continuous stretches on this floor.
            int end=b->wp+5;
            if(end>=b->npts)end=b->npts-1;
            for(int k=end;k>b->wp+1;k--){
                const float *q=b->path+3*k;
                if(dist2d(pos,q)>16 || !same_grade(pos,b->path+3*b->wp,k-b->wp+1))continue;
                if(foot_connector(pos,q) && floor_continuous(pos,q) && nav_segment_clear(ray_cast,pos,q)){
                    b->wp=k-1;break;
                }
            }
        }
        const float *nx = &b->path[(b->wp + 1) * 3];
        const float *corner=&b->path[3*b->wp]; float ahead[3];
        if ((dist2d(pos,nx)<14 && same_grade(pos,corner,2) && foot_connector(pos,nx)) ||
            (passed_on_grade(pos,corner,nx,1.25f,0.95f,2.5f,0.85f,ahead) && foot_connector(pos,ahead)))
            b->wp++;
    }
    {   // (the tester 2026-11-12, earlier prototype, ported 2026-11-15: "make sure bots stick to routes") pushed off it (a fight, a crowd, a wall): back onto the
        // route at the point it is nearest to among the next ones (40 m along at most) when that point is in plain view - not back to a point it
        // already passed. Far off it (15 m+) with no clear line back for 3 s: planned again, which goes back onto the route it was on (resume_route).
        static ULONGLONG rejoinAt[MAX_BOTS], offSince[MAX_BOTS]; static unsigned rejoins, offReplans;
        if (b->npts && b->wp < b->npts && t >= rejoinAt[i] && ((H->frame + (unsigned)i) & 15) == 0) {
            rejoinAt[i] = t + 400;
            int nk = b->wp; float nd = dist2d(pos, &b->path[b->wp * 3]), along = 0;
            for (int k = b->wp + 1; k < b->npts && k < b->wp + 16; k++) {
                along += dist2d(&b->path[(k - 1) * 3], &b->path[k * 3]); if (along > 40) break;
                const float *q = &b->path[k * 3]; float d = dist2d(pos, q);
                if (d < nd - 1.0f && fabsf(q[1] - pos[1]) < 2.2f) { nd = d; nk = k; }
            }
            if (!recoveringLoop && !gradeLock && !b->doorId && !b->openingUntil && !b->brStage && nk > b->wp &&
                same_grade(pos,b->path+3*b->wp,nk-b->wp+1) && foot_connector(pos, &b->path[nk * 3])) { b->wp = nk; rejoins++; }
            const float *w = &b->path[b->wp * 3];
            float gap=dist2d(pos,w);
            int stacked=gap<5 && fabsf(pos[1]-w[1])>.70f+.82f*gap && !foot_connector(pos,w);
            if (g_fight[i].state == CS_IDLE && !b->doorId && !b->openingUntil &&
                (stacked || (gap>15 && !nav_segment_clear(ray_cast,pos,w)))) {
                if (!offSince[i]) offSince[i] = t;
                else if (t - offSince[i] > (stacked?750:3000)) {
                    offSince[i] = 0; offReplans++;
                    if(stacked){
                        b->fixedDetourUntil=t+10000;
                        b->trailRetryAt=t+11000;
                        resume_drop(i);nav_cancel_path(i);
                    }
                    b->npts = 0; b->planAt = 0;
                    static unsigned ol; if (ol++ < 60) H->log("route: %s is %.0f m off its route with no way straight back - joins one again (%u rejoins, %u re-plans so far)", (char *)player + OFF_PLAYER_NAME, dist2d(pos, w), rejoins, offReplans);
                }
            } else offSince[i] = 0;
        }
    }
    if (b->npts && b->wp < b->npts) aim = &b->path[b->wp * 3];
    // No route (still being planned, or none found): walking straight at the target is what ran bots into walls after
    // a retarget. Use the direct line only if it stays walkable. While planning, try a nearby open passage.
    int hold = 0;
    if (b->npts && b->wp < b->npts) b->noRouteSince = 0;
    else if(g_nav && !g_navBuilding &&
            (job || dist2d(pos,b->target)>.45f || fabsf(pos[1]-b->target[1])>.45f)){
        // Even a short objective move can point through a partition.
        // Check clearance before using the direct movement fallback.
        if (!b->noRouteSince) b->noRouteSince = t;
        if(dist2d(b->directFrom,pos)>.65f || fabsf(b->directFrom[1]-pos[1])>.35f ||
           dist2d(b->directTo,b->target)>.45f || fabsf(b->directTo[1]-b->target[1])>.35f)
            b->directAt=b->waitDirAt=0;
        if(t>=b->directAt){
            memcpy(b->directFrom,pos,12);memcpy(b->directTo,b->target,12);
            b->directAt=t+(rescue_mode()?120:250);
            b->directOk=dist2d(pos,b->target)<3 ? foot_connector(pos,b->target) :
                nav_direct_route(g_nav,ray_cast,pos,b->target) && floor_continuous(pos,b->target);
        }
        hold = !b->directOk;
    }
    // Waiting for its route (63 bots share one planner: after a flag changes hands 30 requests queue up and bots stood
    // "waiting for a route" for seconds - the tester 2026-10-26: "they just stay still and do nothing"): walk meanwhile the open
    // way that points most towards the target - 12 rays at knee and chest height (6 m), floor 3 m out, no drop - looked
    // at every 600 ms. The planned route takes over when it arrives.
    float waitAim[3];
    // Walking speculatively while a search is pending changes its origin
    // and sends agents back underneath stacked goals. Await the path.
    if (hold && t>=b->fixedDetourUntil && fabsf(pos[1]-b->target[1])<=1.25f &&
        nav_path_state(i,NULL)==0 && dist2d(pos,b->target)>=12) {
        if (t >= b->waitDirAt) {
            b->waitDirAt = t + 600;
            float best = -1e9f, want = atan2f(b->target[0] - pos[0], b->target[2] - pos[2]);
            b->waitDirOk = 0;
            for (int k = 0; k < 12; k++) {
                float a = want + (k / 2 + (k & 1 ? 1 : 0)) * 0.5236f * (k & 1 ? 1 : -1), dx = sinf(a), dz = cosf(a), clear = 6, h[3];
                if (fabsf(wrap_pi(a - want)) > 1.6f) continue;   // (not away from the target)
                for (int hgt = 0; hgt < 2; hgt++) {
                    float c0[3] = { pos[0], pos[1] + (hgt ? 1.3f : 0.5f), pos[2] }, c1[3] = { pos[0] + dx * 6, c0[1], pos[2] + dz * 6 };
                    if (ray_cast(c0, c1, h, NULL)) clear = fminf(clear, dist2d(c0, h));
                }
                if (clear < 2.5f) continue;
                float f0[3] = { pos[0] + dx * 3, pos[1] + 1.0f, pos[2] + dz * 3 }, f1[3] = { f0[0], pos[1] - 1.5f, f0[2] };
                if (!ray_cast(f0, f1, h, NULL) || h[1] > pos[1] + 0.6f) continue;
                float step[3] = {pos[0] + dx * 4, pos[1], pos[2] + dz * 4};
                if (!nav_segment_clear(ray_cast, pos, step) || !floor_continuous(pos, step)) continue;
                float score = clear + 5.0f * cosf(wrap_pi(a - want));
                if (score > best) { best = score; b->waitDir = a; b->waitDirOk = 1; }
            }
        }
        if (b->waitDirOk) {
            waitAim[0] = pos[0] + sinf(b->waitDir) * 4; waitAim[1] = pos[1]; waitAim[2] = pos[2] + cosf(b->waitDir) * 4;
            aim = waitAim; hold = 0; b->why = "heading out while its route is planned";
        }
    }
    if(!hold && !assisting && !b->enemy && g_fight[i].state==CS_IDLE &&
       walk_descent(i,b,soldier,pos,t)){
        if(!courier)combat_tick(i,b,soldier,team);
        return;
    }
    if (!b->doorId && !b->openingUntil && ladder_tick(i,b,soldier,pos,t)) { b->progressAt=b->progAt=t; return; }
    if (lift_ride(b, soldier, pos, t, 0)) {
        b->brStage = 0;
        b->idleAt = b->progAt = b->progressAt = t;
        memcpy(b->progressPos, pos, 12);
        return;
    }
    if (g_fight[i].state == CS_IDLE && !b->enemy) {
        if(!gradeLock && !assisting && !courier && !b->doorId && !b->openingUntil && !b->brStage && !b->takingAt &&
           !(b->buttons & BTN_INTERACT) && !b->doorCross && !b->poolSince &&
           crowd_step(i,b,soldier,team,pos,hold?b->target:aim,hold,t))return;
        if (!b->openingUntil && !b->brStage && mapped_door_tick(b,soldier,pos,aim,t)) return;
        int rising=pos[1]>220 && b->target[1]>pos[1]+1.6f && !hold &&
            !strcmp(g_levelKey,"mp_downtown_Heist0") && on_stairs(b,pos) &&
            dist2d(pos,aim)<4 && heist_lane(pos,aim);
        const float *opening=(rising || (gradeLock && !b->openingUntil && foot_connector(pos,aim)))?NULL:wall_opening(b,pos,hold || aim==waitAim ? b->target : aim,t);
        if(opening && !b->openingUntil && mapped_door_tick(b,soldier,pos,opening,t))return;
        if (opening) { aim=opening; hold=0; b->why="walking through doorway"; }
    }
    // A door or pane in the way: open / break it before walking on (unless an enemy needs shooting first).
    if (b->brStage || ((!hold || !rescue_mode()) && !b->doorId && !b->openingUntil && !(gradeLock && foot_connector(pos,aim)) && breach_start(b, pos, aim, t))) {
        if(!rush)combat_tick(i, b, soldier, team);
        if (!b->enemy) { b->why = "door / pane"; breach_tick(b, soldier, t); b->progressAt = t; memcpy(b->progressPos, pos, 12); return; }
        b->brStage = 0;
    }
    if (!hold && !assisting && !b->openingUntil && !b->brStage && b->wp<b->npts && g_fight[i].state==CS_IDLE && !on_stairs(b,pos))
        aim=foot_passing_room(i,b,team,pos,aim,t);
    if(!hold && gradeLock && !assisting && !courier && !b->takingAt &&
       !(b->buttons&BTN_INTERACT) && stair_queue(i,b,team,pos,aim,t))return;
    steer_towards(b, soldier, aim);
    if (pool_exit(b, soldier, pos, t)) { b->why = b->poolWet ? "climbing out of water" : "leaving a depression"; b->progressAt = t; memcpy(b->progressPos, pos, 12); return; }
    if (parachute_tick(i, b, soldier, pos, t)) { b->why = "approaching jump-off point"; b->progressAt = t; memcpy(b->progressPos, pos, 12); return; }   // off a roof / falling
    // Just spawned: turn to face the way first (up to 1.2 s), then walk - no walking off backwards or sideways.
    if (b->spawnAt && t - b->spawnAt < 1200 && fabsf(wrap_pi(atan2f(aim[0] - pos[0], aim[2] - pos[2]) - soldier_yaw(soldier))) > 0.5f) { b->fwd = 0; b->strafe = 0; }
    // Walking: keep off a wall at the side (1 m rays at chest height, 45 degrees off the way it goes, every 100 ms) -
    // a sidestep away from the nearer one.
    if (!hold && !gradeLock && !b->openingUntil && b->fwd > 0.5f && g_fight[i].state == CS_IDLE) {
        if (t >= b->sideAt) {
            b->sideAt = t + 100;
            float yaw = soldier_yaw(soldier), c[3] = { pos[0], pos[1] + 1.2f, pos[2] }, h[3], nudge = 0;
            for (int s = -1; s <= 1; s += 2) {
                float a = yaw + s * 0.785398f, e[3] = { c[0] + sinf(a) * 1.0f, c[1], c[2] + cosf(a) * 1.0f };
                if (ray_cast(c, e, h, NULL)) nudge -= s * (1.0f - dist2d(c, h));
            }
            float landing[3];
            b->sideNudge=nudge;
            b->sideFloorOk=nudge!=0 && walk_side(pos,yaw+(nudge>0?1.5708f:-1.5708f),1,landing);
        }
        if (b->sideNudge != 0 && b->sideFloorOk) b->strafe = fmaxf(-1, fminf(1, b->strafe + g_strafeSign * b->sideNudge * 1.5f));
    }
    // (Spacing steer, 2026-10-26: teammates within 4 m pushed it sideways and one ahead made it walk - taken out the same
    // day: the sideways push stopped the sprint (sprint needs strafe under 0.35) and the tester saw slow, hesitant bots. Bunching
    // is now handled where routes are picked: different learned routes per bot, busy ones cost more.)
    b->routeWaiting=hold && !assisting && !b->doorCross &&
        !(g_camp[i].flag>=0 && g_camp[i].arrived) &&
        (dist2d(pos,b->target)>4 || fabsf(pos[1]-b->target[1])>1.6f);
    if (hold) { b->why = "waiting for a route"; b->fwd = 0; b->strafe = 0; b->turn = 0; b->progressAt = t; memcpy(b->progressPos, pos, 12); }   // (no staring at the target through a wall)
    // Steering normalizes both axes. Clearing only forward left a full
    // lateral command when the destination was beside the soldier.
    if (b->targetFlag >= 0 && dist2d(pos,b->target)<1.5f &&
        fabsf(pos[1]-b->target[1])<1.3f && b->wp>=b->npts){
        b->fwd=b->strafe=0;
        b->buttons&=~BTN_SPRINT;
    }
    if(courier && bankJobs[i].haul && bankJobs[i].escapeDest[1]>200 &&
       !strcmp(g_levelKey,"mp_downtown_Heist0") && !b->doorId && !b->brStage)
        runner_fire(i,b,soldier,team);
    if(!courier || defendRun){
        if(!courier && !(job && (rescue_mode() || bankJobs[i].escortOf)))camp_hold(i, b, soldier, pos);
        combat_tick(i, b, soldier, team);
    }
    if (!courier && !(job && (rescue_mode() || bankJobs[i].escortOf)) && !assisting && ammo_trip(i,b,soldier,team,t)) {
        b->progressAt = b->idleAt = b->progAt = t;
        memcpy(b->progressPos,pos,12); return;
    }
    b->onFootRoute = !hold && !assisting && !b->enemy && g_fight[i].state==CS_IDLE &&
        g_gear[i].kind==GS_NONE && !b->doorId && !b->openingUntil && !b->takingAt &&
        !b->brStage && !b->seatedSince;
    movement_tick(i, b, soldier, aim);
    if(rush && b->onFootRoute && b->fwd>.55f && fabsf(b->turn)<.85f &&
       fabsf(b->strafe)<.65f && dist2d(pos,b->target)>3 &&
       !(b->buttons & (BTN_CROUCH|BTN_INTERACT|BTN_FIRE|BTN_ZOOM)) && t>=g_mx[i].vaultUntil){
        b->fwd=1;b->buttons|=BTN_SPRINT;
    }   // vault / jump low obstacles, sprint on long runs

    // Preserve precise stair and doorway steering. On open ground handle
    // a nearby soldier before treating slow movement as a static obstacle.
    // Someone right in front (The Block's playground: a knot of bots pushing into each other, each "stuck" and blocking
    // grid links for the rest): step round them instead - not a wall, not a stuck spot.
    int crowded = 0;
    // Never override a deliberate stop, interaction or stair alignment.
    if(hold || gradeLock || b->doorId || b->brStage || b->takingAt || b->doorCross || b->openingUntil || b->enemy ||
       g_fight[i].state!=CS_IDLE || (b->buttons&BTN_INTERACT)){
        b->crowdSince=b->pushUntil=0;
    }
    else if(t<b->pushUntil){
        float yaw=soldier_yaw(soldier);
        float ahead[]={pos[0]+1.2f*sinf(yaw),pos[1],pos[2]+1.2f*cosf(yaw)};
        if(foot_connector(pos,ahead)){
            b->strafe=0;b->fwd=1;b->buttons|=BTN_SPRINT;
        }else{
            b->pushUntil=0;b->fwd=b->strafe=0;b->buttons&=~BTN_SPRINT;
        }
        b->crowdSince=0;
    }
    else if (b->fwd > 0.3f && t >= g_mx[i].vaultUntil) {
        float yaw = soldier_yaw(soldier), fx = sinf(yaw), fz = cosf(yaw);
        for (int j = 0; j < g_playerCount; j++) {
            void *s2 = bot_soldier(g_players[j]);
            if (!s2 || s2 == soldier) continue;
            const float *q = soldier_pos(s2);
            float rx = q[0] - pos[0], rz = q[2] - pos[2], along = rx * fx + rz * fz, side = rx * fz - rz * fx;
            if (along > 0 && along < 1.5f && fabsf(side) < 0.9f && fabsf(q[1] - pos[1]) < 1.5f) {
                float sign=side>.15f?-1.f:1.f,landing[3];
                if(t>=b->passCheck || fabsf(wrap_pi(yaw-b->passYaw))>.32f){
                    b->passCheck=t+140;b->passYaw=yaw;
                    if(!crowd_landing(soldier,pos,yaw+sign*1.06f,1.25f,landing)){
                        sign=-sign;
                        if(!crowd_landing(soldier,pos,yaw+sign*1.06f,1.25f,landing))sign=0;
                    }
                    b->passSign=sign;
                }
                b->strafe=b->passSign*g_strafeSign*.9f;
                b->fwd=b->passSign?.5f:0;
                b->buttons&=~BTN_SPRINT;
                if(!b->crowdSince || dist2d(pos,b->crowdPos)>=1){
                    b->crowdSince=t;memcpy(b->crowdPos,pos,12);
                }else if(t-b->crowdSince>1200){
                    if(b->pushAt && t-b->pushAt<6000 && dist2d(pos,b->pushPos)<1.6f &&
                       fabsf(pos[1]-b->pushPos[1])<.6f){
                        // A push already failed here. Back out to a free
                        // anchor and replan locally without blocking allies.
                        for(int k=0;k<5;k++){
                            float a=yaw+(k%2?-1:1)*(1.65f+.72f*(k/2));
                            if(!crowd_landing(soldier,pos,a,2.f,landing))continue;
                            memcpy(b->retreat,landing,12);b->retreatUntil=t+1350;break;
                        }
                        if(g_nav && !g_navBuilding){
                            nav_walk_loop(i,g_nav,q);
                            b->fixedDetourUntil=t+6000;
                            b->wp=b->npts=0;b->route=b->lroute=-1;
                            b->planAt=b->directAt=g_planDeferAt[i]=0;
                            resume_drop(i);nav_cancel_path(i);
                        }
                        b->pushAt=0;b->fwd=b->strafe=0;
                        b->why="replanning around crowd";
                        static unsigned retries;
                        if(retries++<80)H->log("crowd: %s replans at %.1f %.1f %.1f, free landing %d",
                            (char *)player+OFF_PLAYER_NAME,pos[0],pos[1],pos[2],b->retreatUntil>t);
                    }else{
                        memcpy(b->pushPos,pos,12);b->pushAt=t;b->pushUntil=t+750;
                    }
                    b->crowdSince=0;
                }
                crowded=1;
                break;
            }
        }
    }
    if (crowded) {}
    else if (!hold && !b->enemy && g_fight[i].state==CS_IDLE &&
             !b->doorId && !b->doorCross && !b->openingUntil && !b->brStage &&
             !b->takingAt && !(b->buttons&BTN_INTERACT) && t>=g_mx[i].vaultUntil &&
             t<b->slideUntil && dist2d(aim,b->bypassGoal)<.6f &&
             fabsf(aim[1]-b->bypassGoal[1])<.5f && dist2d(pos,b->bypass)>.45f &&
             foot_connector(pos,b->bypass)){
        steer_towards(b,soldier,b->bypass); b->buttons&=~BTN_SPRINT;
        b->why="going around obstruction";
    }
    else if (!hold && (fabsf(b->fwd)>.8f || fabsf(b->strafe)>.8f) &&
             !b->enemy && !b->doorId && !b->doorCross && !b->openingUntil &&
             !b->brStage && !b->takingAt && !(b->buttons&BTN_INTERACT) &&
             g_fight[i].state==CS_IDLE && t>=g_mx[i].vaultUntil) {
        b->slideUntil=0;
        float heading=atan2f(aim[0]-pos[0],aim[2]-pos[2]);
        const float *v = (const float *)((char *)soldier + OFF_SOLDIER_VELOCITY);
        float speed = sqrtf(v[0] * v[0] + v[2] * v[2]);
        if (speed > 1.4f) b->slowSince = 0;
        else if (!b->slowSince) b->slowSince = t;
        else if (t - b->slowSince > 1000 && !scrape_wall_ahead(pos, heading)) b->slowSince = 0;
        else if (t - b->slowSince > 1000) {
            int repeated = b->scrapeAt && t - b->scrapeAt < 10000 &&
                dist2d(pos, b->scrapePos) < 2 && fabsf(pos[1] - b->scrapePos[1]) < 1;
            b->scrapeAt=t;memcpy(b->scrapePos,pos,12);b->slowSince=0;
            int bypass=!repeated && walk_bypass(pos,aim,b->bypass);
            b->buttons&=~BTN_SPRINT;
            if(bypass){
                memcpy(b->bypassGoal,aim,12);b->slideUntil=t+1250;
                steer_towards(b,soldier,b->bypass);
                b->why="going around obstruction";
            }else{
                b->strafe=b->fwd=0;
                if(!stalled_wall(i,b,pos,aim,t)){
                    if(g_nav && !g_navBuilding)nav_walk_loop(i,g_nav,aim);
                    bank_clear_plan(i,b);b->fixedDetourUntil=t+5000;
                }
            }
            b->slides++;
            static unsigned logged;
            if (logged++ < 30) H->log("move: %s was scraping a wall at %.0f %.0f %.0f (%.1f m/s) - %s", (char *)player + OFF_PLAYER_NAME, pos[0], pos[1], pos[2], speed, bypass ? "clear two-leg bypass" : "replanning");
        }
    }

    // Progress check: wanting to move but under 0.8 m in 2 s = stuck.
    if (t - b->progressAt >= 2000) {
        float moved = dist2d(pos, b->progressPos);
        if (b->stuckSpot >= 0 && g_learn && moved > 3) { bl_note_result(g_learn, b->stuckSpot, 1, 0, (long)time(NULL)); b->stuckSpot = -1; }
        // Frozen: turning hard but the heading did not change (seen on ladders / mid-vault: yaw locked at 0).
        int frozen = fabsf(b->turn) > 0.5f && fabsf(wrap_pi(soldier_yaw(soldier) - b->progressYaw)) < 0.05f && !g_fight[i].locked;   // [combat.inc hook] a locked heading is not a stuck spot
        // Not while fighting / in cover (side-steps and holding still are meant), not while waiting for a route.
        // Crowd recovery has its own progress timer. Do not teach the
        // shared grid that a temporary queue is a permanent obstruction.
        int busy = crowded || t<b->pushUntil || g_fight[i].state != CS_IDLE || b->enemy || hold;
        if (!busy && moved < 0.8f && (fabsf(b->fwd) + fabsf(b->strafe) > 0.5f || frozen) && dist2d(pos, b->target) > 3) {
            float yaw = soldier_yaw(soldier), h[2] = { sinf(yaw), cosf(yaw) };
            if (g_learn) {
                if (b->stuckSpot >= 0) bl_note_result(g_learn, b->stuckSpot, 0, 0, (long)time(NULL));
                b->stuckSpot = bl_note_stuck(g_learn, BL_FOOT, pos, h, (long)time(NULL));
            }
            bot_block_towards(pos[0], pos[1], pos[2], aim[0], aim[2]);
            // (nav_repair_around was tried here 2026-10-25: it dropped staircase links where crowds stood - stairs to
            // Code Blue's upper floors went, leaving 1100-node islands. Not used.)
            if (b->route >= 0) { route_note_stuck(b->route); b->route = -1; }
            // stuck here again and again (a learned spot): follow a route a human walked out of it, if one passes by
            if (!courier && t>=b->fixedDetourUntil && g_learn && b->stuckSpot >= 0 && g_learn->spots[b->stuckSpot].seen >= 3 && t >= b->trailRetryAt) {
                int count = human_route_pick(pos, b->target, b->path, BRAIN_PATH_MAX);
                if (count) {
                    // Give the reachable trail a chance before backing out or picking the same trail again.
                    nav_cancel_path(i);
                    b->planAt = b->progressAt = t; b->npts = count; b->wp = 0; b->lroute = -1;
                    b->trailRetryAt = t + 10000; b->slowSince = b->slideUntil = 0;
                    memcpy(b->planTo, b->target, sizeof b->planTo);
                    memcpy(b->progressPos, pos, sizeof b->progressPos);
                    b->progressYaw = yaw; b->why = "rejoining a foot route";
                    return;
                }
            }
            b->unstickUntil = t + 1300 + (b->seed % 500);
            movement_unstick(i, b, t);
            {   // the roomier side (3 m rays square to the heading): back up and step that way
                float c[3] = { pos[0], pos[1] + 1.0f, pos[2] }, room[2];
                for (int s = 0; s < 2; s++) {
                    float a = yaw + (s ? 1.5708f : -1.5708f), e[3] = { c[0] + sinf(a) * 3, c[1], c[2] + cosf(a) * 3 }, hh[3];
                    room[s] = ray_cast(c, e, hh, NULL) ? dist2d(c, hh) : 3;
                }
                b->unstickStrafe = (room[1] >= room[0] ? 1.0f : -1.0f) * g_strafeSign;
            }
            b->npts = 0; b->planAt = 0;
            // the third time within 4 m and 25 s: an escape point 8 - 12 m back the way it came, on the grid
            if (b->stuckRepeat && dist2d(pos, b->stuckAt) < 4 && t - b->stuckFirst < 25000) b->stuckRepeat++;
            else { b->stuckRepeat = 1; b->stuckFirst = t; memcpy(b->stuckAt, pos, 12); }
            if (b->stuckRepeat == 2) {
                // Retry only a low obstacle with a landing. Also scan for a clear opening.
                float head[3]={pos[0],pos[1]+1.65f,pos[2]};
                float high[3]={head[0]+sinf(yaw)*1.8f,head[1],head[2]+cosf(yaw)*1.8f};
                if (t>=b->fixedDetourUntil && !ray_cast(head,high,NULL,NULL)) movement_force_vault(i, b, t);
                float want = atan2f(aim[0] - pos[0], aim[2] - pos[2]), bestA = 9, gap[3];
                for (int k = 0; k < 16; k++) {
                    float a = k * 0.3927f, dx = sinf(a), dz = cosf(a), ok = 1;
                    for (int hgt = 0; hgt < 2 && ok; hgt++) {
                        float c1[3] = { pos[0], pos[1] + (hgt ? 1.3f : 0.5f), pos[2] }, c2[3] = { pos[0] + dx * 4, c1[1], pos[2] + dz * 4 };
                        if (ray_cast(c1, c2, NULL, NULL)) ok = 0;
                    }
                    if (!ok) continue;
                    float f1[3] = { pos[0] + dx * 4, pos[1] + 1.0f, pos[2] + dz * 4 }, f2[3] = { f1[0], pos[1] - 1.5f, f1[2] }, fh[3];
                    if (!ray_cast(f1, f2, fh, NULL)) continue;   // a drop
                    float da = fabsf(wrap_pi(a - want));
                    if (da < 0.5f) continue;   // (straight on is what it just failed)
                    if (da < bestA) { bestA = da; memcpy(gap, fh, 12); }
                }
                if (bestA < 9) {
                    memcpy(b->escape, gap, 12); b->escapeUntil = t + 4000;
                    static unsigned logged;
                    if (logged++ < 40) H->log("move: %s stuck twice at %.0f %.0f %.0f - tries the opening towards %.0f %.0f", (char *)player + OFF_PLAYER_NAME, pos[0], pos[1], pos[2], gap[0], gap[2]);
                }
            }
            if (b->stuckRepeat >= 3 && !courier && g_nav && !g_navBuilding) {
                float dx = aim[0] - pos[0], dz = aim[2] - pos[2], dl = sqrtf(dx * dx + dz * dz) + 0.01f, out[3];
                for (int tries = 0; tries < 4; tries++) {
                    float back = 8 + tries * 1.5f, side = ((b->seed + tries) & 1 ? 1 : -1) * (float)(tries * 3);
                    float px = pos[0] - dx / dl * back - dz / dl * side, pz = pos[2] - dz / dl * back + dx / dl * side;
                    if (nav_snap(g_nav, px, pos[1], pz, out) && dist2d(out, pos) > 5) {
                        memcpy(b->escape, out, 12); b->escapeUntil = t + 10000; b->stuckRepeat = 0;
                        static unsigned logged;
                        if (logged++ < 40) H->log("move: %s keeps getting stuck at %.0f %.0f %.0f - backs off to %.0f %.0f first", (char *)player + OFF_PLAYER_NAME, pos[0], pos[1], pos[2], out[0], out[2]);
                        break;
                    }
                }
            }
        }
        memcpy(b->progressPos, pos, 12);
        b->progressYaw = soldier_yaw(soldier);
        b->progressAt = t;
    }
}

// Which way +strafe really moves, checked on every bot that is strafing (not walking forward) at speed: the velocity's
// heading relative to the soldier's tells. A wrong sign sends a bot that is facing an enemy (and walking its route
// sideways) the opposite way, into walls. Decided once 300 samples agree 4 to 1; the "strafesign" command overrides.
static unsigned g_strafeVotes[2], g_strafeDecided;
static float g_strafePrev[MAX_BOTS];
static void strafe_check(int i, Bot *b, void *soldier)
{
    float st = g_strafePrev[i];
    g_strafePrev[i] = b->strafe;
    if (g_strafeDecided || g_fight[i].locked || fabsf(st) < 0.8f || fabsf(b->fwd) > 0.3f || st * b->strafe <= 0) return;
    const float *r = (const float *)((char *)soldier + OFF_SOLDIER_ROT_FWD), *v = (const float *)((char *)soldier + OFF_SOLDIER_VELOCITY);
    if (r[0] == 0 && r[2] == 0) return;
    if (v[0] * v[0] + v[2] * v[2] < 1.5f * 1.5f) return;
    float d = wrap_pi(atan2f(v[0], v[2]) - soldier_yaw(soldier));
    if (fabsf(fabsf(d) - 1.5708f) > 0.6f) return;   // not moving sideways: something else is going on
    float sign = (d > 0) == (st > 0) ? 1.0f : -1.0f;   // the sign that maps +err to +strafe for this sample
    // steer_towards uses strafe = sign * sin(err) with err = want - yaw: moving at yaw + d needs sin(d) * sign = st.
    g_strafeVotes[sign > 0]++;
    unsigned n = g_strafeVotes[0] + g_strafeVotes[1];
    if (n >= 300) {
        int plus = g_strafeVotes[1] > 4 * g_strafeVotes[0], minus = g_strafeVotes[0] > 4 * g_strafeVotes[1];
        if (plus || minus) {
            float was = g_strafeSign;
            g_strafeSign = plus ? 1.0f : -1.0f;
            g_strafeDecided = 1;
            H->log("strafe: +strafe input moves %s (%u to %u samples) - strafe sign %+.0f%s", plus ? "right of the heading by our yaw convention" : "left of it",
                   g_strafeVotes[1], g_strafeVotes[0], g_strafeSign, was != g_strafeSign ? " (CHANGED: bots were strafing the wrong way)" : "");
        } else if (n >= 3000) { g_strafeDecided = 1; H->log("strafe: samples disagree (%u to %u) - keeping %+.0f", g_strafeVotes[1], g_strafeVotes[0], g_strafeSign); }
    }
}

#include "vehicles.inc"
#include "drive.inc"
#include "heli.inc"
#if THUGBOT_HELI_PORT
#include "gunner_heli.inc"
#else
#include "gunner.inc"
#endif
#include "lifts.inc"
#include "parachute.inc"
#include "pool.inc"
#include "editor.inc"

// Spawned into a vehicle (Conquest Large: one team starts in cars on Chinatown and the like - they sat there with
// forward held and never moved): for the first 20 s after spawning, a bot that hasn't got 1 m from where it appeared
// presses "get out" (EIAChangeVehicle) for 300 ms every 2 s. Only then: near a parked car the same key would get in.
static unsigned g_vehicleExits;
static void spawn_vehicle_exit(int i, Bot *b)
{
    void *s = bot_soldier(H->bots[i]);
    ULONGLONG t = now_ms();
    if (!g_vehicleStay || !s || !b->spawnAt || t - b->spawnAt < 1500 || t - b->spawnAt > 20000) return;   // (now only with "vehiclestay 0": drive.inc drives)
    if (dist2d(soldier_pos(s), b->spawnPos) > 1.0f) { b->spawnAt = 0; return; }   // on its way: done
    if ((t - b->spawnAt) % 2000 < 300) {
        b->buttons |= BTN_EXIT;
        if ((t - b->spawnAt) % 2000 < 40 && g_vehicleExits++ < 30) H->log("vehicle: %s hasn't moved since spawning - getting out", (char *)b->player + OFF_PLAYER_NAME);
    }
}

// "routetest <bot>": plan (synchronously) from that bot to its target and log the result - why a spot has no route
static volatile LONG g_routeTestBot = -1;
static float g_rtFrom[3], g_rtTo[3]; static volatile LONG g_rtPoints;   // "routepoints x y z x y z"
static void route_points_tick(void)
{
    LONG op=InterlockedExchange(&g_rtPoints,0);
    if(!op || !g_nav || g_navBuilding)return;
    // Sample a wall span at quarter metre intervals, perpendicular to the wall.
    if(op==2){
        float dx=g_rtTo[0]-g_rtFrom[0],dz=g_rtTo[2]-g_rtFrom[2],len=hypotf(dx,dz);
        if(!isfinite(len)||len<.25f||len>24 || !nav_covers(g_nav,g_rtFrom[0],g_rtFrom[2],0) ||
           !nav_covers(g_nav,g_rtTo[0],g_rtTo[2],0) || !isfinite(g_rtFrom[1]) || !isfinite(g_rtTo[1]))return;
        char s[100]={0};
        for(int j=0;j<=len*4;j++){
            float t=j*.25f/len,x=g_rtFrom[0]+t*dx,z=g_rtFrom[2]+t*dz;
            float a[]={x+dz/len,g_rtFrom[1],z-dx/len},b[]={x-dz/len,g_rtTo[1],z+dx/len};
            s[j]='.';
            if(!nav_segment_clear(ray_cast,a,b)){
                uintptr_t body=*(uintptr_t *)g_lastHit.rest;
                uintptr_t vt=body && !IsBadReadPtr((void *)body,8)?*(uintptr_t*)body-H->image:0;
                s[j]=vt==0x2808310?'D':vt==0x281c580?'P':vt==0x2819d40?'#':'?';
            }
        }
        H->log("passagecheck: %.2f %.2f to %.2f %.2f %s",g_rtFrom[0],g_rtFrom[2],g_rtTo[0],g_rtTo[2],s);
        return;
    }
    static float pts[BRAIN_PATH_MAX * 3];
    nav_set_path_owner(-1);
    int n = nav_find_path(g_nav, ray_cast, g_rtFrom[0], g_rtFrom[1], g_rtFrom[2], g_rtTo[0], g_rtTo[1], g_rtTo[2], pts, BRAIN_PATH_MAX);
    H->log("routepoints: %.1f %.1f %.1f -> %.1f %.1f %.1f: %d point(s), %s", g_rtFrom[0], g_rtFrom[1], g_rtFrom[2], g_rtTo[0], g_rtTo[1], g_rtTo[2], n, nav_last_error());
    for (int k = 0; k < n && k < 60; k++) H->log("routepoints:   %d: %.1f %.1f %.1f", k, pts[k * 3], pts[k * 3 + 1], pts[k * 3 + 2]);
}
static float g_rpArea[5]; static volatile LONG g_rpDo;   // "reprobe x0 z0 x1 z1 fromY"
static void reprobe_tick(void)
{
    if (!InterlockedExchange(&g_rpDo, 0) || !g_nav || g_navBuilding) return;
    int n = nav_reprobe_area(g_nav, ray_cast, g_rpArea[0], g_rpArea[1], g_rpArea[2], g_rpArea[3], g_rpArea[4]);
    H->log("reprobe: %.0f %.0f .. %.0f %.0f from %.1f: %d node(s) added", g_rpArea[0], g_rpArea[1], g_rpArea[2], g_rpArea[3], g_rpArea[4], n);
}
static float g_cdAt[2]; static volatile LONG g_cdDo;   // "cell x z"
static void cell_tick(void)
{
    if (!InterlockedExchange(&g_cdDo, 0) || !g_nav) return;
    char out[400]; nav_cell_dump(g_nav, g_cdAt[0], g_cdAt[1], out, sizeof out);
    H->log("cell %.1f %.1f:%s", g_cdAt[0], g_cdAt[1], out);
}
static float g_brAt[6]; static int g_brRef; static volatile LONG g_brDo;   // "bridge x y z"
static void bridge_tick(void)
{
    if (!InterlockedExchange(&g_brDo, 0) || !g_nav || g_navBuilding) return;
    float top[3], bot[3];
    int n = nav_island_bridge(g_nav, g_brAt[0], g_brAt[1], g_brAt[2], g_brRef ? g_brAt + 3 : NULL, top, bot);
    if (n) H->log("bridge: island of %d node(s) at %.1f %.1f %.1f: top %.1f %.1f %.1f, bottom %.1f %.1f %.1f", n, g_brAt[0], g_brAt[1], g_brAt[2], top[0], top[1], top[2], bot[0], bot[1], bot[2]);
    else H->log("bridge: nothing at %.1f %.1f %.1f", g_brAt[0], g_brAt[1], g_brAt[2]);
}
static void route_test_tick(void)
{
    LONG i = InterlockedExchange(&g_routeTestBot, -1);
    if (i < 0 || i >= H->botCount || !g_nav || g_navBuilding) return;
    void *s = bot_soldier(H->bots[i]);
    if (!s) { H->log("routetest: bot %ld is dead", i); return; }
    const float *p = soldier_pos(s);
    Bot *b = &g_bot[i];
    static float pts[BRAIN_PATH_MAX * 3];
    nav_set_path_owner(-1);
    int n = nav_find_path(g_nav, ray_cast, p[0], p[1], p[2], b->target[0], b->target[1], b->target[2], pts, BRAIN_PATH_MAX);
    float snapA[3], snapB[3];
    int sa = nav_snap(g_nav, p[0], p[1], p[2], snapA), sb = nav_snap(g_nav, b->target[0], b->target[1], b->target[2], snapB);
    H->log("routetest: %s at %.1f %.1f %.1f -> %.1f %.1f %.1f: %d point(s), %s; start node %s (%.1f %.1f %.1f), goal node %s (%.1f %.1f %.1f), clearance here %d",
           (char *)H->bots[i] + OFF_PLAYER_NAME, p[0], p[1], p[2], b->target[0], b->target[1], b->target[2], n, nav_last_error(),
           sa ? "ok" : "NONE", sa ? snapA[0] : 0, sa ? snapA[1] : 0, sa ? snapA[2] : 0, sb ? "ok" : "NONE", sb ? snapB[0] : 0, sb ? snapB[1] : 0, sb ? snapB[2] : 0,
           nav_node_clearance(g_nav, p[0], p[1], p[2]));
}
static void perf_part(int k, LARGE_INTEGER *since);   // core.c
static int g_shed, g_shedOn = 1;   // overloaded (core.c): each bot thinks every other frame ("shed 0": never)
#include "field_service.inc"
#include "foot_recovery.inc"
#include "live_view.inc"

// The engine reconciles its own pseudo-player list against SpawnCount
// on the next manager update. Never remove a player from the roster here.
static void mode_population(void)
{
    static ULONGLONG next;
    static char lastMode[64];
    static int lastGoal=-1, reported;
    ULONGLONG t=GetTickCount64();
    const char *mode=strrchr(g_levelKey,'_');
    if(!mode || !*++mode || strlen(mode)>=sizeof lastMode)return;
    if(!_stricmp(lastMode,mode) && t<next)return;
    next=t+1000;
    char path[96],line[128],key[64],extra;
    snprintf(path,sizeof path,"Thugbot_population.%d.ini",H->gamePort);
    FILE *f=fopen(path,"rb");
    if(!f)return;
    int goal=-1,value;
    while(fgets(line,sizeof line,f)){
        if(sscanf(line,"%63[A-Za-z0-9]=%3d %c",key,&value,&extra)==2 &&
           !_stricmp(key,mode) && value>=0 && value<=63){goal=value;break;}
    }
    fclose(f);
    if(goal<0)return;
    int humans=0;
    for(int j=0;j<g_playerCount;j++)if(!is_bot_player(g_players[j]))humans++;
    if(goal>64-humans)goal=humans<64?64-humans:0;
    int *setting=*(int**)(H->image+RVA_PP_SPAWN_COUNT);
    if(!setting || IsBadReadPtr(setting,4) || *setting<0 || *setting>64 ||
       strcmp((const char*)(H->image+RVA_PP_SPAWN_NAME),"PseudoPlayer.SpawnCount")){
        if(!reported++)H->log("population: unsupported spawn setting, keeping server count");
        return;
    }
    if(goal!=lastGoal || _stricmp(lastMode,mode)){
        H->log("population: %s port %d, %d bots, %d other players, target %d",mode,H->gamePort,H->botCount,humans,goal);
        strcpy(lastMode,mode);lastGoal=goal;
    }
    if(*setting!=goal)*setting=goal;
}

static void brain_tick(void)
{
    LARGE_INTEGER pt; QueryPerformanceCounter(&pt);
    players_refresh();
    mode_population();
    rescue_round(now_ms());
    perf_part(0, &pt);
    {   // Soldiers prefer open ground: the wide-open node classes of the road map (drive.inc) cost x0.6 / x0.85 in the
        // planner (the tester's "easy outdoor routes"). nav.c had this since the vehicles work, but it was never switched on.
        static unsigned roadSerial;
        if (g_nav && !g_navBuilding && roadSerial != g_nav->serial) {
            const unsigned char *m = drive_mask();
            nav_set_road_mask(m ? g_nav : NULL, m);
            roadSerial = g_nav->serial;
            if (m) H->log("routes: soldiers prefer open ground on %s (road map as planner cost)", g_levelKey);
        }
        if (!g_nav || g_navBuilding) { nav_set_road_mask(NULL, NULL); roadSerial = 0; }
    }
    nav_tick();
    door_index_tick();
    perf_part(1, &pt);
    learn_open();
    breach_load();
    survey_tick();
    camp_tick();
    if (InterlockedExchange(&g_ctfScanDo, 0)) ctf_scan(1, NULL, NULL);
    combat_frame();   // [combat.inc hook]
    vehicles_learn_soldier_vt();
    vehicles_track();
    { ULONGLONG tt = now_ms(); crew_follow_tick(tt); getin_tick(tt); }   // team play (drive.inc)
    heli_watch_humans();
    chute_watch_humans();
    perf_part(2, &pt);
    sample_casualties(now_ms());
    for (int i = 0; i < H->botCount; i++) {
        // (Every bot thinks every frame: thinking every other frame with 40+ bots made turning overshoot - the turn input
        // is a rate, held for two frames it turned twice as far - and movement jittered. the tester 2026-10-23.)
        // (0.3.1) Overloaded: every other frame per bot. Turn input is a rate, so a walking bot's turn and pitch stop on the frame it skips (it would
        // overshoot otherwise); a bot in a vehicle holds its inputs.
        if (g_shed && ((i + H->frame) & 1)) { Bot *sb = &g_bot[i]; if (!sb->inVehicle) { sb->turn = 0; sb->pitch = 0; } continue; }
        bot_think(i);
        if (revives[i].at || g_descent[i].followUntil) {
            ULONGLONG now=now_ms();
            revive_followup(i,now);
            drop_followup(i,now);
        }
        // (spawn vehicles: drive.inc drives them now - spawn_vehicle_exit() no longer runs)
        jumptest_bot(i, &g_bot[i]);
        drivetest_bot(i, &g_bot[i]);
        void *s = bot_soldier(H->bots[i]);
        if (s) {
            Bot *bot=g_bot+i;
            strafe_check(i,bot,s);
            foot_recovery_tick(i,bot,s,now_ms());
            if(!bot->inVehicle && !bot->enemy && !bot->seatedSince && !bot->doorId && !bot->takingAt &&
               !bot->brStage && !bot->heliPilot && g_gear[i].kind==GS_NONE && g_fight[i].state==CS_IDLE &&
               !bot->buttons && fabsf(bot->fwd)<0.1f && view_elevation(s)>0.95f){
                if(!bot->skySince)bot->skySince=now_ms();
                if(now_ms()-bot->skySince>4000){bot->pitch=-0.6f*g_pvUp;bot->planAt=0;}
            }else bot->skySince=0;
        }
        {   // jitter meter (perf): hard turn or strafe input that flips direction from one frame to the next
            static float pt[MAX_BOTS], ps[MAX_BOTS];
            Bot *bb = &g_bot[i];
            if ((bb->turn > 0.3f && pt[i] < -0.3f) || (bb->turn < -0.3f && pt[i] > 0.3f)) { g_jitterTurn++; if (g_fight[i].state != CS_IDLE || bb->enemy) g_jitterTurnFight++; }
            if ((bb->strafe > 0.3f && ps[i] < -0.3f) || (bb->strafe < -0.3f && ps[i] > 0.3f)) g_jitterStrafe++;
            pt[i] = bb->turn; ps[i] = bb->strafe;
        }
    }
    perf_part(3, &pt);
    live_snapshot();
    routes_tick();
    perf_part(4, &pt);
    water_learn();
    human_routes_tick();
    refine_tick();
    pit_tick(now_ms());
    editor_tick();
    route_test_tick();
    route_points_tick();
    if(rescue_mode() && g_hostageN && g_nav && !g_navBuilding && g_stairPass && !bankState.stairReady)
        objective_stairs(g_hostageHome,g_hostageN);
    rescue_audit_tick();
    reprobe_tick();
    bridge_tick();
    cell_tick();
    lifts_load(); lifts_link(); ladder_load_links(); oneway_fix(); lifts_watch_humans();
    jumptest_frame();
    drivetest_frame();

    // Put normal learning, route saves, and reports on separate timed frames.
    {
        static ULONGLONG routeSaveAt, reportAt, reportRound;
        ULONGLONG now=now_ms();
        if (reportRound!=roundStarted) {
            reportRound=roundStarted;
            routeSaveAt=0;
            reportAt=now+15000;
        }
        int manual=InterlockedExchange(&g_reportNow,0);
        if (manual || now>=g_learnSavedAt+60000) {
            learn_save();
            g_learnSavedAt=now;
            routeSaveAt=now+1000;
        }
        if (manual || (routeSaveAt && now>=routeSaveAt)) {
            routes_save();
            routeSaveAt=0;
        } else if (!routeSaveAt && now>=reportAt) {
            report_write();
            reportAt=now+600000;
        }
        if (manual) {
            report_write();
            reportAt=now+600000;
        }
    }
    perf_part(5, &pt);
}

// The input for a pseudo-player this frame (play mode), from its Bot.
static int brain_input(void *pp, float *fwd, float *strafe, float *turn, int *action)
{
    void *player = FIELD(pp, OFF_PP_PLAYER, void *);
    for (int i = 0; i < MAX_BOTS; i++)
        if (g_bot[i].player == player) { *fwd = g_bot[i].fwd; *strafe = g_bot[i].strafe; *turn = g_bot[i].turn; *action = g_bot[i].action; if (g_jumpUsed[i] == 2 && *action == 2 && now_ms() < g_mx[i].vaultUntil) *action = 0; return g_bot[i].inVehicle ? 2 : 1; }
    return 0;
}

// "bots": one line per bot - team, position, target, route progress.
static void brain_dump(void)
{
    int engaging = 0;
    for (int i = 0; i < H->botCount; i++) engaging += g_bot[i].enemy != NULL;
    H->log("brain: level %s, nav %s, %d flag(s), learned %d spot(s), %d player(s), %d bot(s) engaging, test action %d, %u stopgap route(s) while plans were searched",
           g_levelKey[0] ? g_levelKey : "(unknown)", !g_nav ? "none" : g_navBuilding ? "building" : "ready", conquest_flags(),
           g_learn ? g_learn->nSpots : 0, g_playerCount, engaging, g_testAction, g_stopgaps);
    H->log("brain: doors / panes: %d learned, %u tried, %u opened with E, %u broken", g_breachN, g_breachTried, g_breachOpened, g_breachBroken);
    H->log("brain: %u route(s) shared between teammates since the last dump", g_routesShared); g_routesShared = 0;
    H->log("brain: since last: %u enemy sighting(s) within 60 m, %u behind cover", g_seenInRange, g_seenBlocked);
    g_seenInRange = g_seenBlocked = 0;
    combat_dump();   // [combat.inc hook]
    doors_dump();
    movement_dump();
    objective_flags_dump();
    for (int i = 0; i < H->botCount; i++) {
        Bot *b = &g_bot[i];
        void *s = bot_soldier(H->bots[i]);
        if (!s) { H->log("bot %d %s: dead", i, (char *)H->bots[i] + OFF_PLAYER_NAME); continue; }
        const float *p = soldier_pos(s);
        const float *aim = b->npts && b->wp < b->npts ? &b->path[b->wp * 3] : b->target;
        float yaw = soldier_yaw(s), want = atan2f(aim[0] - p[0], aim[2] - p[2]);
        const float *v = (const float *)((char *)s + OFF_SOLDIER_VELOCITY);
        H->log("bot %d %s team %d at %.0f %.0f %.0f -> %s %.0f %.0f (%.0f m), route %d/%d, input %.1f %.1f %.1f, yaw %.2f want %.2f err %.2f, moving %.2f, %s", i,
               (char *)H->bots[i] + OFF_PLAYER_NAME, FIELD(H->bots[i], OFF_PLAYER_TEAM, int), p[0], p[1], p[2],
               b->targetFlag >= 0 ? "flag" : "enemy", b->target[0], b->target[2], dist2d(p, b->target), b->wp, b->npts, b->fwd, b->strafe, b->turn,
               yaw, want, wrap_pi(want - yaw), atan2f(v[0], v[2]), b->why ? b->why : "-");
        { double age; int st = nav_path_state(i, &age); if (!b->npts) H->log("bot %d: no route - request %s%s%.1f s, %d queued in all", i,
              st == 1 ? "queued" : st == 2 ? "searching" : st == 3 ? "done, not collected" : "none", st > 0 ? " for " : "", st > 0 ? age / 1000 : 0.0, nav_pending_paths()); }
    }
}

// The extra buttons / pitch for a pseudo-player this frame (play mode).
static int brain_buttons(void *pp, unsigned *buttons, float *pitch, float *roll, float *yaw, float *thr)
{
    void *player = FIELD(pp, OFF_PP_PLAYER, void *);
    for (int i = 0; i < MAX_BOTS; i++)
        if (g_bot[i].player == player) { *buttons = g_bot[i].buttons | revive_response(player); if (g_bot[i].boardReleaseUntil && now_ms() < g_bot[i].boardReleaseUntil) *buttons |= BTN_BOARD_RELEASE; if (g_jumpUsed[i] == 1 && now_ms() < g_mx[i].vaultUntil) *buttons &= ~BTN_JUMP; *pitch = g_bot[i].pitch; *roll = g_bot[i].roll; *yaw = g_bot[i].yawIn; *thr = g_bot[i].throttleIn; return g_bot[i].inVehicle && g_bot[i].heliPilot ? 2 : 1; }
    return 0;
}
