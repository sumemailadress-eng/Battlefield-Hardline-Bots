// Thugbot combat (included by brain.inc after the movement helpers) - AltBotMod V34's infantry combat, adapted to the
// Hardline pseudo-players.
//
//   Seeing:  enemies (bots and humans) within the profile's detect range, inside its field of view (or very close, or
//            whoever just hurt us), with a clear eye-to-chest (or eye-to-head) physics ray.
//   Aiming:  yaw by the turn input (as steering does), pitch by the pitch input once the view vector is known (see
//            "pitch discovery"), leading the target by its velocity. Fire only after the profile's reaction time and
//            when the aim error at the target is inside the profile's fire window; bursts and pauses by profile.
//   Moving:  far fights keep walking the objective route while shooting; close fights stop and side-step; aggressive
//            bots push in and knife at arm's length.
//   Cover:   hurt below CoverBelowHealth (Aggression scales it), losing an exchange, or (cautious) outnumbered: find a
//            spot within 22 m where a ray from the threat's eyes hits something within 2.5 m of it (V34 find_cover),
//            run there, crouch, wait for health to come back, pop up to shoot (Aggression 1+), leave when healed or
//            when the cover is not working.
//
// Engine values that were not mapped yet are found while the server runs, and kept in Thugbot_learned\engine.txt:
//   health      - a float that reads 100 on every fresh spawn, drops while alive and is low when soldiers die
//                 (inline in the soldier or one pointer away - Frostbite 3 keeps it in a health component)
//   pitch       - a unit view vector in the soldier whose y changes with the pitch input (its sign tells up from down)
//   locked yaw  - some pseudo-player soldiers ignore turn input (identity rotation; seen 2026-10-23). We try weapon
//                 switch / jump / reload actions and remember which one frees them.

// ---------------------------------------------------------------- settings (Thugbot.ini, [Thugbot])
typedef struct Profile {
    float reaction;              // s from first sight to first shot
    int burstMs, pauseMs;
    float aimMargin;             // m: fire once the aim is this close to the aim point (scaled by distance)
    float turnGain;
    float engageRange, detectRange, fov;   // m, m, degrees
    float coverBelow;            // health below which a hurt bot looks for cover (before Aggression)
    float advanceStop;           // m: closer than this a bot stops walking and side-steps
    float coverHold;             // s in cover before peeking
    float strafe;                // side-step level (0 none)
    float farCrouch;             // m: beyond this a stationary shooter crouches (0 never)
} Profile;
// AltBotMod V34 difficulty table (enhanced.c kLevels), frames converted at 30 fps; ranges trimmed for Hardline's
// smaller urban maps (V34's elite 300 / 350 m was for Caspian Border).
static const Profile kProfiles[5] = {
    /* easy    */ { 0.80f, 270, 530, 0.30f, 1.5f,  60,  70,  60, 55, 15, 6.0f, 0.0f,  0 },
    /* normal  */ { 0.50f, 400, 330, 0.35f, 2.0f, 110, 140, 100, 40, 15, 6.0f, 0.4f,  0 },
    /* hard    */ { 0.30f, 470, 200, 0.40f, 3.0f, 150, 190, 130, 30, 12, 4.0f, 0.6f, 35 },   // (2026-10-23: engage / detect / fov widened - the tester)
    /* veteran */ { 0.15f, 600, 130, 0.42f, 4.0f, 150, 170, 130, 20, 10, 3.0f, 0.8f, 28 },
    /* elite   */ { 0.05f, 870,  70, 0.45f, 6.0f, 180, 200, 170, 10,  8, 2.0f, 1.0f, 22 },
};
static const char *kProfileNames[5] = { "easy", "normal", "hard", "veteran", "elite" };

typedef struct Settings {
    int difficulty;              // 0..4
    int aggression;              // 0 cautious (cover early, retreats), 1 normal, 2 aggressive (rarely hides, pushes)
    float defendShare;           // part of each team that defends owned flags (objectives.inc)
    int combat;                  // 0 = old engage() (no cover, no pitch)
    int peek;                    // bots in cover pop up to shoot (Aggression 1+)
    int vehicles;                // bots get in / drive vehicles (the tester 2026-10-25: a toggle in the UI, off by default)
    int supplies;                // bots drop ammo / first aid for teammates close by (the tester 2026-10-26)
} Settings;
static Settings g_set = { 2, 1, 0.3f, 1, 1, 0, 1 };
static const Profile *P = &kProfiles[2];

static int g_heliMode;   // drive.inc
static int g_spawnSeatPctIni = 0;
static int g_vehDmgHumansPct = 100; static float g_mgScale = 2.0f;   // MgDamageScale: what a bot on a vehicle gun seat deals, x   // core.c h_onDamage: damage a bot in a vehicle does to a human player, percent   // spawnseat.inc
static int g_aimLearn = 0; static float g_aimLearnMax = 1;   // gun seats learn their aim (aimlearn.inc)
static void settings_load(void)
{
    char path[MAX_PATH], v[64];
    GetFullPathNameA("Thugbot.ini", MAX_PATH, path, NULL);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {   // first run: write the defaults, commented
        FILE *f = fopen(path, "w");
        if (f) {
            fputs("[Thugbot]\n"
                  "; Bot gunfight level: easy, normal, hard, veteran, elite (AltBotMod V34 profiles)\n"
                  "Difficulty=hard\n"
                  "; 0 = cautious: takes cover early when hurt or outnumbered, falls back when there is no cover\n"
                  "; 1 = normal: fights back, covers when badly hurt, pops up from cover to shoot\n"
                  "; 2 = aggressive: covers only when nearly dead, pushes in close and knifes\n"
                  "Aggression=2\n"
                  "; Part of each team that stays to defend flags it owns (0 - 0.8)\n"
                  "DefendShare=0.15\n"
                  "; 0 = the simple first-version combat (no cover, no pitch aim)\n"
                  "Combat=1\n"
                  "; Bots in cover stand up to shoot back now and then (Aggression 1 and 2)\n"
                  "Peek=1\n"
                  "; Bots get in and drive vehicles (1) or stay on foot and leave vehicles they spawn in (0)\n"
                  "Vehicles=0\n"
                  "; Bots drop ammo / first aid kits for teammates close by\n"
                  "Supplies=1\n", f);
            fclose(f);
        }
    }
    GetPrivateProfileStringA("Thugbot", "Difficulty", "hard", v, sizeof v, path);
    g_set.difficulty = 2;
    for (int k = 0; k < 5; k++) if (!_stricmp(v, kProfileNames[k]) || atoi(v) == k + 1) g_set.difficulty = k;
    g_set.aggression = GetPrivateProfileIntA("Thugbot", "Aggression", 2, path);
    if (g_set.aggression < 0) g_set.aggression = 0;
    if (g_set.aggression > 2) g_set.aggression = 2;
    GetPrivateProfileStringA("Thugbot", "DefendShare", "0.15", v, sizeof v, path);
    g_set.defendShare = fmaxf(0, fminf(0.8f, (float)atof(v)));
    g_set.combat = GetPrivateProfileIntA("Thugbot", "Combat", 1, path);
    g_set.peek = GetPrivateProfileIntA("Thugbot", "Peek", 1, path);
    g_set.vehicles = GetPrivateProfileIntA("Thugbot", "Vehicles", 0, path);
    teamChatEnabled = GetPrivateProfileIntA("Thugbot","BotChat",1,path)!=0;
    botBanter = GetPrivateProfileIntA("Thugbot","BotBanter",1,path)!=0;
    g_set.supplies = GetPrivateProfileIntA("Thugbot", "Supplies", 1, path);
    g_heliMode = GetPrivateProfileIntA("Thugbot", "HeliFly", THUGBOT_HELI_PORT, path) ? 2 : 0;   // (helicopter port: 0 pilots get out, else fly; needs Vehicles=1)
    g_aimLearn = GetPrivateProfileIntA("Thugbot", "AimLearn", 0, path);   // (off by default: the tester 2026-11-07 "forget the learning")
    GetPrivateProfileStringA("Thugbot", "AimLearnMaxSkill", "1", v, sizeof v, path);
    g_aimLearnMax = fmaxf(0, fminf(1, (float)atof(v)));
    g_spawnSeatPctIni = GetPrivateProfileIntA("Thugbot", "SpawnInVehiclePercent", 0, path);
    GetPrivateProfileStringA("Thugbot", "MgDamageScale", "2", v, sizeof v, path); g_mgScale = fmaxf(0, fminf(10, (float)atof(v)));
    g_vehDmgHumansPct = GetPrivateProfileIntA("Thugbot", "VehicleDamageToHumans", 100, path); if (g_vehDmgHumansPct < 0) g_vehDmgHumansPct = 0; if (g_vehDmgHumansPct > 400) g_vehDmgHumansPct = 400;
    H->log("settings: ThugBot 0.4.3, bot vehicle guns x%.2f, damage from bots' vehicles to people %d%%, aim learning %s (max skill %.2f), heli port %s, heli mode %d", g_mgScale, g_vehDmgHumansPct, g_aimLearn ? "on" : "off", g_aimLearnMax, THUGBOT_HELI_PORT ? "built in" : "off by default", g_heliMode);
    P = &kProfiles[g_set.difficulty];
    H->log("settings: %s - difficulty %s, aggression %d, defend share %.2f, combat %s, peek %s, vehicles %s, supplies %s", path, kProfileNames[g_set.difficulty],
           g_set.aggression, g_set.defendShare, g_set.combat ? "on" : "off (simple)", g_set.peek ? "on" : "off", g_set.vehicles ? "on" : "off", g_set.supplies ? "on" : "off");
}

// The health below which a hurt bot goes for cover.
static float cover_below(void)
{
    if (g_set.aggression == 0) return fmaxf(P->coverBelow, 65);
    if (g_set.aggression == 2) return P->coverBelow * 0.5f;
    return P->coverBelow;
}

// ---------------------------------------------------------------- safe reads
static int rd_ok(const void *p, size_t n) { return p && (uintptr_t)p > 0x10000 && !IsBadReadPtr(p, n); }
static int heap_ptr(uintptr_t p)
{
    return p > 0x100000 && p < 0x7fff00000000ull && !(p & 7) && !(p >= H->image && p < H->image + 0x6000000);
}

// ---------------------------------------------------------------- engine.txt (discovered offsets)
static int g_hpOff = -1, g_hpSub = -1;           // health: soldier + off (sub -1) or *(soldier + off) + sub
static int g_pvSub = -1;         // pitch vector / angle: inline at soldier + g_pvOff (sub -1), or *(soldier + g_pvOff) + g_pvSub
static int g_pvAngle;            // 1 = a plain angle (radians), 0 = a unit vector
static int g_pvOff = -1, g_pvBack, g_pvUp;       // pitch view vector at soldier + off; 1 = it points backwards;
                                                 // up = the sign of pitch input that raises the view
static int g_engineLoaded;
static void engine_save(void)
{
    CreateDirectoryA("Thugbot_learned", NULL);
    FILE *f = fopen("Thugbot_learned\\engine.txt", "w");
    if (!f) return;
    fprintf(f, "# Thugbot: engine values found at run time (delete a line to find it again)\n");
    if (g_hpOff >= 0) fprintf(f, "health %#x %d\n", g_hpOff, g_hpSub);
    if (g_pvOff >= 0) fprintf(f, "pitch2 %#x %d %d %d %d\n", g_pvOff, g_pvSub, g_pvBack, g_pvUp, g_pvAngle);
    fclose(f);
}
static void engine_load(void)
{
    if (g_engineLoaded) return;
    g_engineLoaded = 1;
    FILE *f = fopen("Thugbot_learned\\engine.txt", "r");
    if (!f) { H->log("engine: no Thugbot_learned\\engine.txt yet - health and pitch will be found during play"); return; }
    char line[128];
    while (fgets(line, sizeof line, f)) {
        unsigned a; int b, c;
        if (sscanf(line, "health %x %d", &a, &b) == 2) { g_hpOff = (int)a; g_hpSub = b; }
        else if (sscanf(line, "pitchvec %x %d %d", &a, &b, &c) == 3) { g_pvOff = (int)a; g_pvBack = b; g_pvUp = c; }
        else { int d, e; if (sscanf(line, "pitch2 %x %d %d %d %d", &a, &b, &c, &d, &e) == 5) { g_pvOff = (int)a; g_pvSub = b; g_pvBack = c; g_pvUp = d; g_pvAngle = e; } }
    }
    fclose(f);
    H->log("engine: health %s%#x/%d, pitch vector %s%#x", g_hpOff >= 0 ? "" : "unknown ", g_hpOff, g_hpSub, g_pvOff >= 0 ? "" : "unknown ", g_pvOff);
}

