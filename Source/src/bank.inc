// Bank Job objective positions from the dedicated mode layers.
// Use live marker flags for stage changes, never award cash or move bags here.
typedef struct BankJob {
    void *player, *life;
    int team, role, action, haul, load, leg;
    ULONGLONG atExit, since, until, last, report, blocked;
    float point[3], local[sizeof(((Bot *)0)->doorPath) / sizeof(float)];
    int count, index, garage, escortOf;
    float step[3];
    ULONGLONG walkUntil;
    ULONGLONG localAt;
} BankJob;
// The two table icons remain stationary. Remember the last live runner location
// for a short recovery attempt while the native return countdown is running.
typedef struct BagRoute {
    int runner;
    ULONGLONG last, dropUntil;
    float pos[3];
} BagRoute;
static BagRoute bagRoute[2];
static BankJob bankJobs[MAX_BOTS];
static struct {
    int nExits, nDoors, nTables, owner[8], nNeutral, neutralFlags[12];
    float neutral[12][3];
    float exits[8][3], doors[8][3];
    int drill, bags[2], exit, side, roof, west, knownBreach;
    float street[3];
    float top[3];
    float bag[2][3], out[3];
    ULONGLONG next;
} bankState;
static const float vaults[3][3] = {{0}, {-61.15f, 64.25f, 18.0f}, {71.55f, 64.22f, -77.91f}};
static const float drill[3] = {32.3f, 65.45f, -1.44f};
static const float bags[2][3] = {{12.89f, 65.45f, 10.25f}, {31.04f, 65.45f, 10.4f}};
static const float breaches[3][3] = {{20.45f, 65.45f, 12.37f}, {20.4f, 65.45f, 11.44f}, {22.72f, 71.9f, 7.2f}};
static int bank_mode(void)
{
    return (!strcmp(g_levelKey, "mp_bank_Heist0") || !strcmp(g_levelKey, "xp25_bank_Heist0")) ? 2
           : strstr(g_levelKey, "_Heist0")                                                    ? 3
                                           : !strcmp(g_levelKey, "mp_bank_BloodMoney0");
}
static void bank_reset(void)
{
    memset(bagRoute, 0, sizeof bagRoute);
    memset(bankJobs, 0, sizeof bankJobs);
    memset(&bankState, 0, sizeof bankState);
    memcpy(bankState.bag, bags, sizeof bags);
}
static void bank_marker(int k, int flags, int team, const float *p)
{
    if (bank_mode() == 3) {
        if (k == 10 && team == 2 && (flags & 8) && bankState.nExits < 8) {
            float *dest = bankState.exits[bankState.nExits++];
            memcpy(dest, p, 12);
            dest[1] -= 1;
            if (!bankState.exit)
                memcpy(bankState.out, dest, 12);
            bankState.exit = 1;
        }
        if (k != 0)
            return;
        if ((team == 1 || team == 2) && (flags & 8) && bankState.nDoors < 8) {
            int a = bankState.nDoors++;
            memcpy(bankState.doors[a], p, 12);
            bankState.doors[a][1] -= 1;
            bankState.owner[a] = team;
            bankState.drill = team;
        }
        if (team == 0 && bankState.nNeutral < 12) {
            int n = bankState.nNeutral++;
            bankState.neutralFlags[n] = flags;
            memcpy(bankState.neutral[n], p, 12);
        }
        return;
    }
    if (k == 10 && team == 2 && (flags & 8) && p[0] < -60) {
        bankState.west = 1;
        memcpy(bankState.street, p, 12);
        bankState.street[1] -= 1;
    }
    if (k == 10 && team == 2 && (flags & 8) && p[1] > 77) {
        bankState.roof = 1;
        memcpy(bankState.top, p, 12);
        bankState.top[1] -= 1;
    }
    if (k == 10 && team == 2 && (flags & 8) && (!bankState.exit || p[1] < bankState.out[1])) {
        bankState.exit = 1;
        memcpy(bankState.out, p, 12);
        bankState.out[1] -= 1;
    }
    if (k != 0)
        return;
    if (dist2d(p, drill) < 2) {
        bankState.drill = (flags & 8) ? team : 0;
        return;
    }
    if (team != 0)
        return;
    int j = dist2d(p, bags[0]) < dist2d(p, bags[1]) ? 0 : 1;
    bankState.bags[j] = flags & 8;
    memcpy(bankState.bag[j], p, 12);
    bankState.bag[j][1] -= 1;
}
// Some maps show an extra neutral prompt at the breach. Record the two
// initially hidden packages first, then match by position even if one vanishes.
static void heist_tables(void)
{
    for (int pass = 0; pass < 2; pass++) {
        for (int n = 0; n < bankState.nNeutral; n++) {
            int flags = bankState.neutralFlags[n];
            if (!!(flags & 8) != pass)
                continue;
            const float *p = bankState.neutral[n];
            int a = 0;
            while (a < bankState.nTables &&
                   (dist2d(p, bankState.bag[a]) > .3f || fabsf(p[1] - 1 - bankState.bag[a][1]) > .4f))
                a++;
            if (a == 2)
                continue;
            if (a == bankState.nTables)
                bankState.nTables++;
            memcpy(bankState.bag[a], p, 12);
            bankState.bag[a][1] -= 1;
            bankState.bags[a] = flags & 8;
        }
    }
}
static void bank_scan(ULONGLONG t)
{
    if (t < bankState.next)
        return;
    bankState.next = t + 400;
    int old = bankState.drill + bankState.bags[0] * 2 + bankState.bags[1] * 4 + bankState.exit;
    int previous = bankState.drill, hadExit = bankState.exit;
    bankState.drill = bankState.bags[0] = bankState.bags[1] = bankState.exit = 0;
    bankState.west = bankState.roof = 0;
    bankState.nNeutral = bankState.nDoors = bankState.nExits = 0;
    ctf_scan(2, NULL, NULL);
    if (bank_mode() == 3)
        heist_tables();
    // The first pickup enables the extraction markers. A runner can touch
    // the package during a doorway manoeuvre before its interaction timer starts.
    if (!hadExit && bankState.exit && (bankState.bags[0] || bankState.bags[1])) {
        int who = -1, which = 0;
        float best = 3.6f;
        for (int k = 0; k < H->botCount; k++) {
            BankJob *r = bankJobs + k;
            if (r->team != 2 || !r->player || r->player != H->bots[k] || t - r->last > 1800 ||
                r->life != bot_soldier(r->player))
                continue;
            const float *pos = player_pos(r->player);
            if (!pos || r->haul)
                continue;
            for (int a = 0; a < 2; a++) {
                if (fabsf(pos[1] - bankState.bag[a][1]) > 1.6f)
                    continue;
                float d = dist2d(pos, bankState.bag[a]);
                if (bankState.bags[a] && d < best) {
                    best = d;
                    who = k;
                    which = a;
                }
            }
        }
        if (who >= 0) {
            BankJob *r = bankJobs + who;
            r->haul = 1;
            r->load = which;
            r->leg = 0;
            r->until = t + 300000;
            H->log("bank pickup: %s at table %d gap %.1f", (char *)r->player + OFF_PLAYER_NAME, which, best);
        }
    }
    if (bankState.drill)
        bankState.side = 0;
    if (previous && (bankState.bags[0] || bankState.bags[1])) {
        bankState.knownBreach = 1;
        bankState.side = previous == 1;
        H->log("bank breach: %s", bankState.side ? "rear wall" : "drill entrance");
    }
    if (bankState.drill && !bankState.exit && !bankState.bags[0] && !bankState.bags[1])
        memset(bagRoute, 0, sizeof bagRoute);
    for (int a = 0; a < 2; a++) {
        BagRoute *r = bagRoute + a;
        if (!bankState.bags[a]) {
            *r = (BagRoute){0};
            continue;
        }
        if (r->runner && t - r->last > 1600) {
            // Door and vault interactions can own several seconds of movement.
            // A live carrier still has its package during those ticks.
            int k = r->runner - 1;
            if (k >= 0 && k < H->botCount) {
                BankJob *lead = bankJobs + k;
                if (lead->haul && lead->load == a && lead->until > t && lead->player &&
                    lead->player == H->bots[k] && lead->life && bot_soldier(lead->player) == lead->life) {
                    const float *at = player_pos(lead->player);
                    if (at) {
                        r->last = t;
                        memcpy(r->pos, at, 12);
                        continue;
                    }
                }
            }
            r->runner = 0;
            if (dist2d(r->pos, bankState.out) > 4)
                r->dropUntil = t + 35000;
        }
    }
    if (old != bankState.drill + bankState.bags[0] * 2 + bankState.bags[1] * 4 + bankState.exit)
        H->log("bank stage: drill %d bags %d %d exit %d", bankState.drill, bankState.bags[0], bankState.bags[1],
               bankState.exit);
}
enum {
    BANK_TAKE = 1,
    BANK_STORE,
    BANK_ARM,
    BANK_STOP,
    BANK_PICK,
    BANK_ESCAPE,
    BANK_GUARD,
    BANK_ESCORT,
    BANK_TRANSIT
};
static const char *bankText[] = {"",
                                 "collecting cash",
                                 "returning cash",
                                 "setting up break-in",
                                 "stopping break-in",
                                 "taking package",
                                 "extracting package",
                                 "guarding vault",
                                 "escorting runner",
                                 "flanking vault"};