static int hp_at(void *soldier, int off, int sub, float *out)
{
    char *s = soldier;
    if (sub < 0) { if (!rd_ok(s + off, 4)) return 0; *out = *(float *)(s + off); return 1; }
    if (!rd_ok(s + off, 8)) return 0;
    uintptr_t p = *(uintptr_t *)(s + off);
    if (!heap_ptr(p) || !rd_ok((void *)(p + sub), 4)) return 0;
    *out = *(float *)(p + sub);
    return 1;
}
// Health 0..100, or -1 while unknown / unreadable.
static float soldier_health(void *soldier)
{
    float v;
    if (g_hpOff < 0 || !soldier || !hp_at(soldier, g_hpOff, g_hpSub, &v) || !(v >= 0 && v <= 1000)) return -1;
    return v;
}

// ---------------------------------------------------------------- health discovery
#define HP_CANDS 512
typedef struct HpCand { short off, sub; unsigned spawns, drops, lowDeaths, highDeaths; int dead; } HpCand;
static HpCand g_hpc[HP_CANDS];
static int g_hpcN, g_hpcBuilt;
static float g_hpcLast[MAX_BOTS][HP_CANDS];
static unsigned g_hpcSampled[MAX_BOTS];

static void hpc_add(int off, int sub)
{
    if (g_hpcN < HP_CANDS) { HpCand *c = &g_hpc[g_hpcN++]; memset(c, 0, sizeof *c); c->off = (short)off; c->sub = (short)sub; c->spawns = 1; }
}
// A soldier that has just spawned (full health): the first one lists every 100.0, the next ones strike off the rest.
static void hp_on_spawn(void *soldier)
{
    if (g_hpOff >= 0) return;
    char *s = soldier;
    if (!g_hpcBuilt) {
        g_hpcBuilt = 1;
        for (int off = 0; off < 0x2000; off += 4) if (rd_ok(s + off, 4) && *(float *)(s + off) == 100.0f) hpc_add(off, -1);
        for (int off = 0; off < 0x1800; off += 8) {
            if (!rd_ok(s + off, 8)) continue;
            uintptr_t p = *(uintptr_t *)(s + off);
            if (!heap_ptr(p) || p == (uintptr_t)s || !rd_ok((void *)p, 0x200)) continue;
            for (int sub = 0; sub < 0x200; sub += 4) if (*(float *)(p + sub) == 100.0f) hpc_add(off, sub);
        }
        H->log("health: %d candidate(s) on the first fresh spawn", g_hpcN);
        return;
    }
    int alive = 0;
    for (int k = 0; k < g_hpcN; k++) {
        HpCand *c = &g_hpc[k];
        if (c->dead) continue;
        float v;
        if (!hp_at(soldier, c->off, c->sub, &v) || v != 100.0f) { c->dead = 1; continue; }
        c->spawns++; alive++;
    }
    static int lastAlive = -1;
    if (alive != lastAlive && alive < 40) { lastAlive = alive; H->log("health: %d candidate(s) left after a spawn check", alive); }
}

static void hp_pick(void)
{
    int best = -1, bestScore = 0;
    for (int k = 0; k < g_hpcN; k++) {
        HpCand *c = &g_hpc[k];
        if (c->dead || c->spawns < 3 || c->drops < 3 || c->lowDeaths < 2 || c->highDeaths * 2 > c->lowDeaths) continue;
        int score = (int)(c->lowDeaths * 4 + c->drops) - (int)c->highDeaths * 6 + (c->sub < 0 ? 2 : 0);
        if (score > bestScore) { bestScore = score; best = k; }
    }
    if (best < 0) return;
    g_hpOff = g_hpc[best].off; g_hpSub = g_hpc[best].sub;
    H->log("health: FOUND at soldier %s%#x%s%#x (%u spawns at 100, %u drops, %u deaths low / %u high) - cover-when-hurt is on",
           g_hpSub < 0 ? "+" : "*(+", g_hpOff, g_hpSub < 0 ? "" : ") +", g_hpSub < 0 ? 0 : g_hpSub,
           g_hpc[best].spawns, g_hpc[best].drops, g_hpc[best].lowDeaths, g_hpc[best].highDeaths);
    engine_save();
}

// Every few frames per live bot: candidate values must stay within 0..100; dropping below 100 counts.
static void hp_sample(int i, void *soldier)
{
    if (g_hpOff >= 0 || !g_hpcBuilt || (H->frame + i) % 4) return;
    for (int k = 0; k < g_hpcN; k++) {
        HpCand *c = &g_hpc[k];
        if (c->dead) continue;
        float v;
        if (!hp_at(soldier, c->off, c->sub, &v) || !(v >= 0 && v <= 100.0f)) { c->dead = 1; continue; }
        if (v < 99.5f && v > 0 && g_hpcLast[i][k] >= 99.5f) c->drops++;
        g_hpcLast[i][k] = v;
    }
    g_hpcSampled[i] = H->frame;
}
static void hp_on_death(int i)
{
    if (g_hpOff >= 0 || !g_hpcBuilt || H->frame - g_hpcSampled[i] > 12) return;   // the last sample has to be recent
    for (int k = 0; k < g_hpcN; k++) {
        HpCand *c = &g_hpc[k];
        if (c->dead) continue;
        if (g_hpcLast[i][k] < 50) c->lowDeaths++; else c->highDeaths++;
    }
    hp_pick();
}

// ---------------------------------------------------------------- pitch discovery
// One idle bot holds still and looks up (20 frames), down (40), up (20). Searched: the soldier itself and every object
// it points to (first 0x400 bytes each). Best: a unit vector whose horizontal part is the heading (or its opposite) and
// whose y goes up, down, up - its y gives the elevation and its sign tells which input looks up. Else: a plain angle
// that goes up, down, up (its "up" sign cannot be told from memory; assumed + input = up until a vector confirms it).
#define PC_SLOTS 1024            // pointer slots in the soldier (0..0x2000 step 8)
#define PC_SUB 256               // floats per pointed object
typedef struct PitchCal { int bot; void *soldier; int phase; unsigned at; int tries; ULONGLONG nextAt; } PitchCal;
static PitchCal g_pc = { -1 };
static float g_pcIn[4][0x800];
static float g_pcObj[4][PC_SLOTS][PC_SUB];
static uintptr_t g_pcPtr[4][PC_SLOTS];
static void pc_snap(void *soldier, int k)
{
    char *s = soldier;
    for (int j = 0; j < 0x800; j++) g_pcIn[k][j] = rd_ok(s + j * 4, 4) ? *(float *)(s + j * 4) : NAN;
    for (int j = 0; j < PC_SLOTS; j++) {
        uintptr_t p = rd_ok(s + j * 8, 8) ? *(uintptr_t *)(s + j * 8) : 0;
        if (!heap_ptr(p) || p == (uintptr_t)s || !rd_ok((void *)p, PC_SUB * 4)) p = 0;
        g_pcPtr[k][j] = p;
        if (p) memcpy(g_pcObj[k][j], (void *)p, PC_SUB * 4); else g_pcObj[k][j][0] = NAN;
    }
}
static int pc_unit(const float *s, int k) { float x = s[k], y = s[k + 1], z = s[k + 2]; float l = x * x + y * y + z * z; return l > 0.98f && l < 1.02f; }
// Up, down, up: the changes alternate and are big enough.
static int pc_wave(float a, float b, float c, float d, float minStep)
{
    float d1 = b - a, d2 = c - b, d3 = d - c;
    return fabsf(d1) >= minStep && fabsf(d2) >= minStep && d1 * d2 < 0 && d2 * d3 < 0;
}
static void pc_consider(const float *A, const float *B, const float *C, const float *D, int n, int off, int sub, float yaw,
                        int *vOff, int *vSub, int *vK, float *vBest, int *vBack, float *vD1, int *aOff, int *aSub, int *aK, float *aBest, float *aD1)
{
    for (int k = 0; k + 2 < n; k++) {
        if (pc_unit(A, k) && pc_unit(B, k) && pc_unit(C, k) && pc_unit(D, k) && pc_wave(A[k + 1], B[k + 1], C[k + 1], D[k + 1], 0.04f) && fabsf(A[k + 1]) < 0.9f) {
            float h = atan2f(A[k], A[k + 2]);
            int fwd = fabsf(wrap_pi(h - yaw)) < 0.35f, bk = fabsf(wrap_pi(h - yaw - 3.14159265f)) < 0.35f;
            float m = fabsf(B[k + 1] - A[k + 1]);
            if ((fwd || bk) && m > *vBest) { *vBest = m; *vOff = off; *vSub = sub < 0 ? -1 : k * 4; *vK = sub < 0 ? k * 4 : 0; *vBack = bk; *vD1 = B[k + 1] - A[k + 1]; }
        }
        float a = A[k];
        if (a == a && fabsf(a) < 1.6f && pc_wave(a, B[k], C[k], D[k], 0.05f) && fabsf(B[k] - A[k]) < 1.6f && fabsf(C[k]) < 1.6f) {
            float m = fabsf(B[k] - A[k]);
            if (m > *aBest) { *aBest = m; *aOff = off; *aSub = sub < 0 ? -1 : k * 4; *aK = sub < 0 ? k * 4 : 0; *aD1 = B[k] - A[k]; }
        }
    }
}
static void pc_finish(void *soldier)
{
    float yaw = soldier_yaw(soldier);
    int vOff = -1, vSub = -1, vK = 0, vBack = 0, aOff = -1, aSub = -1, aK = 0; float vBest = 0, aBest = 0, vD1 = 0, aD1 = 0;
    pc_consider(g_pcIn[0], g_pcIn[1], g_pcIn[2], g_pcIn[3], 0x800, -1, -1, yaw, &vOff, &vSub, &vK, &vBest, &vBack, &vD1, &aOff, &aSub, &aK, &aBest, &aD1);
    if (vOff == -1 && vBest > 0) vOff = vK;   // inline: the offset is the float's own
    if (aOff == -1 && aBest > 0) aOff = aK;
    for (int j = 0; j < PC_SLOTS; j++) {
        if (!g_pcPtr[0][j] || g_pcPtr[0][j] != g_pcPtr[1][j] || g_pcPtr[1][j] != g_pcPtr[2][j] || g_pcPtr[2][j] != g_pcPtr[3][j]) continue;
        float vb = vBest, ab = aBest;
        pc_consider(g_pcObj[0][j], g_pcObj[1][j], g_pcObj[2][j], g_pcObj[3][j], PC_SUB, j * 8, 0, yaw, &vOff, &vSub, &vK, &vBest, &vBack, &vD1, &aOff, &aSub, &aK, &aBest, &aD1);
        if (vBest > vb) vOff = j * 8;
        if (aBest > ab) aOff = j * 8;
    }
    g_pc.tries++;
    int isVec = vBest > 0, off = isVec ? vOff : aOff, sub = isVec ? vSub : aSub;
    if (!isVec && aBest <= 0) { H->log("pitch: nothing moved with the pitch input, in the soldier or one pointer away (try %d)", g_pc.tries); return; }
    float d1 = isVec ? (vBack ? -vD1 : vD1) : aD1;   // change of elevation (vector) / of the angle for + input
    int up = d1 > 0 ? 1 : -1;
    static int lastOff = -2, lastSub = -2, agree;
    if (off == lastOff && sub == lastSub) agree++; else { lastOff = off; lastSub = sub; agree = 1; }
    H->log("pitch: %s at soldier %s%#x%s%#x (+input %s, change %.3f) - %d agreeing run(s)", isVec ? "view vector" : "angle",
           sub < 0 ? "+" : "*(+", off, sub < 0 ? "" : ") +", sub < 0 ? 0 : sub, up > 0 ? "raises it" : "lowers it", d1, agree);
    if (agree >= 2) {
        g_pvOff = off; g_pvSub = sub; g_pvBack = isVec ? vBack : 0; g_pvUp = up; g_pvAngle = !isVec;
        engine_save();
        H->log("pitch: FOUND (%s) - bots aim up and down now", isVec ? "view vector" : "angle; up assumed to be the + input side");
    }
}
static int pc_bot_ok(int i);
static int pc_running(int i) { return g_pc.bot == i && g_pc.phase > 0; }
// Returns 1 while it controls bot i (the brain leaves it standing).
static int pc_tick(int i, Bot *b, void *soldier)
{
    if (g_pvOff >= 0) return 0;
    ULONGLONG t = now_ms();
    if (g_pc.phase == 0) {
        if (t < g_pc.nextAt || g_pc.tries >= 12) return 0;
        if (!pc_bot_ok(i)) return 0;   // an idle bot, not hurt lately
        g_pc.bot = i; g_pc.soldier = soldier; g_pc.phase = 1; g_pc.at = H->frame;
    }
    if (g_pc.bot != i) return 0;
    if (g_pc.soldier != soldier) { g_pc.phase = 0; g_pc.bot = -1; g_pc.nextAt = t + 5000; return 0; }
    unsigned f = H->frame - g_pc.at;
    b->fwd = b->strafe = b->turn = 0; b->buttons = 0;
    b->pitch = 0;
    if (f == 10) pc_snap(soldier, 0);
    else if (f > 10 && f <= 30) b->pitch = 0.6f;
    else if (f == 33) pc_snap(soldier, 1);
    else if (f > 33 && f <= 73) b->pitch = -0.6f;
    else if (f == 76) pc_snap(soldier, 2);
    else if (f > 76 && f <= 96) b->pitch = 0.6f;
    else if (f == 99) pc_snap(soldier, 3);
    else if (f > 99) { pc_finish(soldier); g_pc.phase = 0; g_pc.bot = -1; g_pc.nextAt = t + 20000; return 0; }
    return 1;
}
// Elevation of the soldier's view (radians, + up), or NAN while unknown.
static float view_elevation(void *soldier)
{
    if (g_pvOff < 0) return NAN;
    const float *v;
    if (g_pvSub < 0) v = (const float *)((char *)soldier + g_pvOff);
    else {
        if (!rd_ok((char *)soldier + g_pvOff, 8)) return NAN;
        uintptr_t p = *(uintptr_t *)((char *)soldier + g_pvOff);
        if (!heap_ptr(p)) return NAN;
        v = (const float *)(p + g_pvSub);
    }
    if (!rd_ok(v, 12)) return NAN;
    if (g_pvAngle) return v[0];   // angle (radians; taken as + up, the side the + input moves it, see g_pvUp)
    float y = fmaxf(-1, fminf(1, v[1]));
    return g_pvBack ? -asinf(y) : asinf(y);
}

// ---------------------------------------------------------------- per-bot combat state
enum { CS_IDLE, CS_FIGHT, CS_COVER_RUN, CS_COVER_HOLD, CS_CHASE };
static const char *kCsNames[] = { "idle", "fight", "to cover", "in cover", "chasing" };
typedef struct Fight {
    unsigned supplyBursts;
    ULONGLONG lowCoverAt; int lowCover;   // a low wall toward the enemy (duck behind it)
    void *soldier;
    int state;
    void *target;                // enemy ServerPlayer*
    unsigned otherContacts;
    ULONGLONG seenAt, firstSeenAt, lookAt, burstEnd, pauseEnd, stateAt, dodgeEnd, peekEnd, peekNext, coverNext;
    float threat[3], goal[3];
    float hp, hpPrev;
    ULONGLONG hurtAt, alertUntil;
    void *hitBy;                 // who shot us last (from the server's damage handler, core.c)
    int hitsTaken, coverTries, dodgeDir, visible;
    float tgtHpAtHit;
    float aimH;                  // aim this high on the target: the part of it last seen (chest 1.15, head 1.5)
    ULONGLONG reloadAt;          // tactical reload done for the last fight
    // locked heading
    ULONGLONG lastFireAt;
    ULONGLONG lockSince, lockActAt; float lockYaw; int locked, lockTry, lockAct;
    float burstMul;   // learned burst length, for the burst it starts
} Fight;
static Fight g_fight[MAX_BOTS];
static int pc_bot_ok(int i) { return g_fight[i].state == CS_IDLE && !g_fight[i].locked && g_fight[i].soldier && now_ms() - g_fight[i].hurtAt > 5000; }
static unsigned g_cStats[8];     // since the last "bots": shots begun, cover taken, cover not found, peeks, unlocks, chases
static int g_unlockOk[24];       // pseudo-player actions that freed a locked heading, and how often
static const int kUnlockActs[] = { 9, 10, 2, 8, 13 };   // switch weapon, switch inventory, jump, reload, change entry

static void fight_set(int i, Fight *f, int state)
{
    if (f->state != state) { f->state = state; f->stateAt = now_ms(); }
    (void)i;
}

static int player_alive_enemy(void *pl, int team)
{
    int t = FIELD(pl, OFF_PLAYER_TEAM, int);
    return t && t != team && bot_soldier(pl) != NULL;
}

// Eye-to-body line of sight (the ray ignores characters: any hit short of the target is in the way).
static int clear_line(const float *a, const float *b)
{
    float hit[3];
    if (!ray_cast(a, b, hit, NULL)) return 1;
    float dx = b[0] - hit[0], dy = b[1] - hit[1], dz = b[2] - hit[2];
    return dx * dx + dy * dy + dz * dz < 0.6f * 0.6f;
}
// 1 chest in sight, 2 only the head (behind a low wall / crouched behind cover), 0 neither
static int sees(const float *eye, const float *tp)
{
    float chest[3] = { tp[0], tp[1] + 1.2f, tp[2] }, head[3] = { tp[0], tp[1] + 1.6f, tp[2] };
    return clear_line(eye, chest) ? 1 : clear_line(eye, head) ? 2 : 0;
}

// The enemy this bot fights now: the current one while it stays in sight; else the nearest visible one in the field of
// view (any direction within 8 m, or while just hurt). Rays are spread: each bot looks every 120 ms.
static void *pick_enemy(int i, Fight *f, void *soldier, int team, float *distOut)
{
    const float *p = soldier_pos(soldier);
    float eye[3] = { p[0], p[1] + 1.6f, p[2] }, yaw = soldier_yaw(soldier);
    ULONGLONG t = now_ms();
    int alert = t - f->hurtAt < 2500 || t < f->alertUntil;
    if (t < f->lookAt) {   // between looks: keep the current target while it is alive
        if (f->target && player_alive_enemy(f->target, team)) { *distOut = dist2d(p, soldier_pos(bot_soldier(f->target))); return f->visible ? f->target : NULL; }
        return NULL;
    }
    f->lookAt = t + (H->botCount > 40 ? 180 : 120) + (i % 4) * 10;   // (60 bots: looks a little less often - the server was 85% busy)
    void *best = NULL; float bestD = 0;
    // Keep the strongest contacts first. In a crowd, rotate the last two checks
    // so the same blocked sightlines cannot consume every look.
    struct { void *pl; float score, d; } c[64];
    int nc = 0;
    for (int j = 0; j < g_playerCount && nc < 64; j++) {
        void *pl = g_players[j];
        if (!player_alive_enemy(pl, team)) continue;
        const float *q = soldier_pos(bot_soldier(pl));
        float d = dist2d(p, q);
        if (d > P->detectRange * (alert ? 1.2f : 1.0f) || fabsf(q[1] - p[1]) > 40) continue;
        float ang = fabsf(wrap_pi(atan2f(q[0] - p[0], q[2] - p[2]) - yaw)) * 57.29578f;
        if (pl != f->target && d > 12 && !alert && ang > P->fov * 0.5f) continue;
        c[nc].pl = pl; c[nc].d = d; c[nc].score = d - (pl == f->target ? 25.0f : 0) - (pl == f->hitBy && t - f->hurtAt < 5000 ? 40.0f : 0);
        // Only prioritize a pursued carrier among ordinary visible candidates.
        if(team==1 && g_bot[i].pursuitTarget==pl && t<g_bot[i].pursuitUntil)c[nc].score-=22.f;
        nc++;
    }
    for (int rays = 0; rays < 8 && rays < nc; rays++) {
        int m = rays;
        if (nc > 8 && rays >= 6) m = 6 + f->otherContacts++ % (unsigned)(nc - 6);
        else for (int k = rays + 1; k < nc; k++) if (c[k].score < c[m].score) m = k;
        if (m != rays && (nc <= 8 || rays < 6)) { void *tp = c[m].pl; float ts = c[m].score, td = c[m].d; c[m] = c[rays]; c[rays].pl = tp; c[rays].score = ts; c[rays].d = td; }
        int chosen=nc>8 && rays>=6?m:rays;
        g_seenInRange++;
        int part = sees(eye, soldier_pos(bot_soldier(c[chosen].pl)));
        if (!part) { g_seenBlocked++; continue; }
        best = c[chosen].pl; bestD = c[chosen].d; f->aimH = part == 2 ? 1.5f : 1.15f;
        break;
    }
    f->visible = best != NULL;
    if (best) {
        if (best != f->target) { f->target = best; f->firstSeenAt = t; }
        f->seenAt = t;
        memcpy(f->threat, soldier_pos(bot_soldier(best)), 12);
    }
    *distOut = bestD;
    return best;
}

// From the server's damage handler (core.c): a soldier was hit by `giver` (a ServerPlayer, or NULL). If it is one of
// our bots, it knows at once that it was hit and by whom - no waiting for the health value to drop.
static int is_bot_player(void *pl);   // human_routes.inc
static unsigned g_botHits, g_fireFrames;   // hits bots landed / frames bots held fire ("combat" dump)
static void combat_note_hit(void *victim, void *giver)
{
    for (int i = 0; i < H->botCount; i++) {
        if (!victim || bot_soldier_raw(H->bots[i]) != victim) continue;
        Fight *f = &g_fight[i];
        ULONGLONG t = now_ms();
        if (t - f->hurtAt > 300) f->hitsTaken++;   // (a shotgun's pellets are one hit)
        f->hurtAt = t;
        if (giver && giver != H->bots[i]) f->hitBy = giver;
        break;
    }
    if (giver && is_bot_player(giver)) g_botHits++;
}

// "raydiff": does the ray flag set change what a bot can see? Every bot to every enemy within 150 m, eye to chest, with
// the usual flags and with other sets. (Black Friday: bots shot at walls - a wall the sight ray passes through?)
// "groundprobe": what is under each bot - a ray from 2 m above to 4 m below: the hit height and the physics body's
// class (vtable). On water maps the bots in the sea stand on a different class: that is the water surface.
static void ground_probe(void)
{
    for (int i = 0; i < H->botCount; i++) {
        void *s = bot_soldier(H->bots[i]);
        if (!s) continue;
        const float *p = soldier_pos(s), *v = (const float *)((char *)s + OFF_SOLDIER_VELOCITY);
        float a[3] = { p[0], p[1] + 2, p[2] }, b[3] = { p[0], p[1] - 4, p[2] }, h[3];
        int hit = ray_cast(a, b, h, NULL);
        uintptr_t body = hit ? *(uintptr_t *)g_lastHit.rest : 0, vt = body && !IsBadReadPtr((void *)body, 8) ? *(uintptr_t *)body : 0;
        H->log("ground: %s at %.1f %.1f %.1f speed %.1f - %s %.1f m below, body vt %#llx", (char *)H->bots[i] + OFF_PLAYER_NAME, p[0], p[1], p[2],
               sqrtf(v[0] * v[0] + v[2] * v[2]), hit ? "hit" : "nothing", hit ? p[1] - h[1] : 0.0f, (unsigned long long)(vt ? vt - H->image : 0));
    }
}

static void humans_dump(void)
{
    for (int j = 0; j < g_playerCount; j++) {
        void *pl = g_players[j];
        int bot = 0;
        for (int i = 0; i < H->botCount; i++) bot |= H->bots[i] == pl;
        if (bot) continue;
        void *s = bot_soldier_raw(pl);
        H->log("human: %s team %d soldier %p, takes input %d, health %.0f, counts as alive %d", (char *)pl + OFF_PLAYER_NAME, FIELD(pl, OFF_PLAYER_TEAM, int),
               s, s ? soldier_takes_input(s) : -1, s ? soldier_health(s) : -1.0f, bot_soldier(pl) != NULL);
    }
}
static void raydiff(void)
{
    static const int sets[4] = { 0x10 | 0x20 | 0x80, 0x10 | 0x20 | 0x80 | 0x1, 0x10 | 0x20, 0x20 };
    unsigned clear[4] = { 0 }, pairs = 0, differ[4] = { 0 };
    int saved = g_rayFlags;
    for (int i = 0; i < H->botCount && pairs < 400; i++) {
        void *s1 = bot_soldier(H->bots[i]);
        if (!s1) continue;
        int team = FIELD(H->bots[i], OFF_PLAYER_TEAM, int);
        const float *p = soldier_pos(s1);
        float eye[3] = { p[0], p[1] + 1.6f, p[2] };
        for (int j = 0; j < g_playerCount && pairs < 400; j++) {
            if (!player_alive_enemy(g_players[j], team)) continue;
            const float *q = soldier_pos(bot_soldier(g_players[j]));
            if (dist2d(p, q) > 150) continue;
            float chest[3] = { q[0], q[1] + 1.2f, q[2] };
            int vis[4];
            for (int k = 0; k < 4; k++) { g_rayFlags = sets[k]; vis[k] = clear_line(eye, chest); clear[k] += vis[k]; }
            for (int k = 1; k < 4; k++) differ[k] += vis[k] != vis[0];
            pairs++;
        }
    }
    g_rayFlags = saved;
    humans_dump();
    H->log("raydiff: %u pair(s); clear with %#x: %u, %#x: %u (%u differ), %#x: %u (%u differ), %#x: %u (%u differ)", pairs,
           sets[0], clear[0], sets[1], clear[1], differ[1], sets[2], clear[2], differ[2], sets[3], clear[3], differ[3]);
}