// Short last leg around the vault entrance on the local half-metre grid.
static int bank_approach(BankJob *j, Bot *b, void *life, const float *p, const float *goal, ULONGLONG t)
{
    if (fabsf(p[1] - goal[1]) > 1.2f || dist2d(p, goal) > 13 || b->doorId || b->openingUntil > t)
        return 0;
    if (door_walk(p, goal)) {
        steer_towards(b, life, goal);
        return 1;
    }
    if (t >= j->localAt) {
        j->localAt = t + 2100;
        j->count = j->index = 0;
        Bot route = {0};
        MapDoor end = {0};
        memcpy(end.control, goal, 12);
        end.control[1] += 1.15f;
        end.radius = 1.12f;
        if (door_detour(&route, &end, p) && route.doorPathN > 0 &&
            route.doorPathN <= sizeof(j->local) / (3 * sizeof(float))) {
            j->count = route.doorPathN;
            memcpy(j->local, route.doorPath, j->count * 12);
            H->log("bank approach: T%d %s via %d", j->team, (char *)b->player + OFF_PLAYER_NAME, j->count);
        }
    }
    while (j->index < j->count && dist2d(p, j->local + j->index * 3) < .42f)
        j->index++;
    if (j->index >= j->count)
        return 0;
    steer_towards(b, life, j->local + j->index * 3);
    return 1;
}