// ---------------------------------------------------------------- cover (AltBotMod V34 find_cover)
static int find_cover(int i, void *soldier, const float *threatEye, float *out)
{
    (void)i;
    if (!g_nav || g_navBuilding) return 0;
    const float *me = soldier_pos(soldier);
    float myD = dist2d(me, threatEye), best = 1e9f;
    int found = 0;
    static const float radii[6] = { 0, 4, 8, 12, 16, 22 };
    for (int r = 0; r < 6; r++)
        for (int a = 0; a < (r ? 12 : 1); a++) {
            float ang = a * 0.5235988f + r * 0.26f, pt[3];
            if (!r) memcpy(pt, me, 12);
            else if (!nav_snap(g_nav, me[0] + sinf(ang) * radii[r], me[1], me[2] + cosf(ang) * radii[r], pt)) continue;
            if (fabsf(pt[1] - me[1]) > 1.35f) continue;
            float td = dist2d(pt, threatEye);
            if (td < 10 || (r && td < myD - 2)) continue;   // not towards the threat
            float hit[3], chest[3] = { pt[0], pt[1] + 1.0f, pt[2] }, low[3] = { pt[0], pt[1] + 0.6f, pt[2] };
            // Covered (crouched): the threat's ray to our crouched chest stops within 2.5 m in front of the spot.
            if (!ray_cast(threatEye, chest, hit, NULL) || dist2d(hit, pt) > 2.5f || !ray_cast(threatEye, low, NULL, NULL)) continue;
            float score = radii[r] + (myD - td) * 0.3f;
            if (r && !nav_direct_route(g_nav, ray_cast, me, pt)) continue;   // not a straight walk: a little dearer
            if (score < best) { best = score; memcpy(out, pt, 12); found = 1; }
        }
    return found;
}
// No cover near (cautious bots): fall back 15 m directly away from the threat, onto the grid.
static int find_fallback(void *soldier, const float *threat, float *out)
{
    if (!g_nav || g_navBuilding) return 0;
    const float *me = soldier_pos(soldier);
    float dx = me[0] - threat[0], dz = me[2] - threat[2], l = sqrtf(dx * dx + dz * dz);
    if (l < 0.5f) return 0;
    for (int k = 0; k < 3; k++) {
        float side = (k == 1 ? 0.6f : k == 2 ? -0.6f : 0), x = dx / l + side * dz / l, z = dz / l - side * dx / l;
        if (nav_snap(g_nav, me[0] + x * 15, me[1], me[2] + z * 15, out) && fabsf(out[1] - me[1]) < 3) return 1;
    }
    return 0;
}

static int go_cover(int i, Fight *f, void *soldier, const char *why)
{
    ULONGLONG t = now_ms();
    if (t < f->coverNext) return 0;
    f->coverNext = t + 1500;
    static unsigned searchedAt;   // one cover search per frame across all bots (up to ~140 rays)
    if (searchedAt == H->frame) return 0;
    searchedAt = H->frame;
    float eye[3] = { f->threat[0], f->threat[1] + 1.6f, f->threat[2] }, spot[3];
    int fallback = 0;
    if (!find_cover(i, soldier, eye, spot)) {
        if (g_set.aggression > 0 || !find_fallback(soldier, f->threat, spot)) { g_cStats[2]++; return 0; }
        fallback = 1;
    }
    memcpy(f->goal, spot, 12);
    fight_set(i, f, CS_COVER_RUN);
    f->hitsTaken = 0;
    f->coverTries++;
    g_cStats[1]++;
    if (g_cStats[1] < 60)
        H->log("cover: %s %s %.0f m away (%s, health %.0f)", (char *)H->bots[i] + OFF_PLAYER_NAME, fallback ? "falls back" : "takes cover",
               dist2d(soldier_pos(soldier), spot), why, f->hp);
    return 1;
}

// combat owns the bot's destination (cover, fallback, chase): brain.inc's choose_target asks here first.
static int combat_target(int i, Bot *b)
{
    Fight *f = &g_fight[i];
    if (!g_set.combat || f->soldier != bot_soldier(b->player)) return 0;
    if (f->state != CS_COVER_RUN && f->state != CS_COVER_HOLD && f->state != CS_CHASE) return 0;
    if (dist2d(b->target, f->goal) > 1 || b->targetFlag != -2) b->npts = 0;
    memcpy(b->target, f->goal, 12);
    b->targetFlag = -2;
    return 1;
}

// ---------------------------------------------------------------- locked heading
static void lock_tick(int i, Bot *b, Fight *f, void *soldier)
{
    ULONGLONG t = now_ms();
    float yaw = soldier_yaw(soldier);
    if (yaw != f->lockYaw || fabsf(b->turn) < 0.5f) {
        if (f->locked && yaw != f->lockYaw) {
            f->locked = 0;
            H->log("lock: %s free after %.1f s", (char *)b->player + OFF_PLAYER_NAME, (t - f->lockSince) / 1000.0);
            if (f->lockAct) { g_unlockOk[f->lockAct]++; g_cStats[4]++; if (g_cStats[4] < 30) H->log("heading: %s turns again after action %d", (char *)b->player + OFF_PLAYER_NAME, f->lockAct); }
        }
        f->lockYaw = yaw; f->lockSince = t; f->lockAct = 0;
        return;
    }
    if (t - f->lockSince < 1500) return;
    if (!f->locked) {
        f->locked = 1; f->lockTry = 0; f->lockActAt = 0;
        static unsigned logged;
        if (logged++ < 80) {
            const float *v = (const float *)((char *)soldier + OFF_SOLDIER_VELOCITY);
            H->log("lock: %s stuck at yaw %.2f (takes input %d) - state %s, buttons %#x, pitch in %.2f, input %.2f %.2f %.2f, speed %.1f, health %.0f, action %d, last fire %.1f s ago",
                   (char *)b->player + OFF_PLAYER_NAME, yaw, soldier_takes_input(soldier), kCsNames[f->state], b->buttons, b->pitch, b->fwd, b->strafe, b->turn,
                   sqrtf(v[0] * v[0] + v[2] * v[2]), f->hp, b->action, f->lastFireAt ? (t - f->lastFireAt) / 1000.0 : -1.0);
        }
    }
    if (t < f->lockActAt) { if (t < f->lockActAt - 900) b->action = f->lockAct; return; }
    // The action that worked most often first, then the rest in turn.
    int order[8], n = 0, bestA = 0;
    for (int k = 0; k < (int)(sizeof kUnlockActs / sizeof *kUnlockActs); k++) if (g_unlockOk[kUnlockActs[k]] > g_unlockOk[bestA]) bestA = kUnlockActs[k];
    if (bestA) order[n++] = bestA;
    for (int k = 0; k < (int)(sizeof kUnlockActs / sizeof *kUnlockActs); k++) if (kUnlockActs[k] != bestA) order[n++] = kUnlockActs[k];
    f->lockAct = order[f->lockTry++ % n];
    f->lockActAt = t + 1200;
    b->action = f->lockAct;
}

#include "aimlearn.inc"
static unsigned g_hitsBy[MAX_BOTS];   // gunner_heli.inc
// ---------------------------------------------------------------- the fight itself
static void aim_at(Bot *b, Fight *f, void *soldier, void *enemySoldier, float d, float *yawErr, float *pitchErr)
{
    const float *p = soldier_pos(soldier), *q = soldier_pos(enemySoldier);
    const float *v = (const float *)((char *)enemySoldier + OFF_SOLDIER_VELOCITY);
    AimLearn *sal = al_soldier(); const AimBand *sb = sal ? &sal->b[al_band(d)] : NULL;
    float lead = (d / 600.0f + 0.08f) * (sb ? sb->v[0] : 1), aim[3] = { q[0] + v[0] * lead, q[1] + (f && f->aimH > 0 ? f->aimH : 1.15f) + (sb ? sb->v[1] : 0), q[2] + v[2] * lead };
    float eye[3] = { p[0], p[1] + 1.6f, p[2] };
    float want = atan2f(aim[0] - eye[0], aim[2] - eye[2]) + (sb ? sb->v[2] : 0), err = wrap_pi(want - soldier_yaw(soldier));
    b->turn = turn_input(soldier_yaw(soldier), want, P->turnGain);
    // Fine aim at range: the plain gain turns too slowly for the last half metre (aimlog, 2026-10-24: 0.5 - 0.9 m off at
    // 30 - 50 m, turn input 0.05) - a small error gets a firmer correction.
    if (fabsf(err) * d > 0.15f && fabsf(b->turn) > 1e-4f && fabsf(b->turn) < 0.12f) b->turn *= fminf(0.12f / fabsf(b->turn), 3.0f);
    *yawErr = err;
    float el = view_elevation(soldier);
    if (el == el) {
        float wantEl = atan2f(aim[1] - eye[1], fmaxf(0.5f, dist2d(eye, aim)));
        *pitchErr = wantEl - el;
        b->pitch = fmaxf(-1, fminf(1, g_pvUp * *pitchErr * 3.0f));
        // (a 0.02 dead band left 0.3 - 0.7 m pitch errors at 80 - 100 m uncorrected: scale small errors up instead)
        if (fabsf(*pitchErr) * d < 0.1f) b->pitch = 0;
        else if (fabsf(b->pitch) < 0.06f) b->pitch = b->pitch < 0 ? -0.06f : 0.06f;
    } else { *pitchErr = 0; b->pitch = 0; }
}

static void fire_control(Bot *b, Fight *f, float d, float yawErr, float pitchErr, int locked)
{
    ULONGLONG t = now_ms();
    if (locked || d > P->engageRange || t - f->firstSeenAt < (ULONGLONG)(P->reaction * 1000)) return;
    float margin = P->aimMargin * (d < 12 ? 2.0f : 1.0f);
    // (yaw allowance 2.5x margin = 1 m: at 30 m+ most of those shots missed a 0.5 m wide body - 1.7 hits per 100 frames)
    float yawK = d < 12 ? 2.5f : d < 30 ? 1.6f : 1.0f, pitchK = d < 12 ? 4.0f : 2.0f;
    if (fabsf(yawErr) * fmaxf(d, 1) > margin * yawK || fabsf(pitchErr) * fmaxf(d, 1) > margin * pitchK) { f->burstEnd = 0; return; }
    if (t < f->pauseEnd) return;
    { AimLearn *sal = al_soldier(); if (!f->burstEnd) f->burstMul = sal ? sal->b[al_band(d)].v[3] : 1; }
    if (!f->burstEnd) { if (f->supplyBursts < 1000) f->supplyBursts++; f->burstEnd = t + (ULONGLONG)(P->burstMs * f->burstMul * (d > 60 ? 0.5f : 1.0f)); g_cStats[0]++; }
    if (t < f->burstEnd) {
        // Release every 4th frame in a burst: semi-automatic guns fire on each press, automatic ones barely notice.
        if ((H->frame & 3) != 3) { b->buttons |= BTN_FIRE; f->lastFireAt = t; g_fireFrames++; }
        { static ULONGLONG logAt; static unsigned logged; if (t > logAt && logged < 200) { logAt = t + 1500; logged++; H->log("aimlog: %s d %.0f yawoff %.2f m pitchoff %.2f m fwd %.1f strafe %.1f turn %.2f pitch %.2f", (char *)b->player + OFF_PLAYER_NAME, d, yawErr * d, pitchErr * d, b->fwd, b->strafe, b->turn, b->pitch); } }
        return;
    }
    f->burstEnd = 0;
    f->pauseEnd = t + P->pauseMs + (d > 60 ? 150 : 0);
}

static void close_moves(int i, Bot *b, Fight *f, float d, const float *p, const float *q)
{
    ULONGLONG t = now_ms();
    (void)p; (void)q;
    if (g_set.aggression == 2 && d < 7) {   // push in, knife at arm's length
        b->fwd = 0.8f; b->strafe = 0;
        if (d < 2.0f) b->buttons |= BTN_MELEE;
        return;
    }
    b->fwd = d < 4 ? -0.4f : 0;
    if (P->strafe <= 0) { b->strafe = 0; return; }
    if (t >= f->dodgeEnd) {
        unsigned r = (unsigned)(t / 37) * 2654435761u + i * 40503u;
        f->dodgeDir = f->dodgeDir ? 0 : ((r >> 7) & 1 ? 1 : -1);   // step, rest, step...
        f->dodgeEnd = t + (f->dodgeDir ? 350 + (r >> 9) % 450 : 250 + (r >> 13) % 500);
    }
    b->strafe = f->dodgeDir * P->strafe;
}

// Replaces brain.inc's engage(): runs after steering every frame for a live bot. Sets b->enemy while fighting.
// ---------------------------------------------------------------- grenades
// A bot throws a grenade (pseudo-player action 12, ThrowGrenade) at an enemy 12 - 35 m away who just ducked out of
// sight, or at two or more enemies bunched within 6 m of each other. Faces the spot first; one every 25 s per bot (the
// loadout decides whether it has any - nothing happens when it doesn't).
#define PP_ACT_GRENADE 12
static ULONGLONG g_nadeNext[MAX_BOTS], g_nadeUntil[MAX_BOTS];
static float g_nadeAt[MAX_BOTS][3];
static unsigned g_nades;
static int grenade_tick(int i, Bot *b, void *soldier)
{
    ULONGLONG t = now_ms();
    if (t >= g_nadeUntil[i]) return 0;
    const float *p = soldier_pos(soldier);
    b->turn = turn_input(soldier_yaw(soldier), atan2f(g_nadeAt[i][0] - p[0], g_nadeAt[i][2] - p[2]), 3.0f);
    b->fwd = b->strafe = 0;
    if (g_nadeUntil[i] - t < 450) b->action = PP_ACT_GRENADE;   // after turning to face it
    return 1;
}
static void grenade_consider(int i, Bot *b, Fight *f, void *soldier, int team, int visible)
{
    ULONGLONG t = now_ms();
    if (t < g_nadeNext[i] || !f->target || !player_alive_enemy(f->target, team)) return;
    const float *p = soldier_pos(soldier), *q = visible ? soldier_pos(bot_soldier(f->target)) : f->threat;
    float d = dist2d(p, q);
    if (d < 12 || d > 35 || fabsf(q[1] - p[1]) > 6) return;
    int bunch = 0;
    for (int j = 0; j < g_playerCount; j++)
        if (player_alive_enemy(g_players[j], team) && dist2d(soldier_pos(bot_soldier(g_players[j])), q) < 6) bunch++;
    int ducked = !visible && t - f->seenAt < 3000;
    if (!ducked && bunch < 2) return;
    g_nadeNext[i] = t + 25000 + (i * 977) % 5000;
    g_nadeUntil[i] = t + 1100;
    memcpy(g_nadeAt[i], q, 12);
    if (g_nades++ < 30) H->log("grenade: %s throws at %.0f m (%s)", (char *)b->player + OFF_PLAYER_NAME, d, ducked ? "it ducked into cover" : "enemies bunched up");
    (void)b;
}

// ---------------------------------------------------------------- launchers and gadgets
// the tester: "use all kinds of equipment including launchers" / "if enemies are behind breakable walls, why not use a grenade
// launcher". Hardline's inputs EIASwitchToGrenadeLauncher / EIASwitchToDynamicGadget1/2 / EIASwitchToPrimaryWeapon
// (hashes from the Concept names, same scheme as EIAFire) select the item; fire uses it. The loadout decides what is
// there: a bot without a launcher just fires its gun once and switches back.
//   Launcher: the enemy it was fighting went out of sight in the last 5 s, 10 - 70 m away, and the line to him stops
//             within 4 m of him (he is just behind a wall / car / crate), or 2+ enemies bunched within 6 m at 20 - 70 m.
//             Every 20 s per bot. Aimed high for the drop (about d^2 / 1150 m).
// Support gadgets are selected from the Hardline customization slots.
enum { GS_NONE, GS_LAUNCHER, GS_GADGET };
typedef struct GearUse {
    int kind, slot, support, fired, cancelled;
    ULONGLONG at, next, supplyNext, supplyCheckAt, firedAt;
    float to[3];
    void *asset;
    const char *site;
    int tripSlot;
    ULONGLONG packAt, visitUntil, tripUntil, tripCheck, tripProbe;
    float via[3];
    int useVia;
} GearUse;
static GearUse g_gear[MAX_BOTS];
static unsigned g_launches, g_supplyDrops, g_farIgnored;
static struct { float p[3]; int team, kind; void *owner; ULONGLONG at; } g_supplyDropsNear[32];
static unsigned g_supplyDropNext;

static int gear_support(int i, Bot *b, const float *pos, const float *target, int support, ULONGLONG t)
{
    GearUse *g = &g_gear[i];
    if (g->kind != GS_NONE || (support!=KIT_REVIVE && t < g->supplyNext)) return 0;
    int slot;
    void *asset = kit_find_gadget(b->player, support, &slot);
    if (!asset) return 0;
    g->kind = GS_GADGET;
    g->slot = slot;
    g->support = support;
    g->asset = asset; g->site = NULL;
    g->at = t;
    g->fired = g->cancelled = 0;
    g->firedAt = 0;
    memcpy(g->to, target ? target : pos, 12);
    return 1;
}
static void revive_attempt(int i, ULONGLONG now);
static int gear_tick(int i, Bot *b, void *soldier)
{
    GearUse *g = &g_gear[i];
    if (g->kind == GS_NONE) return 0;
    b->buttons |= BTN_GEAR_RELEASE;
    ULONGLONG t = now_ms(), e = t - g->at;
    const float *p = soldier_pos(soldier);
    b->fwd = b->strafe = 0;
    b->buttons &= ~(BTN_SPRINT | BTN_FIRE | BTN_ZOOM);
    if (g->kind == GS_GADGET && (!g->fired || g->support == KIT_REVIVE || g->support == KIT_REPAIR)) {
        int slot;
        if (kit_find_gadget(b->player, g->support, &slot) != g->asset || slot != g->slot) {
            b->buttons |= BTN_PRIMARY;
            g->kind = GS_NONE;
            return 1;
        }
    }

    if (e < 240) b->buttons |= g->kind == GS_LAUNCHER ? BTN_GL : g->slot == 1 ? BTN_GADGET1 : BTN_GADGET2;
    int reviving=g->kind==GS_GADGET && g->support==KIT_REVIVE;
    if(reviving)b->buttons|=BTN_CROUCH;
    float eye[3] = {p[0], p[1] + (reviving?1.1f:1.6f), p[2]}, d = dist2d(eye, g->to);
    float yaw = soldier_yaw(soldier);
    float want = d > 0.25f ? atan2f(g->to[0] - p[0], g->to[2] - p[2]) : yaw;
    float wantEl = atan2f(g->to[1] + 1.0f + d * d / 1150.0f - eye[1], fmaxf(0.5f, d));
    if (g->kind == GS_GADGET) wantEl = atan2f(g->to[1] - eye[1], fmaxf(0.55f, d));
    b->turn = turn_input(yaw, want, 3.0f);
    float el = view_elevation(soldier);
    if (isfinite(el)) b->pitch = fmaxf(-1, fminf(1, g_pvUp * (wantEl - el) * 3.0f));
    ULONGLONG primaryAt = g->at + 2600;
    if (g->kind == GS_LAUNCHER && e >= 1300 && e < 1600) b->buttons |= BTN_FIRE;
    if (g->kind == GS_GADGET) {
        int tool = g->support == KIT_REPAIR;
        int aligned = fabsf(wrap_pi(want - yaw)) < 0.50f && (!isfinite(el) || fabsf(wantEl - el) < 0.35f);
        if (!g->cancelled && e >= (g->support==KIT_REVIVE?780:1150) && (aligned || (g->support==KIT_REVIVE && g->fired)) &&
            (!g->firedAt ? e < 4500 : t - g->firedAt < (tool ? 3000 : g->support == KIT_REVIVE ? 1350 : 200))) {
            b->buttons |= BTN_FIRE;
            if (!g->fired) {
                radio_line(b,g->support==KIT_MED?"First aid here.":g->support==KIT_AMMO?"Ammo here.":g->support==KIT_REPAIR?"Repairing the vehicle.":"Using my revive kit.");
                g->fired = 1;
                g->firedAt = t;
                if (g->support==KIT_REVIVE) revive_attempt(i,t);
                g->supplyNext = t + (tool ? 6500 : 18000);
                char name[128];
                if (g_supplyDrops++ < 80) H->log("supply: %s uses %s in gadget %d", (char *)b->player + OFF_PLAYER_NAME,
                                               kit_asset_name(g->asset, name, sizeof name), g->slot);
                if (g->support == KIT_MED || g->support == KIT_AMMO) {
                    if (g->support == KIT_AMMO) {
                        for (int j=0;j<32;j++) if (g_supplyDropsNear[j].owner == b->player && g_supplyDropsNear[j].kind == KIT_AMMO) g_supplyDropsNear[j].at = 0;
                        H->log("ammo: %s used its ammo can %s at %.1f %.1f %.1f", (char *)b->player + OFF_PLAYER_NAME,
                               g->site ? g->site : "for a teammate", g->to[0],g->to[1],g->to[2]);
                    }
                    unsigned k = g_supplyDropNext++ % 32;
                    g_supplyDropsNear[k].owner = b->player;
                    g_supplyDropsNear[k].kind = g->support;
                    g_supplyDropsNear[k].team = FIELD(b->player, OFF_PLAYER_TEAM, int);
                    g_supplyDropsNear[k].at = t;
                    memcpy(g_supplyDropsNear[k].p, g->to, 12);
                }
            }
        }
        // One shorter retry for a missed pickup, with a fresh selection and release edge.
        if(reviving && g->firedAt && !g->cancelled){
            ULONGLONG elapsed=t-g->firedAt;
            if(elapsed>=1800 && elapsed<2100)b->buttons|=g->slot==1?BTN_GADGET1:BTN_GADGET2;
            if(elapsed>=2600 && elapsed<3200 && aligned)b->buttons|=BTN_FIRE;
        }
        primaryAt = g->firedAt ? g->firedAt + (tool ? 3300 : g->support == KIT_REVIVE ? 3650 : 850) : g->at + 4500;
        if (g->cancelled && primaryAt > t) {
            g->at = t - 4500;
            g->firedAt = 0;
            primaryAt = t;
        }
    }
    if (t >= primaryAt && t < primaryAt + 250) b->buttons |= BTN_PRIMARY;
    if (t >= primaryAt + 500) {
        if (g->kind == GS_GADGET && !g->fired) g->supplyNext = t + 2500;
        g->kind = GS_NONE;
    }
    b->why = g->kind == GS_LAUNCHER ? "grenade launcher" :
             g->support == KIT_MED ? "deploying first aid" :
             g->support == KIT_AMMO ? "deploying ammo" : g->support == KIT_REVIVE ? "reviving teammate" : "repairing vehicle";
    return 1;
}
static void launcher_consider(int i, Bot *b, Fight *f, void *soldier, int team, int visible)
{
    GearUse *g = &g_gear[i];
    ULONGLONG t = now_ms();
    if (g->kind != GS_NONE || t < g->next || !f->target || !player_alive_enemy(f->target, team)) return;
    const float *p = soldier_pos(soldier), *q = visible ? soldier_pos(bot_soldier(f->target)) : f->threat;
    float d = dist2d(p, q);
    if (d < 10 || d > 70 || fabsf(q[1] - p[1]) > 10) return;
    const char *why = NULL;
    if (!visible && t - f->seenAt > 300 && t - f->seenAt < 5000) {
        float eye[3] = { p[0], p[1] + 1.6f, p[2] }, chest[3] = { q[0], q[1] + 1.2f, q[2] }, hit[3];
        if (ray_cast(eye, chest, hit, NULL) && dist2d(hit, chest) < 4.0f) why = "behind a wall";
    }
    if (!why && d >= 20) {
        int bunch = 0;
        for (int j = 0; j < g_playerCount; j++)
            if (player_alive_enemy(g_players[j], team) && dist2d(soldier_pos(bot_soldier(g_players[j])), q) < 6) bunch++;
        if (bunch >= 2) why = "enemies bunched up";
    }
    if (!why) return;
    // (mp_hills 2026-10-26: 9 of 18 standing bots were standing for a launcher shot - each stops 3 s. One launch every
    // 60 - 80 s per bot, and at most one a second over all bots.)
    static ULONGLONG lastAny;
    if (t - lastAny < 1000) return;
    lastAny = t;
    g->kind = GS_LAUNCHER; g->at = t; g->next = t + 60000 + (b->seed % 20000);
    memcpy(g->to, q, 12);
    if (g_launches++ < 40) H->log("launcher: %s fires at %.0f m (%s)", (char *)b->player + OFF_PLAYER_NAME, d, why);
}
static int supply_near(int team, int kind, const float *pos, ULONGLONG t)
{
    for (int k = 0; k < 32; k++)
        if (g_supplyDropsNear[k].at && t - g_supplyDropsNear[k].at < 25000 &&
            g_supplyDropsNear[k].team == team && g_supplyDropsNear[k].kind == kind &&
            fabsf(g_supplyDropsNear[k].p[1] - pos[1]) < 1.7f &&
            dist2d(g_supplyDropsNear[k].p, pos) < 9) return 1;
    return 0;
}