// The garage has three westbound ramps stacked over the same strip.
// Keep the lap independent of the bot's horizontal distance to the helipad.
static const float *garage_route(BankJob *j, const float *p, ULONGLONG t)
{
    // The central frontage has a waist-high barrier, even where the
    // coarse grid suggests a link. Approach the open east vehicle bay.
    static const float entry[3] = {34, 64.4f, -76}, apron[3] = {39, 64.2f, -69};
    static const float lap[][3] = {{30, 0, -82}, {30, 0, -99},   {24, .7f, -99},
                                   {16, 3, -99}, {6, 5.1f, -99}, {6, 5.1f, -83}};
    if (p[1] > 79.35f && p[2] < -72 && (p[2] > -90 || (j->garage == 19 && p[2] > -94)) && p[0] > 0 &&
        p[0] < 40) {
        if (j->garage < 19)
            H->log("garage: %s reached roof at %.1f %.1f %.1f", (char *)j->player + OFF_PLAYER_NAME, p[0], p[1],
                   p[2]);
        j->garage = 19;
        return NULL;
    }
    // Stay on the west edge until clear of the open ramp well.
    if (p[1] > 79.35f && p[2] <= -93 && p[2] > -104 && p[0] > 0 && p[0] < 10 && j->garage != 18) {
        j->garage = 18;
        j->walkUntil = t + 6000;
    }
    if (!j->garage) {
        int indoors = p[0] > 2 && p[0] < 37 && p[2] < -73.5f && p[2] > -103;
        if (!indoors) {
            if (p[2] > -71.5f && dist2d(p, apron) > 4 && !(p[0] > 34 && p[0] < 40 && p[2] < -67))
                return apron;
            return entry;
        }
        int floor = p[1] > 73.9f ? 2 : p[1] > 68.8f ? 1 : 0;
        j->garage = 1 + 6 * floor;
    }
    for (int n = 0; n < 2; n++) {
        if (j->garage > 18)
            j->garage = 13;
        int k = j->garage - 1;
        memcpy(j->step, lap[k % 6], 12);
        j->step[1] += 64.4f + 5.1f * (k / 6);
        if (dist2d(p, j->step) > 1.8f || fabsf(p[1] - j->step[1]) > 1)
            break;
        H->log("garage: %s step %d at %.1f %.1f %.1f", (char *)j->player + OFF_PLAYER_NAME, j->garage, p[0],
               p[1], p[2]);
        j->garage++;
        j->walkUntil = t + 6000;
    }
    return j->step;
}
static int bank_target(int i, Bot *b, int team, const float *p, void *life, ULONGLONG t)
{
    int mode = bank_mode();
    if (!mode || team < 1 || team > 2)
        return 0;
    BankJob *j = bankJobs + i;
    if (j->life != life || j->player != b->player || j->team != team || j->last < b->spawnAt) {
        *j = (BankJob){b->player, life, team, (int)((b->seed >> 5) % 100)};
    }
    if (t - j->last > 350)
        j->since = 0;
    if (j->until <= t)
        j->haul = 0;
    j->last = t;
    int role = j->role, act = 0, slot = (int)((b->seed >> 12) % 2);
    float pile[3] = {18.65f + 1.1f * ((b->seed >> 10) % 3), 65.45f, -8.15f - 1.5f * slot};
    const float *goal = NULL;
    static const float posts[2][4][3] = {
        {{-55, 64.2f, 15}, {-60, 64.2f, 24}, {-66, 64.2f, 15}, {-55, 64.2f, 22}},
        {{64, 64.2f, -69}, {72, 64.2f, -68}, {68, 64.2f, -74}, {61, 64.2f, -66}}};
    static const float lobby[4][3] = {{10, 65.45f, -6}, {21, 65.45f, -8}, {32, 65.45f, -5}, {39, 65.45f, 3}};
    if (mode == 1) {
        if (j->haul) {
            goal = vaults[team];
            act = BANK_STORE;
        } else if (role < 21) {
            goal = posts[team - 1][(b->seed >> 15) % 4];
            act = BANK_GUARD;
        } else if (role >= 84) {
            goal = vaults[3 - team];
            act = BANK_TAKE;
        } else {
            goal = pile;
            act = BANK_TAKE;
        }
    } else if (mode == 3) {
        bank_scan(t);
        if (j->haul && !bankState.bags[j->load])
            j->haul = 0;
        if (j->haul && bankState.exit) {
            BagRoute *r = bagRoute + j->load;
            r->runner = i + 1;
            r->last = t;
            r->dropUntil = 0;
            memcpy(r->pos, p, 12);
            j->leg = 2;
            goal = bankState.exits[j->load % bankState.nExits];
            act = BANK_ESCAPE;
        } else if (j->haul) {
            b->why = "waiting for extraction";
            b->fwd = b->strafe = 0;
            combat_tick(i, b, life, team);
            return 2;
        } else {
            int available[2] = {0};
            for (int a = 0; a < 2; a++)
                available[a] = bankState.bags[a] && !bagRoute[a].runner;
            for (int k = 0; k < H->botCount; k++) {
                BankJob *mate = bankJobs + k;
                if (k != i && mate->player == H->bots[k] && mate->team == 2 && t - mate->last < 1500 &&
                    (mate->haul || (mate->action == BANK_PICK && mate->since)))
                    available[mate->load] = 0;
            }
            if (!available[slot])
                slot = 1 - slot;
            if (bankState.nDoors && (role < 45 || (!available[slot] && !bankState.exit))) {
                int a = (b->seed >> 12) % bankState.nDoors;
                goal = bankState.doors[a];
                act = team == bankState.owner[a] ? BANK_GUARD : team == 2 ? BANK_ARM : BANK_STOP;
            } else if (available[slot] && (!bankState.exit || role < 68)) {
                goal = bagRoute[slot].dropUntil > t ? bagRoute[slot].pos : bankState.bag[slot];
                act = team == 2 ? BANK_PICK : BANK_GUARD;
                j->load = slot;
            } else if (bankState.exit) {
                goal = bankState.exits[(b->seed >> 12) % bankState.nExits];
                act = BANK_GUARD;
            } else if (bankState.bags[0] || bankState.bags[1]) {
                goal = bankState.bag[bankState.bags[slot] ? slot : 1 - slot];
                act = BANK_GUARD;
            } else if (bankState.nTables) {
                // Some maps introduce the objective after a scripted opening.
                goal = bankState.bag[slot % bankState.nTables];
                act = BANK_GUARD;
            } else
                return 0;
        }
    } else {
        bank_scan(t);
        // The server removes the delivered table marker before the next exit is chosen.
        if (bankState.drill ||
            (j->haul && !bankState.bags[j->load] && (bankState.exit || bankState.bags[1 - j->load]))) {
            if (j->haul)
                bagRoute[j->load] = (BagRoute){0};
            j->haul = 0;
        }
        int open = bankState.bags[0] || bankState.bags[1] || bankState.exit;
        if (team == 1) {
            if (open) {
                goal = bankState.exit && role < 12 ? bankState.out : lobby[(b->seed >> 18) % 4];
                if (role >= 65 && bagRoute[slot].dropUntil > t)
                    goal = bagRoute[slot].pos;
                act = BANK_GUARD;
            } else if (role < 35) {
                goal = drill;
                act = bankState.drill == 2 ? BANK_STOP : BANK_GUARD;
            } else {
                goal = role < 60 ? breaches[slot] : bags[slot];
                act = BANK_GUARD;
            }
        } else if (j->haul && !bankState.exit) {
            b->why = "waiting for extraction";
            b->fwd = b->strafe = 0;
            combat_tick(i, b, life, team);
            return 2;
        } else if (j->haul && bankState.exit) {
            BagRoute *r = bagRoute + j->load;
            r->runner = i + 1;
            r->last = t;
            r->dropUntil = 0;
            memcpy(r->pos, p, 12);
            // Leave by the east corridor and go around the defended lobby.
            static const float east[3] = {65, 65.45f, -4}, south[3] = {65, 64.2f, 30},
                               north[3] = {72, 64.2f, -53};
            const float *corner =
                bankState.out[2] > 0 && !((bankState.roof || bankState.west) && j->load == 1) ? south : north;
            if (bankState.side)
                j->leg = 2;
            if (!j->leg && (dist2d(p, east) < 5 || p[0] > 66))
                j->leg = 1;
            if (j->leg == 1 && (dist2d(p, corner) < 7 || (corner == south ? p[2] > 26 : p[2] < -47)))
                j->leg = 2;
            static const float through[3] = {64.1f, 64.7f, 19.5f};
            // Approach the outside door from the east hall before turning north.
            // An unconstrained search here can lead to the dead end upstairs.
            static const float northGate[3] = {75, 64.4f, -17};
            goal = !j->leg ? east : j->leg == 1 ? corner : bankState.out;
            if (j->leg == 1 && corner == south && p[2] < 16)
                goal = through;
            if (j->leg == 1 && corner == north && p[2] > -14 && p[0] < 79)
                goal = northGate;
            act = BANK_ESCAPE;
        } else if (open) {
            // Only one runner per table. The HUD markers stay at home after pickup.
            int freeBag[2] = {bankState.bags[0], bankState.bags[1]};
            for (int a = 0; a < 2; a++)
                if (bagRoute[a].runner && bagRoute[a].runner != i + 1)
                    freeBag[a] = 0;
            for (int k = 0; k < H->botCount; k++) {
                BankJob *other = bankJobs + k;
                if (k != i && other->team == 2 && other->player == H->bots[k] && t - other->last < 2200 &&
                    (other->haul || (other->action == BANK_PICK && other->since)))
                    freeBag[other->load] = 0;
            }
            if (!freeBag[slot])
                slot = 1 - slot;
            if (freeBag[slot]) {
                goal = bagRoute[slot].dropUntil > t ? bagRoute[slot].pos : bankState.bag[slot];
                act = BANK_PICK;
                j->load = slot;
            } else {
                goal = role < 30 && bankState.exit ? bankState.out : lobby[(b->seed >> 18) % 4];
                act = BANK_GUARD;
            }
        } else {
            goal = role < 66 ? drill : breaches[(b->seed >> 12) % 3];
            act = (goal == drill && bankState.drill == 2) ? BANK_GUARD : BANK_ARM;
        }
    }

    // The Block has a solid partition directly east of the breach.
    // Approach its two flanks before converging at the interaction point.
    if (mode == 3 && team == 2 && act == BANK_ARM && !strcmp(g_levelKey, "mp_bloodout_Heist0")) {
        static const float flank[][3] = {{56, 66.9f, -18}, {56, 66.9f, -52}};
        static const float approach[][3] = {{34, 67, -24}, {42, 67, -40}};
        if (p[0] > 58) {
            goal = flank[slot];
            act = BANK_TRANSIT;
        } else if (p[0] > 36 && p[2] > -26) {
            goal = approach[0];
            act = BANK_TRANSIT;
        } else if (p[0] > 44 && p[2] < -38) {
            goal = approach[1];
            act = BANK_TRANSIT;
        }
    }
    // Keep a few teammates outside the drill opening, leaving the central
    // passage free for the two runners.
    if (mode == 2 && team == 2 && !j->haul && role >= 44 && role < 62 && !bankState.side &&
        (bankState.drill == 2 || bankState.bags[0] || bankState.bags[1]) && p[2] < -.9f && !j->since) {
        static const float cover[2][3] = {{36, 65.45f, -5}, {28, 65.45f, -7}};
        goal = cover[slot];
        act = BANK_GUARD;
    }
    // Send a screen ahead as soon as the drill starts. Stay outside the
    // narrow breach, then follow the runners across the outdoor leg.
    if (mode == 2 && team == 2 && !j->haul && (bankState.drill == 2 || bankState.exit) && role >= 62 &&
        !(j->since && act == BANK_PICK) && !(p[0] > 11 && p[0] < 34 && p[2] > -.8f && p[2] < 12)) {
        static const float screen[2][3] = {{65, 64.2f, 26}, {37, 64.2f, 40}};
        static const float northScreen[3] = {71, 64.2f, -49};
        if (bankState.exit && role >= 83)
            goal = bankState.out;
        else
            goal = bankState.exit && bankState.out[2] < 0 ? northScreen : screen[slot];
        act = BANK_GUARD;
    }
    // When the west helicopter is active the fight moves down the north
    // sidewalk. Move the screen with it, keeping a second group near the
    // pickup zone until the other package has actually left the vault.
    if (mode == 2 && team == 2 && !j->haul && bankState.west && bankState.exit && role >= 44 && role < 88 &&
        !j->since && !(p[0] > 11 && p[0] < 34 && p[2] > -.8f && p[2] < 12)) {
        int westBag = bankState.out[2] > 0 ? 1 : 0;
        BagRoute *run = bagRoute + westBag;
        int moving = run->runner || run->dropUntil > t;
        if (role >= 62 || (moving && run->pos[2] < -32)) {
            static const float sidewalk[][3] = {
                {15, 64.2f, -50}, {-12, 64.2f, -51}, {-34, 64.2f, -51}, {-56, 64.2f, -49}};
            int post = role >= 80 ? 3 : role >= 68 ? 2 : role >= 56 ? 1 : 0;
            if (moving && run->pos[2] < -35 && run->pos[0] < sidewalk[post][0] - 5)
                post = run->pos[0] < -31 ? 3 : 2;
            goal = sidewalk[post];
            act = BANK_GUARD;
        }
    }
    // Reserve two nearby teammates per carrier. Prefer an existing partner
    // until separated, and avoid following through the narrow vault entrance.
    int partner = j->escortOf;
    j->escortOf = 0;
    if (!j->haul && ((mode == 1 && role >= 55 && role < 78) ||
                     (mode >= 2 && team == 2 &&
                      (act == BANK_GUARD || (act == BANK_PICK && !j->since && dist2d(p, goal) > 10))))) {
        float best = 100;
        for (int k = 0; k < H->botCount; k++) {
            BankJob *lead = bankJobs + k;
            if (!lead->haul || lead->team != team || t - lead->last > 1200 || !lead->player ||
                lead->player != H->bots[k] || lead->life != bot_soldier(lead->player))
                continue;
            const float *q = player_pos(lead->player);
            if (!q)
                continue;
            float gap = dist2d(p, q);
            if (mode == 1) {
                if (gap < 28) {
                    goal = q;
                    act = BANK_ESCORT;
                    break;
                }
                continue;
            }
            if (gap > (partner == k + 1 ? 38 : 23) || fabsf(p[1] - q[1]) > 2.5f)
                continue;
            if (mode == 2 && ((p[0] > 11 && p[0] < 34 && p[2] > -.8f && p[2] < 12) ||
                              (q[0] > 11 && q[0] < 34 && q[2] > -.8f && q[2] < 12)))
                continue;
            int assigned = 0;
            for (int a = 0; a < H->botCount; a++) {
                BankJob *mate = bankJobs + a;
                if (mate->escortOf == k + 1 && mate->player == H->bots[a] && t - mate->last < 1200)
                    assigned++;
            }
            float cost = gap + assigned * 8 - (partner == k + 1 ? 15 : 0);
            if (assigned < 2 && cost < best) {
                best = cost;
                j->escortOf = k + 1;
                goal = q;
                act = BANK_ESCORT;
            }
        }
    }
    // The vault is a separate island when the mesh is built with the door closed.
    static const float front[3] = {32.3f, 65.45f, -3.3f}, rear[3] = {20.45f, 65.25f, 15.1f},
                       rearInside[3] = {20.45f, 65.45f, 8.6f};
    const float *entrance = bankState.side ? rear : front;
    static const float lane[3] = {30.8f, 65.45f, 4.6f}, middle[3] = {21.5f, 65.45f, 5.4f};
    if (mode == 2 && !bankState.exit && team == 1 && act == BANK_GUARD && goal != drill)
        goal = lobby[(b->seed >> 18) % 4];
    int inside = p[0] > 11 && p[0] < 34 && p[2] > -.8f && p[2] < 12 && fabsf(p[1] - 65.45f) < 1.6f;
    // A reload in mid-round loses the earlier drill event. A runner held
    // at a sealed entrance can redirect the team to the other breach.
    if (mode == 2 && inside && act == BANK_ESCAPE && dist2d(p, entrance) < 5) {
        if (!j->blocked)
            j->blocked = t;
        // Back up from the jamb and line up with the centre of the opening
        // before trying again. Jumping into the side of the frame cannot clear it.
        if (!bankState.side && t - j->blocked > 3500 && (t - j->blocked) % 4000 < 1400 && p[2] < 2 &&
            fabsf(p[0] - front[0]) > .75f) {
            static const float alignDoor[3] = {32.2f, 65.45f, 1.7f};
            j->count = j->index = 0;
            j->localAt = 0;
            b->why = "realigning at vault";
            steer_towards(b, life, alignDoor);
            return 2;
        }
        // A crowd can pin the runner against the lip of the open vault.
        // Pulse jump locally after a sustained delay, never on a moving approach.
        ULONGLONG delay = t - j->blocked;
        if (delay > 2400 && (delay - 2400) % 3200 < 580 && dist2d(p, entrance) < 3.9f)
            b->buttons |= BTN_JUMP;
        if (!bankState.knownBreach && t - j->blocked > 14000) {
            bankState.side = !bankState.side;
            j->blocked = 0;
            for (int n = 0; n < MAX_BOTS; n++)
                bankJobs[n].blocked = 0;
            H->log("bank breach: checking alternate entrance");
        }
    } else
        j->blocked = 0;
    // Recover a bag dropped in the vault via the actual breach. A bag
    // outside the entrance must never pull the search party back inside.
    int inVault = mode == 2 && act == BANK_PICK && goal[0] > 11 && goal[0] < 34 && goal[2] > -.8f &&
                  goal[2] < 12 && fabsf(goal[1] - 65.45f) < 1.6f;
    int crossing = mode == 2 && ((inVault && !inside && dist2d(p, entrance) > 3.5f) ||
                                 (inside && (act == BANK_ESCAPE || (act == BANK_PICK && !inVault))));
    if (crossing)
        goal = entrance;
    // The pre-breach grid can link the destructible rear wall to the
    // inner aisle. Go round the building to reach the drilled opening.
    if (crossing && inVault && !inside && !bankState.side && p[2] > 3 && p[0] < 34 && p[0] > -15) {
        static const float westHall[3] = {-10.9f, 65.4f, 12.9f}, westTurn[3] = {-9, 65.4f, -.1f};
        static const float eastHall[3] = {41.5f, 65.45f, -4.2f};
        goal = p[0] > 26 ? eastHall : p[2] > 14 ? westHall : westTurn;
    }
    if (mode == 2 && team == 2 && inside && act == BANK_GUARD) {
        goal = entrance;
        crossing = 1;
    }
    if (crossing && inside && bankState.side && (p[2] < 5 || fabsf(p[0] - 20.45f) > 4))
        goal = rearInside;
    if (crossing && inside && !bankState.side && (p[2] > 5.7f || p[0] < 28))
        goal = p[0] < 20 ? middle : lane;

    if (inVault && !inside && !crossing && dist2d(p, entrance) < 4) {
        goal = bankState.side ? rearInside : lane;
        crossing = 1;
    }
    if (mode == 2 && !bankState.side && inside && act == BANK_PICK && goal == bankState.bag[0] && p[0] > 23) {
        goal = middle;
        crossing = 1;
    }
    // Split the first two carriers between live exits instead of both
    // crossing the map again when the first helicopter leaves.
    const float *exitGoal =
        mode == 3 && bankState.exit && (act == BANK_ESCAPE || act == BANK_GUARD) ? goal : bankState.out;
    if (mode == 2 && bankState.roof &&
        ((act == BANK_ESCAPE && j->load == 1) || (act == BANK_GUARD && slot == 1)))
        exitGoal = bankState.top;
    if (mode == 2 && !bankState.roof && bankState.west && act == BANK_ESCAPE && j->load == 1)
        exitGoal = bankState.street;
    // A small advance party checks the garage during the drill. Reassign
    // them immediately if the server activates only the two street exits.
    static const float lookout[3] = {17.4f, 79.7f, -82.9f};
    int scout = act != BANK_ESCORT && mode == 2 && team == 2 && !j->haul && role >= 88 &&
                (bankState.drill == 2 || bankState.bags[0] || bankState.bags[1]) &&
                (!bankState.exit || bankState.roof);
    if (scout && !inside && !crossing) {
        act = BANK_GUARD;
        goal = bankState.out;
        exitGoal = bankState.roof ? bankState.top : lookout;
    }
    int garage = 0;
    if (mode == 2 && goal == bankState.out) {
        goal = exitGoal;
        // A long unrestricted path toward the west exit can enter the garage
        // under the rooftop carrier. Follow the street past the garage first.
        if (act == BANK_ESCAPE && exitGoal[0] < -60 && p[0] > 14 && p[2] < -32 && p[1] < 66) {
            static const float westLane[][3] = {
                {58, 64.2f, -49}, {42, 64.2f, -49}, {24, 64.2f, -50}, {10, 64.2f, -50}};
            goal = westLane[p[0] > 62 ? 0 : p[0] > 46 ? 1 : p[0] > 28 ? 2 : 3];
        }
        if (goal[1] > 77) {
            const float *way = garage_route(j, p, t);
            if (way) {
                goal = way;
                garage = 1;
            }
        } else
            j->garage = 0;
    }
    if (j->action != act || dist2d(goal, j->point) > 4 || fabsf(goal[1] - j->point[1]) > 2) {
        j->localAt = 0;
        j->index = j->count = 0;
        j->since = 0;
        j->action = act;
        memcpy(j->point, goal, 12);
        b->npts = b->wp = 0;
        b->planAt = 0;
        nav_cancel_path(i);
    }
    float d = dist2d(p, goal);
    int close = fabsf(p[1] - goal[1]) < 1.45f;
    // A timed pickup is an estimate, especially after a carrier goes down.
    // Allow repeated handoffs, then free the search party if the HUD still
    // shows the same package after a sustained stay inside the exit.
    if (act != BANK_ESCAPE || goal != exitGoal || !close || d > 2.6f)
        j->atExit = 0;
    else if (!j->atExit)
        j->atExit = t;
    else if (t - j->atExit > 18000) {
        H->log("bank retry: %s no delivery for table %d", (char *)b->player + OFF_PLAYER_NAME, j->load);
        bagRoute[j->load] = (BagRoute){0};
        j->haul = 0;
        j->since = j->atExit = 0;
        b->buttons |= BTN_USE_RELEASE;
        return 2;
    }
    b->why = bankText[act];
    if (act == BANK_GUARD && goal == exitGoal)
        b->why = team == 1 ? "defending extraction" : "covering extraction";
    else if (mode == 2 && act == BANK_GUARD && team == 2 && goal != drill)
        b->why = "covering escape route";
    else if (act == BANK_PICK && goal == bagRoute[slot].pos)
        b->why = "searching for dropped package";
    b->targetFlag = -1;
    b->objRoute = 1;
    memcpy(b->target, goal, 12);
    if (t >= j->report) {
        j->report = t + 20000;
        H->log("bank job: T%d %s %s gap %.1f", team, (char *)b->player + OFF_PLAYER_NAME, b->why, d);
    }
    if (mode == 2 && act == BANK_ESCAPE && goal == exitGoal && exitGoal[1] > 77 && close && d > 1.5f &&
        d < 20 && foot_connector(p, goal)) {
        steer_towards(b, life, goal);
        return 2;
    }
    if (garage) {
        b->why = "climbing parking garage";
        if (j->garage && (t < j->walkUntil || foot_connector(p, goal))) {
            steer_towards(b, life, goal);
            if (act == BANK_GUARD || act == BANK_ESCAPE)
                combat_tick(i, b, life, team);
            return 2;
        }
        if (close && bank_approach(j, b, life, p, goal, t))
            return 2;
        return 1;
    }
    if (crossing) {
        if (bank_approach(j, b, life, p, goal, t)) {
            if (act == BANK_ESCAPE && p[2] < 4)
                combat_tick(i, b, life, team);
            return 2;
        }
        if ((inside || goal == lane || goal == rearInside) && dist2d(p, goal) < 13) {
            steer_towards(b, life, goal);
            return 2;
        }
        return 1;
    }
    if (mode >= 2 && act == BANK_ESCORT && close && d < 5.5f && foot_connector(p, goal)) {
        b->fwd = b->strafe = 0;
        b->progressAt = b->idleAt = t;
        if (d < 2.4f) {
            float away[3] = {2 * p[0] - goal[0], p[1], 2 * p[2] - goal[2]};
            if (foot_connector(p, away))
                steer_towards(b, life, away);
        }
        combat_tick(i, b, life, team);
        return 2;
    }
    if (act == BANK_GUARD || act == BANK_ESCORT) {
        if (close && d < (act == BANK_GUARD ? 5 + (b->seed % 5) : 4) && !b->enemy && foot_connector(p, goal)) {
            b->fwd = b->strafe = 0;
            b->progressAt = b->idleAt = t;
            b->turn = .18f;
            combat_tick(i, b, life, team);
            return 2;
        }
        return 1;
    }
    if (act == BANK_TRANSIT) {
        if (dist2d(p, goal) < 10 && bank_approach(j, b, life, p, goal, t)) {
            combat_tick(i, b, life, team);
            return 2;
        }
        return 1;
    }
    int pileZone =
        mode == 1 && goal == pile && close && p[0] > 17.72f && p[0] < 22.22f && p[2] > -10.52f && p[2] < -7.48f;
    if (!pileZone && (!close || d > (act == BANK_TAKE                      ? 1.15f
                                     : act == BANK_STORE                   ? 1.1f
                                     : act == BANK_ARM || act == BANK_STOP ? 1.8f
                                     : act == BANK_PICK                    ? (j->since ? 2.8f : 1.95f)
                                                                           : 1.85f))) {
        j->since = 0;
        if (((mode == 3 && act == BANK_ARM) || act == BANK_PICK || act == BANK_STORE || act == BANK_ESCAPE ||
             (act == BANK_TAKE && goal != pile)) &&
            bank_approach(j, b, life, p, goal, t))
            return 2;
        return 1;
    }
    if (mode == 1 && goal == pile && !pileZone) {
        j->since = 0;
        steer_towards(b, life, goal);
        return 2;
    }
    if (!j->since) {
        j->since = t;
        H->log("bank use: T%d %s %s at %.1f %.1f %.1f", team, (char *)b->player + OFF_PLAYER_NAME, b->why, p[0],
               p[1], p[2]);
    }
    b->progressAt = b->idleAt = t;
    b->fwd = b->strafe = 0;
    float want = atan2f(goal[0] - p[0], goal[2] - p[2]);
    b->turn = d > .15f ? turn_input(soldier_yaw(life), want, 3) : 0;
    ULONGLONG dt = t - j->since;
    if (act == BANK_PICK) {
        float pitch = view_elevation(life);
        if (isfinite(pitch))
            b->pitch = fmaxf(
                -1, fminf(1, g_pvUp * (atan2f(goal[1] + .65f - p[1] - 1.55f, fmaxf(.3f, d)) - pitch) * 3));
        b->buttons |= BTN_BAG_INPUT;
        if (dt > 220)
            b->buttons |= BTN_BAG_USE | BTN_INTERACT;
        else
            b->buttons |= BTN_USE_RELEASE;

    } else if (dt < 250)
        b->buttons |= BTN_USE_RELEASE;
    else
        b->buttons |= BTN_INTERACT;
    if (dt > (act == BANK_TAKE    ? 3650
              : act == BANK_STORE ? 2000
              : act == BANK_ARM   ? 11900
              : act == BANK_STOP  ? 6500
                                  : 1050)) {
        if (act == BANK_TAKE || (act == BANK_PICK && bankState.exit)) {
            j->haul = 1;
            j->load = slot;
            j->leg = 0;
            if (mode == 2 && goal == bagRoute[slot].pos && (p[2] > 15 || p[2] < -20 || p[0] < 10 || p[0] > 66))
                j->leg = 2;
            j->until = t + (mode == 1 ? 180000 : 300000);
            H->log("bank run: T%d %s leaving %s", team, (char *)b->player + OFF_PLAYER_NAME,
                   goal == pile ? "pile"
                   : mode == 1  ? "raid"
                                : "bag");
        }
        // Reaching a helicopter does not guarantee delivery. Only release
        // the runner when its package marker disappears. If this exit
        // rotates out, the next scan sends the same runner to the new one.
        if (act == BANK_ESCAPE && goal == exitGoal && dt < 3500)
            return 2;
        if (act == BANK_STORE)
            j->haul = 0;
        j->since = 0;
        b->buttons = act == BANK_PICK ? BTN_BAG_INPUT : BTN_USE_RELEASE;
    }
    return 2;
}