// Walk to a recent friendly drop between fights. Reserve ammunition is not exposed by the
// bot controller, so use firing bursts since spawn or the last visit as the demand estimate.
static int ammo_trip(int i, Bot *b, void *soldier, int team, ULONGLONG t)
{
    Fight *f = &g_fight[i]; GearUse *g = &g_gear[i];
    if (!g_set.supplies || b->enemy || f->state != CS_IDLE || t-f->seenAt < 3500 ||
        g->kind != GS_NONE || b->inVehicle) { g->packAt = 0; return 0; }
    const float *p = soldier_pos(soldier);
    if (g->packAt) {
        int k = g->tripSlot;
        if (t > g->tripUntil || t-g->packAt > 25000 || g_supplyDropsNear[k].at != g->packAt ||
            g_supplyDropsNear[k].team != team) { g->packAt = 0; g->tripCheck = t+3500; return 0; }
        const float *spot = g_supplyDropsNear[k].p;
        if (g->useVia && dist2d(p,g->via)<0.8f) g->useVia = 0;
        const float *next = g->useVia ? g->via : spot;
        if (t >= g->tripProbe) {
            g->tripProbe = t+350;
            if (!foot_connector(p,next)) { g->packAt = 0; g->tripCheck=t+3500; return 0; }
        }
        if (!g->useVia && dist2d(p,spot)<2 && fabsf(p[1]-spot[1])<1.4f) {
            if (!g->visitUntil) g->visitUntil = t+2100;
            b->fwd = b->strafe = b->turn = 0; b->why = "at friendly ammo";
            if (t>=g->visitUntil) {
                H->log("ammo: %s visited the drop from %s and resumes its objective", (char *)b->player+OFF_PLAYER_NAME,
                       g_supplyDropsNear[k].owner && g_supplyDropsNear[k].owner==b->player ? "its own kit" : "a teammate");
                f->supplyBursts=0; g->packAt=0; g->tripCheck=t+8000;
            }
        } else { g->visitUntil=0; steer_towards(b,soldier,next); b->why="going to friendly ammo"; }
        b->buttons &= ~(BTN_SPRINT|BTN_FIRE); return 1;
    }
    if (f->supplyBursts < 2 || t < g->tripCheck) return 0;
    g->tripCheck=t+1600+b->seed%400;
    float nearest=f->supplyBursts >= 6 ? 30.0f : 16.0f; int best=-1, via=0;
    for (int k=0;k<32;k++) {
        if (!g_supplyDropsNear[k].at || t-g_supplyDropsNear[k].at>17000 || g_supplyDropsNear[k].kind!=KIT_AMMO ||
            g_supplyDropsNear[k].team!=team || g_supplyDropsNear[k].owner==b->player) continue;
        const float *q=g_supplyDropsNear[k].p; float dist=dist2d(p,q);
        if (dist >= nearest || fabsf(p[1]-q[1])>3.0f) continue;
        int users=0;
        for (int j=0;j<H->botCount;j++) if (g_gear[j].packAt==g_supplyDropsNear[k].at && g_gear[j].tripSlot==k && g_gear[j].tripUntil>t) users++;
        if (users>=2) continue;
        int needsVia=!foot_connector(p,q);
        if (needsVia) {
            if (!b->npts || b->wp>=b->npts) continue;
            const float *w=&b->path[3*b->wp]; dist=dist2d(p,w)+dist2d(w,q);
            if (dist>=nearest || !foot_connector(p,w) || !foot_connector(w,q)) continue;
        }
        best=k; nearest=dist; via=needsVia;
    }
    if (best<0) return 0;
    g->tripSlot=best; g->packAt=g_supplyDropsNear[best].at; g->tripUntil=t+12000;
    g->useVia=via; g->visitUntil=g->tripProbe=0;
    if (via) memcpy(g->via,&b->path[3*b->wp],12);
    H->log("ammo: %s heading %.1f m to friendly ammo after %u firing bursts",(char *)b->player+OFF_PLAYER_NAME,nearest,f->supplyBursts);
    return 0;
}

static void gadget_consider(int i, Bot *b, void *soldier)
{
    ULONGLONG t = now_ms();
    int team = FIELD(b->player, OFF_PLAYER_TEAM, int);
    const float *pos = soldier_pos(soldier);
    if (g_set.supplies && !supply_near(team, KIT_MED, pos, t))
        gear_support(i, b, pos, NULL, KIT_MED, t);
}

static void supply_consider(int i, Bot *b, void *soldier, int team)
{
    GearUse *g = &g_gear[i];
    ULONGLONG t = now_ms();
    if (g->kind != GS_NONE || t < g->supplyNext || t < g->supplyCheckAt) return;
    if (!g->supplyCheckAt) {
        g->supplyCheckAt = t + 3500 + b->seed % 4500;
        return;
    }
    g->supplyCheckAt = t + 2200;
    const float *pos = soldier_pos(soldier);
    int allies = 0, slot;
    float lowest = 85, med[3];
    int injured = 0;
    if (kit_find_gadget(b->player, KIT_MED, &slot) || kit_find_gadget(b->player, KIT_AMMO, &slot)) {
        for (int j = 0; j < g_playerCount; j++) {
            void *pl = g_players[j];
            if (pl == b->player || FIELD(pl, OFF_PLAYER_TEAM, int) != team || player_vehicle(pl, NULL)) continue;
            void *ally = bot_soldier(pl);
            if (!ally) continue;
            const float *q = soldier_pos(ally);
            float d = dist2d(q, pos);
            if (d > 4.5f || fabsf(q[1] - pos[1]) > 1.25f || !nav_segment_clear(ray_cast, pos, q)) continue;
            allies++;
            float hp = soldier_health(ally);
            if (hp > 0 && hp < lowest) { lowest = hp; memcpy(med, q, 12); injured = 1; }
        }
    }
    if (injured && !supply_near(team, KIT_MED, pos, t) && gear_support(i, b, pos, med, KIT_MED, t)) return;
    int atFlag = b->targetFlag >= 0 && dist2d(pos, b->target) < 9 && fabsf(pos[1] - b->target[1]) < 2;
    if (allies && atFlag && !supply_near(team, KIT_MED, pos, t) && gear_support(i, b, pos, NULL, KIT_MED, t)) return;
    int flag = supply_flag_site(pos), onRoute = b->npts > 1 && b->wp < b->npts;
    if ((!allies && flag < 0 && !onRoute) || b->inVehicle || player_in_vehicle(b->player) ||
        !kit_find_gadget(b->player,KIT_AMMO,&slot) || supply_near(team,KIT_AMMO,pos,t)) return;
    for (int o=0;o<H->botCount;o++) {
        GearUse *other=&g_gear[o];
        if (o!=i && H->bots[o] && FIELD(H->bots[o],OFF_PLAYER_TEAM,int)==team && other->kind==GS_GADGET &&
            other->support==KIT_AMMO && t-other->at<5000 && fabsf(other->to[1]-pos[1])<2 &&
            dist2d(other->to,pos)<12) return;
    }
    const float *toward = onRoute ? &b->path[3*b->wp] : b->target;
    float yaw=dist2d(pos,toward)>0.5f ? atan2f(toward[0]-pos[0],toward[2]-pos[2]) : soldier_yaw(soldier);
    for (int side=0;side<3;side++) {
        float a=yaw+(side==0 ? 0.65f : side==1 ? -0.65f : 0);
        float high[3]={pos[0]+sinf(a)*1.8f,pos[1]+1.0f,pos[2]+cosf(a)*1.8f};
        float low[3]={high[0],pos[1]-1.2f,high[2]},floor[3];
        if (!ray_cast(high,low,floor,NULL) || fabsf(pos[1]-floor[1])>0.8f || !foot_connector(pos,floor)) continue;
        if (gear_support(i,b,pos,floor,KIT_AMMO,t)) g->site=flag>=0 ? "by a flag" : onRoute ? "on a foot route" : "near allies";
        break;
    }
}

static void combat_tick_inner(int i, Bot *b, void *soldier, int team)
{
    if (!g_set.combat) { if (!gear_tick(i, b, soldier)) engage(i, b, soldier, team); return; }
    Fight *f = &g_fight[i];
    ULONGLONG t = now_ms();
    b->action = g_testAction;
    b->enemy = NULL;
    b->pitch = 0;
    if (pc_tick(i, b, soldier)) return;
    if (grenade_tick(i, b, soldier)) return;
    if (gear_tick(i, b, soldier)) return;
    {   // not aiming: bring the view back level (aim_at overrides this)
        float el = view_elevation(soldier);
        if (el == el && fabsf(el) > 0.05f) b->pitch = fmaxf(-0.5f, fminf(0.5f, -g_pvUp * el * 2.0f));
    }
    lock_tick(i, b, f, soldier);

    // Health and hits.
    float hp = soldier_health(soldier);
    f->hp = hp;
    if (hp >= 0 && f->hpPrev >= 0 && hp < f->hpPrev - 0.5f) { f->hurtAt = t; f->hitsTaken++; }
    f->hpPrev = hp;
    int hurt = hp >= 0 && hp < cover_below();
    int justHit = t - f->hurtAt < 1500;

    float d = 0;
    void *enemy = pick_enemy(i, f, soldier, team, &d);
    void *es = enemy ? bot_soldier(enemy) : NULL;
    const float *p = soldier_pos(soldier);

    switch (f->state) {
    case CS_COVER_RUN:
        b->buttons &= ~BTN_FIRE;
        if (dist2d(p, f->goal) < 1.3f && fabsf(p[1]-f->goal[1])<.9f) { fight_set(i, f, CS_COVER_HOLD); f->peekNext = t + (ULONGLONG)(P->coverHold * 1000); break; }
        if (t - f->stateAt > 9000) { fight_set(i, f, CS_IDLE); b->npts = 0; break; }   // could not get there
        if (es && d < 10) { fight_set(i, f, CS_FIGHT); break; }   // cornered: fight it out
        if (es && g_set.aggression > 0) { float ye, pe; aim_at(b, f, soldier, es, d, &ye, &pe); b->buttons &= ~BTN_FIRE; }
        b->enemy = enemy;
        return;
    case CS_COVER_HOLD: {
        b->fwd = b->strafe = 0;
        if (es && d < 9) { fight_set(i, f, CS_FIGHT); f->coverTries = 0; break; }
        if (justHit && f->hitsTaken >= 2) {   // the cover is not working
            if (g_set.aggression == 0 && f->coverTries < 3 && go_cover(i, f, soldier, "cover not working")) return;
            fight_set(i, f, CS_FIGHT); break;
        }
        int healed = hp < 0 || hp >= 85;
        if ((healed && t - f->stateAt > 2500) || t - f->stateAt > 15000) {
            fight_set(i, f, CS_IDLE); f->coverTries = 0; b->npts = 0;
            if (g_cStats[1] < 60) H->log("cover: %s leaves cover (health %.0f)", (char *)b->player + OFF_PLAYER_NAME, hp);
            break;
        }
        // Face where the threat was; pop up to shoot now and then.
        float want = atan2f(f->threat[0] - p[0], f->threat[2] - p[2]);
        b->turn = turn_input(soldier_yaw(soldier), want, 2.5f);
        int peeking = t < f->peekEnd;
        if (!peeking && g_set.peek && g_set.aggression > 0 && t >= f->peekNext && hp >= cover_below() * 0.7f) {
            f->peekEnd = t + 1400; f->peekNext = t + 1400 + (ULONGLONG)(P->coverHold * 1000); peeking = 1; g_cStats[3]++;
        }
        if (!peeking && hurt) gadget_consider(i, b, soldier);
        if (!peeking) {
            b->buttons&=~BTN_SPRINT;
            // Action 4 is prone. Keep it off steps and door thresholds.
            if(hurt && !b->doorId && !b->openingUntil && t-f->stateAt>450 &&
               t-f->stateAt<2300 && dist2d(p,f->threat)>20 && !b->action &&
               fabsf(p[1]-f->goal[1])<.25f && !b->brStage && !(b->buttons&(BTN_INTERACT|BTN_JUMP)))
                b->action=4;
            else b->buttons|=BTN_CROUCH;
            return;
        }
        if (es) { float ye, pe; aim_at(b, f, soldier, es, d, &ye, &pe); fire_control(b, f, d, ye, pe, 0); b->enemy = enemy; }
        return;
    }
    case CS_CHASE:
        if (es) { fight_set(i, f, CS_FIGHT); break; }
        if (dist2d(p, f->goal) < 2 || t - f->stateAt > 8000) { fight_set(i, f, CS_IDLE); b->npts = 0; }
        return;
    }

    if (!es) {
        if (f->state == CS_FIGHT) grenade_consider(i, b, f, soldier, team, 0);
        if (f->state == CS_FIGHT) { launcher_consider(i, b, f, soldier, team, 0); if (g_gear[i].kind) return; }
        if (f->state == CS_FIGHT) {
            // Lost sight: aggressive / normal bots go and look where it was (briefly), cautious ones carry on.
            // With flags to take, the flag comes first: only chase someone who was close (12 m), not across the map.
            if (g_set.aggression > 0 && t - f->seenAt < 4000 && f->target && player_alive_enemy(f->target, team) && dist2d(p, f->threat) > 4 &&
                (!conquest_flags() || dist2d(p, f->threat) < 12)) {
                memcpy(f->goal, f->threat, 12); fight_set(i, f, CS_CHASE); g_cStats[5]++; return;
            }
            fight_set(i, f, CS_IDLE);
        }
        // Between fights: reload (a full magazine for the next one rather than an empty click in the middle of it).
        if (f->state == CS_IDLE && f->lastFireAt && f->reloadAt < f->lastFireAt && t - f->lastFireAt > 2500 && t - f->seenAt > 2500 && !justHit) {
            f->reloadAt = t; b->buttons |= BTN_RELOAD;
        }
        // Between fights, teammates round it: drop a kit for them.
        if (f->state == CS_IDLE && !justHit && t - f->seenAt > 4000 && g_set.supplies) supply_consider(i, b, soldier, team);
        // Shot by someone we cannot see: turn to face whoever shot us (the damage handler tells who; else the nearest
        // enemy), look round for 3 s with the whole field of view, and get into cover when hurt or hit again.
        if (justHit) {
            void *who = f->hitBy && player_alive_enemy(f->hitBy, team) ? f->hitBy : NULL;
            float bd = 80;
            for (int j = 0; !who && j < g_playerCount; j++) {
                if (!player_alive_enemy(g_players[j], team)) continue;
                float dd = dist2d(p, soldier_pos(bot_soldier(g_players[j])));
                if (dd < bd) { bd = dd; who = g_players[j]; }
            }
            if (who) {
                const float *q = soldier_pos(bot_soldier(who));
                memcpy(f->threat, q, 12);
                b->turn = turn_input(soldier_yaw(soldier), atan2f(q[0] - p[0], q[2] - p[2]), 3.0f);
                f->alertUntil = t + 3000;
                f->lookAt = 0;   // look again now (pick_enemy) rather than at the next turn of the 120 ms cycle
                if (hurt || f->hitsTaken >= 2) go_cover(i, f, soldier, "shot from out of sight");
            }
        }
        return;
    }

    // On its way to a flag, an enemy far off (over 45 m) and not hitting it does not stop it: it keeps running its route
    // (the tester 2026-10-26: bots "stay still and do nothing" - on Desert 8 of a team stood at their spawn walking backwards at
    // half speed into a wall, aiming at an enemy 140 m behind them, their flag the other way). Ahead of it (within 60 deg
    // of where the route goes) it may still shoot on the move, at full pace.
    if (d > 45 && !justHit && t - f->hurtAt > 4000 && b->targetFlag >= 0 && dist2d(p, b->target) > 15 && b->npts && b->wp < b->npts) {
        const float *w = &b->path[b->wp * 3], *q0 = soldier_pos(es);
        float off = fabsf(wrap_pi(atan2f(q0[0] - p[0], q0[2] - p[2]) - atan2f(w[0] - p[0], w[2] - p[2])));
        if (off > 1.05f) {
            if (f->state == CS_FIGHT) fight_set(i, f, CS_IDLE);
            g_farIgnored++;
            return;
        }
        b->enemy = enemy;
        float ye, pe;
        aim_at(b, f, soldier, es, d, &ye, &pe);
        fire_control(b, f, d, ye, pe, 0);
        return;
    }

    // Fighting.
    b->enemy = enemy;
    if (f->state != CS_FIGHT) { fight_set(i, f, CS_FIGHT); f->hitsTaken = 0; f->tgtHpAtHit = soldier_health(es); }
    const float *q = soldier_pos(es);
    float ye, pe;
    aim_at(b, f, soldier, es, d, &ye, &pe);
    if (d <= P->advanceStop) close_moves(i, b, f, d, p, q);
    else {
        b->fwd *= 0.9f; b->strafe *= 0.9f;   // walking the route while shooting (the tester 2026-10-26: "make them use routes while still fighting" - was 0.75)
        // Under fire at range: side-step while shooting back (a standing target is an easy one).
        if (justHit || t - f->hurtAt < 2500) {
            if (t >= f->dodgeEnd) { unsigned r = (unsigned)(t / 53) * 2654435761u + i * 40503u; f->dodgeDir = (r >> 7) & 1 ? 1 : -1; f->dodgeEnd = t + 500 + (r >> 9) % 600; }
            b->strafe = f->dodgeDir * 0.5f;
        }
    }
    if (d > P->advanceStop && P->farCrouch > 0 && d > P->farCrouch && fabsf(b->fwd) + fabsf(b->strafe) < 0.1f) b->buttons |= BTN_CROUCH;
    int ducking = 0;
    // A low wall / car / crate between it and the enemy within 1.5 m (blocks at 0.6 m, clear at 1.5 m): use it - down
    // behind it, up to shoot over it (1.2 s down, 1.6 s up), still while it's there. Checked every 300 ms. (the tester: "crouch
    // ... to take cover")
    {
        if (t >= f->lowCoverAt) {
            f->lowCoverAt = t + 300;
            float dx = q[0] - p[0], dz = q[2] - p[2], l = sqrtf(dx * dx + dz * dz);
            f->lowCover = 0;
            if (l > 3) {
                dx /= l; dz /= l;
                float a0[3] = { p[0], p[1] + 0.6f, p[2] }, a1[3] = { p[0] + dx * 1.5f, p[1] + 0.6f, p[2] + dz * 1.5f };
                float c0[3] = { p[0], p[1] + 1.5f, p[2] }, c1[3] = { p[0] + dx * 1.5f, p[1] + 1.5f, p[2] + dz * 1.5f };
                f->lowCover = ray_cast(a0, a1, NULL, NULL) && !ray_cast(c0, c1, NULL, NULL);
            }
        }
        if (f->lowCover && fabsf(b->fwd) < 0.5f) {
            b->fwd = 0; b->strafe = 0;
            if ((t / 100) % 28 < 12) { b->buttons |= BTN_CROUCH; ducking = 1; }
        }
    }
    // Past 12 m: aim down the sights and slow down - hip fire on the move spreads too wide to hit (2 hits per 100 firing
    // frames with aim errors under 0.2 m, 2026-10-24).
    // (the tester: "firing from the hip" - sights from 5 m now; was 12 m. Walking while aiming only slows to 70%.)
    if (d > 5 && t - f->firstSeenAt > 150) {
        b->buttons |= BTN_ZOOM; b->buttons &= ~BTN_SPRINT;
        if (d > P->advanceStop) { b->fwd *= 0.85f; if (!(justHit || t - f->hurtAt < 2500)) b->strafe *= 0.85f; }   // (0.7 until 2026-10-26: with 0.75 above, bots fighting crawled along their routes at half speed)
    }
    fire_control(b, f, d, ye, pe, 0);
    if (ducking) b->buttons &= ~(BTN_FIRE | BTN_ZOOM);   // (down behind the cover: not shooting into it)
    grenade_consider(i, b, f, soldier, team, 1);
    launcher_consider(i, b, f, soldier, team, 1);

    // Going badly? (V34 cover_reason): badly hurt; losing the exchange; cautious and outnumbered.
    const char *why = NULL;
    if (hurt && justHit) why = "badly hurt";
    else if (justHit && f->hitsTaken >= 3 && g_set.aggression < 2) {
        float th = soldier_health(es);
        if (th < 0 || th >= f->tgtHpAtHit - 0.5f) why = "losing the exchange";
        else { f->tgtHpAtHit = th; f->hitsTaken = 0; }
    } else if (g_set.aggression == 0 && justHit) {
        int n = 0;
        float eye[3] = { p[0], p[1] + 1.6f, p[2] };
        for (int j = 0; j < g_playerCount && n < 2; j++)
            if (g_players[j] != enemy && player_alive_enemy(g_players[j], team) && dist2d(p, soldier_pos(bot_soldier(g_players[j]))) < 50 &&
                sees(eye, soldier_pos(bot_soldier(g_players[j])))) n++;
        if (n >= 1) why = "outnumbered";
    }
    if (why && !(g_set.aggression == 2 && d < 8)) go_cover(i, f, soldier, why);
}

// Soldiers only ever target soldiers on foot: anyone in a vehicle counted as nobody (player_alive_enemy). the tester 2026-11-07: "no one shoots at helicopters",
// "I'm sitting in a car and enemies aren't shooting at me". A soldier with nothing else to fight, half of them by seed, stops and shoots at an enemy
// vehicle in plain sight, a helicopter in the air within 180 m or anything else within 110 m: 8 s, then at least 20 s of getting on with things.
// One in three of those starts with the launcher (a launch every 60+ s, gear_tick; a bot without one just fires once and switches back).
static struct { void *tgt; ULONGLONG scanAt, until, nextAt; } g_aa[MAX_BOTS];
static unsigned g_aaAir, g_aaGround, g_aaFire;
// Trunk launcher (experiment, the tester 2026-11-07: "car trunks have rocket launchers with lock on"). One in three of the bots shooting at a vehicle, with an empty car
// within 30 m: walks behind it, taps E (the launcher equips itself), then for 45 s holds zoom on the target for 2.5 s (the lock) and fires. What the game does with that
// isn't known yet: no way to read the weapon in hand here, and E can also just get it into the car.
static struct { void *car; float rear[3]; ULONGLONG walkUntil, pressAt, haveUntil, nextAt, lockAt; } g_trunk[MAX_BOTS];
static void aa_tick(int i, Bot *b, void *soldier, int team)
{
    Fight *f = &g_fight[i];
    ULONGLONG t = now_ms();
    // (the tester 2026-11-07: "NO ONE IS SHOOTING AT VEHICLES": idle bots only and half of them gave 2 ground vehicle engagements in 8 minutes.) Every soldier now, and a
    // soldier in a fight too when the vehicle is nearer than the soldier it is fighting.
    if (!g_set.combat || g_gear[i].kind != GS_NONE) { g_aa[i].tgt = NULL; return; }
    float fightD = 1e9f;
    if (f->target && player_alive_enemy(f->target, team)) { void *fs = bot_soldier(f->target); if (fs) fightD = dist2d(soldier_pos(soldier), soldier_pos(fs)); }
    const float *p = soldier_pos(soldier);
    float eye[3] = { p[0], p[1] + 1.6f, p[2] };
    if (!g_aa[i].tgt) {
        if (t < g_aa[i].nextAt || t < g_aa[i].scanAt) return;
        g_aa[i].scanAt = t + 400 + (b->seed % 200);
        // (every enemy aircraft, listed once for a few frames: not a walk over all players for each bot)
        static struct { void *pl, *v; int team; } air[32]; static int airN; static ULONGLONG airAt;
        if (t >= airAt) {
            airAt = t + 200; airN = 0;
            for (int j = 0; j < g_playerCount && airN < 32; j++) {
                void *v = player_vehicle(g_players[j], NULL);
                if (!v) continue;
                int dup = 0; for (int q = 0; q < airN; q++) dup |= air[q].v == v;
                if (!dup) { air[airN].pl = g_players[j]; air[airN].v = v; air[airN].team = FIELD(g_players[j], OFF_PLAYER_TEAM, int); airN++; }
            }
        }
        float bd = 180;
        for (int k = 0; k < airN; k++) {
            if (!air[k].team || air[k].team == team) continue;
            const float *q = veh_pos(air[k].v);
            if (!q) continue;
            int isAir = name_is_air(vehicle_name(air[k].v));
            if (isAir && q[1] - p[1] < 6) continue;   // (parked, or low: not an air target)
            float d = dist2d(p, q);
            if (d >= bd || d >= fightD || (!isAir && (d > 150 || fabsf(q[1] - p[1]) > 25))) continue;
            float hit[3], to[3] = { q[0], q[1], q[2] };
            if (ray_cast(eye, to, hit, NULL)) { float dx = hit[0] - q[0], dy = hit[1] - q[1], dz = hit[2] - q[2]; if (dx * dx + dy * dy + dz * dz > 100) continue; }
            bd = d; g_aa[i].tgt = air[k].pl;
        }
        if (!g_aa[i].tgt) return;
        g_aa[i].until = t + 10000; g_aa[i].nextAt = t + 14000;
        { void *cv = player_vehicle(g_aa[i].tgt, NULL); if (cv && name_is_air(vehicle_name(cv))) g_aaAir++; else g_aaGround++; }
        static ULONGLONG la; if (t >= la) { la = t + 3000; void *lv = player_vehicle(g_aa[i].tgt, NULL); H->log("aa: %s shoots at a %s %.0f m away", (char *)b->player + OFF_PLAYER_NAME, lv ? vehicle_name(lv) : "vehicle", bd); }
    }
    void *ev = player_vehicle(g_aa[i].tgt, NULL);
    const float *q = ev ? veh_pos(ev) : NULL;
    if (!q || t > g_aa[i].until) { g_aa[i].tgt = NULL; return; }
    float aim[3] = { q[0], q[1] + (name_is_air(vehicle_name(ev)) ? 0.0f : 1.0f), q[2] }, d = dist2d(eye, aim);
    if (d >= fightD) { g_aa[i].tgt = NULL; return; }   // (a soldier came nearer)
    veh_lead(ev, aim, d, 600);
    if ((b->seed >> 11) % 3 == 0) {
        void *tc = NULL; float rear[3];
        if (g_trunk[i].car) {   // on the way, or pressing
            if (t > g_trunk[i].walkUntil) { g_trunk[i].car = NULL; g_trunk[i].nextAt = t + 90000; }
            else {
                float dr = dist2d(p, g_trunk[i].rear);
                b->turn = turn_input(soldier_yaw(soldier), atan2f(g_trunk[i].rear[0] - p[0], g_trunk[i].rear[2] - p[2]), 3.0f);
                b->strafe = 0; b->pitch = 0; b->buttons &= ~BTN_FIRE; g_aa[i].until = t + 4000; b->why = "going to a car's trunk"; b->progressAt = t; memcpy(b->progressPos, p, 12);
                if (dr > 1.4f && !g_trunk[i].pressAt) { b->fwd = 1; return; }
                b->fwd = 0;
                if (!g_trunk[i].pressAt) g_trunk[i].pressAt = t;
                if (t - g_trunk[i].pressAt < 300) b->buttons |= BTN_RELOAD | BTN_PICKUP;
                if (t - g_trunk[i].pressAt > 800) { g_trunk[i].car = NULL; g_trunk[i].pressAt = 0; g_trunk[i].haveUntil = t + 45000; g_trunk[i].nextAt = t + 120000; g_trunk[i].lockAt = 0; static unsigned tl; if (tl++ < 60) H->log("trunk: %s sent weapon pickup at a car's trunk", (char *)b->player + OFF_PLAYER_NAME); }
                return;
            }
        } else if (t >= g_trunk[i].nextAt && t > g_trunk[i].haveUntil && trunk_find(p, rear, &tc)) {
            g_trunk[i].car = tc; memcpy(g_trunk[i].rear, rear, 12); g_trunk[i].walkUntil = t + 12000; g_trunk[i].pressAt = 0; g_trunk[i].nextAt = t + 120000;
            static unsigned tl; if (tl++ < 60) H->log("trunk: %s goes to a car's trunk for a launcher", (char *)b->player + OFF_PLAYER_NAME);
            return;
        }
    }
    GearUse *g = &g_gear[i];
    // (2026-11-18, the tester: "in ThugBot, launchers should also be used on cars") every soldier taking on a vehicle - car or helicopter - uses
    // the launcher, from 15 m, every 20 - 30 s (before: one bot in three, from 25 m, every 60 - 80 s)
    if (d > 15 && d < 150 && t >= g->next) {
        static ULONGLONG lastAny;
        if (t - lastAny >= 1000) { lastAny = t; g->kind = GS_LAUNCHER; g->at = t; g->next = t + 20000 + (b->seed % 10000); memcpy(g->to, aim, 12);
            static unsigned vl; if (vl++ < 40) H->log("launcher: %s fires at a %s %.0f m away", (char *)b->player + OFF_PLAYER_NAME, vehicle_name(ev), d); return; }
    }
    float want = atan2f(aim[0] - eye[0], aim[2] - eye[2]), err = wrap_pi(want - soldier_yaw(soldier));
    b->fwd = b->strafe = 0; b->buttons &= ~BTN_SPRINT;
    b->turn = turn_input(soldier_yaw(soldier), want, P->turnGain);
    float el = view_elevation(soldier), perr = 0;
    if (el == el) { perr = atan2f(aim[1] - eye[1], fmaxf(0.5f, d)) - el; b->pitch = fmaxf(-1, fminf(1, g_pvUp * perr * 3.0f)); }
    if (t < g_trunk[i].haveUntil) {   // holding a trunk launcher (it should be): zoom, stay on target 2.5 s, fire
        b->buttons |= BTN_ZOOM;
        if (fabsf(err) * fmaxf(d, 1) < 6 && fabsf(perr) * fmaxf(d, 1) < 6) { if (!g_trunk[i].lockAt) g_trunk[i].lockAt = t; } else g_trunk[i].lockAt = 0;
        if (g_trunk[i].lockAt && t - g_trunk[i].lockAt > 2500) b->buttons |= BTN_FIRE;
        if (g_trunk[i].lockAt && t - g_trunk[i].lockAt > 3200) g_trunk[i].lockAt = 0;
    } else
    if (fabsf(err) * fmaxf(d, 1) < 4 && fabsf(perr) * fmaxf(d, 1) < 4 && (t % 1600) < 1000 && (H->frame & 3) != 3) { b->buttons |= BTN_FIRE; g_aaFire++; }
    { static ULONGLONG at; if (t >= at) { if (at) H->log("aa: last minute: %u soldiers took on a ground vehicle, %u a helicopter, %u frames of fire", g_aaGround, g_aaAir, g_aaFire); at = t + 60000; g_aaGround = g_aaAir = g_aaFire = 0; } }
    b->why = "shooting at a vehicle";
    b->progressAt = t; memcpy(b->progressPos, p, 12);
}
static void combat_tick(int i, Bot *b, void *soldier, int team)
{
    combat_tick_inner(i, b, soldier, team);
    aa_tick(i, b, soldier, team);
    {   // learned aim: what this soldier's shots did. All soldiers share the settings, so a trial runs over 60 s of fire added up
        static unsigned hitsSeen[MAX_BOTS]; static ULONGLONG lastAt[MAX_BOTS];
        ULONGLONG tn = now_ms(); float dtA = lastAt[i] ? (tn - lastAt[i]) / 1000.0f : 0; if (dtA > 0.2f) dtA = 0.2f; lastAt[i] = tn;
        unsigned got = g_hitsBy[i] >= hitsSeen[i] ? g_hitsBy[i] - hitsSeen[i] : 0; hitsSeen[i] = g_hitsBy[i];
        Fight *f0 = &g_fight[i];
        if (f0->target && player_alive_enemy(f0->target, team)) {
            void *es = bot_soldier(f0->target);
            if (es) al_tick(al_soldier(), al_band(dist2d(soldier_pos(soldier), soldier_pos(es))), (b->buttons & BTN_FIRE) != 0, dtA, got, 60);
        }
        if (tn - g_alSavedAt > 180000) aimlearn_save();
    }
    // Standing to fight, dodging or holding cover is not being stuck: keep brain.inc's progress check quiet.
    Fight *f = &g_fight[i];
    if (g_set.combat && (f->state == CS_COVER_HOLD || f->state == CS_FIGHT || pc_running(i))) {
        b->progressAt = now_ms(); memcpy(b->progressPos, soldier_pos(soldier), 12);
    }
}

// Per frame for every bot (alive or dead), before the bots think: discovery bookkeeping, deaths and spawns.
static void combat_frame(void)
{
    static int loaded;
    if (!loaded) { loaded = 1; settings_load(); }
    engine_load();
    // Sanity check on the "takes input" test: if it says no for most live soldiers it means something else here.
    {
        int raw = 0, no = 0;
        for (int j = 0; j < g_playerCount; j++) { void *s = bot_soldier_raw(g_players[j]); if (s) { raw++; no += !soldier_takes_input(s); } }
        static unsigned badFrames; static int warned;
        if (raw >= 6 && no * 10 > raw * 6) badFrames++; else if (badFrames) badFrames--;
        if (badFrames > 300 && g_downTestOk) { g_downTestOk = 0; if (!warned++) H->log("down test: says no for %d of %d soldiers - switched off (health only)", no, raw); }
        static unsigned at; static int downNow;
        if (H->frame - at > 1800) { at = H->frame; if (no != downNow) { downNow = no; H->log("down test: %d of %d soldier(s) down now", no, raw); } }
    }
    for (int i = 0; i < H->botCount; i++) {
        Fight *f = &g_fight[i];
        void *s = bot_soldier_raw(H->bots[i]);
        static unsigned char wasDead[MAX_BOTS];
        if (s != f->soldier) {
            if (f->soldier && !s) hp_on_death(i);
            memset(f, 0, sizeof *f);
            f->soldier = s;
            memset(&g_gear[i], 0, sizeof g_gear[i]);
            f->hpPrev = -1;
            if (s && wasDead[i]) hp_on_spawn(s);   // only a real (re)spawn is at full health
        }
        wasDead[i] = s == NULL;
        if (s) hp_sample(i, s);
        if (s && !soldier_up(s)) { f->state = CS_IDLE; f->target = NULL; }   // down: nothing to fight with
    }
}

static void combat_level_reset(void)
{
    memset(g_fight, 0, sizeof g_fight);
    memset(g_gear, 0, sizeof g_gear);
    memset(g_supplyDropsNear, 0, sizeof g_supplyDropsNear);
    g_pc.phase = 0; g_pc.bot = -1;
}

// "combat": the settings, what was discovered and each bot's fight state.
static void combat_dump(void)
{
    int live = 0;
    for (int k = 0; k < g_hpcN; k++) live += !g_hpc[k].dead;
    H->log("combat: %s, aggression %d (cover below %.0f), health %s (%d candidate(s) left), pitch %s, since last: %u bursts, %u cover, %u no cover, %u peeks, %u unlocks, %u chases",
           kProfileNames[g_set.difficulty], g_set.aggression, cover_below(), g_hpOff >= 0 ? "found" : "searching", live,
           g_pvOff >= 0 ? "found" : "searching", g_cStats[0], g_cStats[1], g_cStats[2], g_cStats[3], g_cStats[4], g_cStats[5]);
    H->log("combat: bots landed %u hit(s) in %u firing frame(s) (%.1f per 100)", g_botHits, g_fireFrames, g_fireFrames ? g_botHits * 100.0f / g_fireFrames : 0.0f);
    g_botHits = g_fireFrames = 0;
    memset(g_cStats, 0, sizeof g_cStats);
    for (int i = 0; i < H->botCount; i++) {
        Fight *f = &g_fight[i];
        if (!f->soldier) continue;
        H->log("combat: bot %d %s %s, health %.0f, %s%s", i, (char *)H->bots[i] + OFF_PLAYER_NAME, kCsNames[f->state], f->hp,
               f->target ? (char *)f->target + OFF_PLAYER_NAME : "no target", f->locked ? ", HEADING LOCKED" : "");
    }
}

static int kit_roll_enabled(void) { return g_set.supplies; }
