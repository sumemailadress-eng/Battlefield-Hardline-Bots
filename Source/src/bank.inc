// Bank Job objective positions from the dedicated mode layers.
// Use live marker flags for stage changes, never award cash or move bags here.
typedef struct BankJob {
    void *player, *life;
    int team, role, action, haul, load, leg;
    ULONGLONG atExit, since, until, last, report, blocked;
    float point[3], local[sizeof(((Bot *)0)->doorPath) / sizeof(float)];
    int count, index, garage, escortOf, clearFor, retrieving, roofGuard, score, kills, table, awardedTable;
    ULONGLONG touch, sample, award;
    float step[3];
    ULONGLONG walkUntil;
    ULONGLONG localAt, tryOtherAt, approachSince, lockerUntil;
    int lockerStep;
    unsigned doorChoice;
    float escapeDest[3];
    ULONGLONG exitSince;
    ULONGLONG rearRetryAfter;
    int scoredPickup;
} BankJob;
// The two table icons remain stationary. Remember the last live runner location
// for a short recovery attempt while the native return countdown is running.
typedef struct BagRoute {
    int runner;
    ULONGLONG last, dropUntil;
    float pos[3];
    void *human, *humanLife;
    int home[2],recovering,retrieve[3];
    ULONGLONG nextHome;
} BagRoute;
typedef struct HumanPickup {
    void *player,*life;
    ULONGLONG sample,touch;
    int score,kills,table;
} HumanPickup;
static HumanPickup humanPickups[64];
static BagRoute bagRoute[2];
static BankJob bankJobs[MAX_BOTS];
static struct {
    ULONGLONG roofRefresh;
    int guards[6], advance[6];
    ULONGLONG advanceRefresh;
    float money[3][3];
    unsigned moneySeen;
    int nExits, nDoors, nTables, owner[8], nNeutral, neutralFlags[12];
    float neutral[12][3];
    float exits[8][3], doors[8][3], reserve[8][3];
    int nReserve;
    int rearOpen, frontOpen, rearChecks, frontChecks;
    unsigned openingGrid, walkMask;
    int stairCell[7], stairReady, stairLinks[7];
    int lane, checked[2], nAccess, accessRow;
    float access[8][3];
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
                                           : strstr(g_levelKey, "_BloodMoney0") != NULL;
}
static void bank_reset(void)
{
    memset(supportSlots, 0, sizeof supportSlots);
    memset(humanPickups,0,sizeof humanPickups);
    memset(bagRoute, 0, sizeof bagRoute);
    memset(bankJobs, 0, sizeof bankJobs);
    memset(&bankState, 0, sizeof bankState);
    memcpy(bankState.bag, bags, sizeof bags);
}
static void bank_marker(int k, int flags, int team, const float *p)
{
    if (bank_mode() == 1) {
        if ((flags & 8) && (k == 12 || (k == 11 && (team == 1 || team == 2)))) {
            int idx = k == 12 ? 0 : team;
            memcpy(bankState.money[idx], p, 12);
            bankState.money[idx][1] -= idx ? .5f : 1.f;
            bankState.moneySeen |= 1u << idx;
        }
        return;
    }
    if (bank_mode() == 3) {
        if (k == 10 && team == 2 && !(flags & 8) && bankState.nReserve < 8) {
            float *dest = bankState.reserve[bankState.nReserve++];
            memcpy(dest, p, 12);
            dest[1] -= 1;
        }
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
    if (k == 10 && team == 2 && (flags & 8) && bankState.nExits < 8) {
        float *dest = bankState.exits[bankState.nExits++];
        memcpy(dest, p, 12);
        dest[1] -= 1;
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
// These are candidate endpoints on different components of the saved grid.
// Only bridge an actual staircase or open aisle after verifying each step.
static int heist_lane(const float *a, const float *b)
{
    float len = dist2d(a, b);
    if (len < .5f || nav_fixed_wall_blocks(a, b) || !floor_continuous(a, b))
        return 0;
    // The route smoother normally leaves 60 cm on either side of the centre.
    // Check the actual pedestrian opening, including both shoulders and headroom.
    for (int side = -1; side <= 1; side++) {
        float dx = .37f * side * (b[2] - a[2]) / len, dz = .37f * side * (a[0] - b[0]) / len;
        for (int k = 0; k < 3; k++) {
            float h = .52f + k * .53f;
            float u[] = {a[0] + dx, a[1] + h, a[2] + dz}, v[] = {b[0] + dx, b[1] + h, b[2] + dz};
            if (ray_cast(u, v, NULL, NULL) || ray_cast(v, u, NULL, NULL))
                return 0;
        }
    }
    return 1;
}
static void heist_check_walk(void)
{
    static const struct {
        const char *key;
        float a[3], b[3];
    } pairs[] = {{"mp_growhouse_Heist0", {44.4f, 57.8f, 196.5f}, {46.4f, 59.1f, 196.5f}},
                 {"mp_growhouse_Heist0", {44.4f, 57.8f, 198.5f}, {46.4f, 59.1f, 198.5f}},
                 {"mp_growhouse_Heist0", {72.4f, 60.0f, 200.5f}, {68.4f, 62.7f, 200.5f}},
                 {"mp_growhouse_Heist0", {74.4f, 59.2f, 200.5f}, {70.4f, 61.4f, 200.5f}},
                 {"mp_growhouse_Heist0", {72.4f, 60.0f, 200.5f}, {70.4f, 61.4f, 200.5f}},
                 {"mp_growhouse_Heist0", {70.4f, 61.4f, 200.5f}, {68.4f, 62.7f, 200.5f}},
                 {"mp_growhouse_Heist0", {74.4f, 59.2f, 200.5f}, {72.4f, 60.0f, 200.5f}},
                 {"mp_growhouse_Heist0", {72.4f, 60.0f, 202.5f}, {68.4f, 62.7f, 202.5f}},
                 {"mp_growhouse_Heist0", {74.4f, 59.2f, 202.5f}, {70.4f, 61.4f, 202.5f}},
                 {"mp_growhouse_Heist0", {72.4f, 60.0f, 202.5f}, {70.4f, 61.4f, 202.5f}},
                 {"mp_growhouse_Heist0", {70.4f, 61.4f, 202.5f}, {68.4f, 62.7f, 202.5f}},
                 {"mp_growhouse_Heist0", {74.4f, 59.2f, 202.5f}, {72.4f, 60.0f, 202.5f}},
                 {"mp_growhouse_Heist0", {56.4f, 59.2f, 204.5f}, {60.4f, 59.2f, 204.5f}},
                 {"mp_growhouse_Heist0", {56.4f, 59.2f, 204.5f}, {58.4f, 59.2f, 204.5f}},
                 {"mp_growhouse_Heist0", {58.4f, 59.2f, 204.5f}, {60.4f, 59.2f, 204.5f}},
                 {"mp_growhouse_Heist0", {56.4f, 59.2f, 206.5f}, {60.4f, 59.2f, 206.5f}},
                 {"mp_growhouse_Heist0", {56.4f, 59.2f, 206.5f}, {58.4f, 59.2f, 206.5f}},
                 {"mp_growhouse_Heist0", {58.4f, 59.2f, 206.5f}, {60.4f, 59.2f, 206.5f}},
                 {"xp3_cistern02_Heist0", {17.3f, 59.8f, 90}, {19.3f, 60.8f, 88}},
                 {"xp2_museum02_Heist0", {-21.8f, 67.2f, 29}, {-21.8f, 67.2f, 27}},
                 {"xp3_cistern02_Heist0", {1.3f, 63.8f, 10}, {1.3f, 65.2f, 8}},
                 {"xp3_cistern02_Heist0", {-2.7f, 63.8f, 10}, {-2.7f, 65.2f, 8}},
                 {"xp3_cistern02_Heist0", {3.3f, 63.8f, 10}, {3.3f, 65.2f, 8}},
                 {"xp3_cistern02_Heist0", {1.3f, 63.8f, -10}, {1.3f, 65.2f, -8}},
                 {"xp3_cistern02_Heist0", {-2.7f, 63.8f, -10}, {-2.7f, 65.2f, -8}},
                 {"xp3_cistern02_Heist0", {3.3f, 63.8f, -10}, {3.3f, 65.2f, -8}}};
    if (!g_nav || g_navBuilding || (!bankState.bags[0] && !bankState.bags[1]))
        return;
    for (unsigned k = 0; k < sizeof pairs / sizeof pairs[0]; k++) {
        if (strcmp(g_levelKey, pairs[k].key) || (bankState.walkMask & (1u << k)))
            continue;
        float a[3], b[3];
        const float *lo = pairs[k].a, *hi = pairs[k].b;
        if (!nav_snap(g_nav, lo[0], lo[1], lo[2], a) || !nav_snap(g_nav, hi[0], hi[1], hi[2], b) ||
            dist2d(a, lo) > 1.45f || dist2d(b, hi) > 1.45f || fabsf(a[1] - lo[1]) > .5f ||
            fabsf(b[1] - hi[1]) > .5f || fabsf(a[1] - b[1]) > 2.85f || dist2d(a, b) > 4.5f)
            continue;
        float start[3], end[3];
        memcpy(start, a, 12);
        memcpy(end, b, 12);
        for (int lane = 0; lane <= 12; lane++) {
            if (lane != bankState.lane)
                continue;
            float w = (lane % 2 ? -1.f : 1.f) * .14f * ((lane + 1) / 2);
            float len = dist2d(start, end);
            if (len < .5f)
                break;
            float dx = w * (start[2] - end[2]) / len, dz = w * (end[0] - start[0]) / len;
            a[0] = start[0] + dx;
            a[2] = start[2] + dz;
            b[0] = end[0] + dx;
            b[2] = end[2] + dz;
            if (lane && (!foot_connector(start, a) || !foot_connector(b, end)))
                continue;
            if (!heist_lane(a, b))
                continue;
            float prev = a[1];
            int clear = 1;
            for (int n = 1; n <= 24; n++) {
                float f = n / 24.f, x = a[0] + f * (b[0] - a[0]), z = a[2] + f * (b[2] - a[2]),
                      y = a[1] + f * (b[1] - a[1]);
                float top[] = {x, y + .52f, z}, bottom[] = {x, y - .52f, z}, hit[3], normal[3];
                if (!ray_cast(top, bottom, hit, normal) || normal[1] < .68f || fabsf(hit[1] - prev) > .39f) {
                    clear = 0;
                    break;
                }
                prev = hit[1];
            }
            if (!clear || fabsf(prev - b[1]) > .25f)
                continue;
            int up = nav_add_link(g_nav, a, b, len + 1), down = nav_add_link(g_nav, b, a, len + 1);
            if (up < 0 || down < 0) {
                nav_disable_link(up);
                nav_disable_link(down);
                continue;
            }
            bankState.walkMask |= 1u << k;
            H->log("heist walk: verified both directions at %.1f %.1f %.1f", a[0], a[1], a[2]);
            break;
        }
    }
    bankState.lane = (bankState.lane + 1) % 13;
}
// Audit one small landing area at a time. Every rise has to pass the
// live body sweep and a continuous set of closely spaced tread samples.
static void objective_stairs(const float (*homes)[3],int count)
{
    const struct {
        const char *level;
        float x, z, low, high;
        int radius;
    } area[] = {{"mp_downtown_Heist0", -84, -86, 226, 241, 12},
                {"mp_downtown_Heist0", 10, -30, 249, 265, 12},
                {"mp_downtown_Heist0", 18, -23, 111, 123, 7},
                {"mp_glades_Heist0", 134, -55, 49, 57, 14},
                {"xp2_cargoship_Heist0", -147, -206, 68, 84, 6},
                {"xp2_cargoship_Heist0", -147, -133, 68, 84, 6},
                {"xp3_cistern02_Heist0", 0, 0, 60, 67, 7}};
    if (bankState.stairReady)
        return;
    int done = 1;
    // Rescue surveys around the actual hostage positions for this map.
    // Sweep only verified stair treads, never connect through ceilings.
    int total=homes?count:(int)_countof(area);
    for (int k=0;k<total && k<(int)_countof(bankState.stairCell);k++) {
        if (!homes && strcmp(g_levelKey, area[k].level))continue;
        NavGrid *g = g_nav;
        float cx=homes?homes[k][0]:area[k].x,cz=homes?homes[k][2]:area[k].z;
        float low=homes?homes[k][1]-9:area[k].low,high=homes?homes[k][1]+9:area[k].high;
        int center=nav_cell_index(g,cx,cz),r=homes?(int)ceilf(24.f/g->cell):area[k].radius,w=2*r+1;
        if(center<0 || g->cell<(homes?.99f:1.8f) || g->cell>2.2f)
            continue;
        if (bankState.stairCell[k] < w * w)
            done = 0;
        for (int pass = 0; pass < (homes?3:8) && bankState.stairCell[k] < w * w; pass++) {
            int index = bankState.stairCell[k]++, x = center % g->w + index % w - r,
                z = center / g->w + index / w - r;
            if (x < 1 || x >= g->w - 1 || z < 1 || z >= g->h - 1)
                continue;
            for (int layer = 0; layer < NAV_LAYERS; layer++) {
                int a = (z * g->w + x) * NAV_LAYERS + layer;
                if (!(g->flags[a] & NAV_WALKABLE) || g->height[a] < low || g->height[a] > high)
                    continue;
                for (int dx = -1; dx <= 1; dx++)
                    for (int dz = 0; dz <= 1; dz++) {
                        if (!dz && dx < 1)
                            continue;
                        for (int j = 0; j < NAV_LAYERS; j++) {
                            int b = ((z + dz) * g->w + x + dx) * NAV_LAYERS + j;
                            if (!(g->flags[b] & NAV_WALKABLE) || ((g->flags[a] | g->flags[b]) & NAV_WATER))
                                continue;
                            float rise = fabsf(g->height[b] - g->height[a]);
                            float scale=homes?g->cell*.5f:1.f;
                            if (rise < .72f*scale || rise > (dx && dz ? 2.35f : 1.68f)*scale)
                                continue;
                            int wideScan = homes || !strcmp(g_levelKey, "xp2_cargoship_Heist0") || !strcmp(g_levelKey,"mp_downtown_Heist0");
                            for (int lane = 0; lane <= (wideScan ? 8 : 0); lane++) {
                                float u[3], v[3];
                                nav_node_pos(g, a, u);
                                nav_node_pos(g, b, v);
                                float off = (lane % 2 ? -1 : 1) * .2f * ((lane + 1) / 2);
                                if (lane) {
                                    float len = dist2d(u, v);
                                    float x = off * (v[2] - u[2]) / len, z = off * (u[0] - v[0]) / len;
                                    float a0[] = {u[0] + x, u[1], u[2] + z}, b0[] = {v[0] + x, v[1], v[2] + z};
                                    if (!ladder_supported(a0) || !ladder_supported(b0) ||
                                        nav_fixed_wall_blocks(u, a0) || nav_fixed_wall_blocks(v, b0))
                                        continue;
                                    memcpy(u, a0, 12);
                                    memcpy(v, b0, 12);
                                }
                                if (!heist_lane(u, v))
                                    continue;
                                int clear = 1;
                                float prior = u[1];
                                for (int n = 1; n <= 16; n++) {
                                    float f = n / 16.f,
                                          top[] = {u[0] + f * (v[0] - u[0]), u[1] + f * (v[1] - u[1]) + .48f,
                                                   u[2] + f * (v[2] - u[2])};
                                    float bottom[] = {top[0], top[1] - .96f, top[2]}, h[3], normal[3];
                                    if (!ray_cast(top, bottom, h, normal) || normal[1] < .68f ||
                                        fabsf(prior - h[1]) > .38f || last_hit_is_water()) {
                                        clear = 0;
                                        break;
                                    }
                                    prior = h[1];
                                }
                                if (clear && fabsf(prior - v[1]) < .22f) {
                                    bankState.stairLinks[k]+=nav_stair_pair(g,a,b,off);
                                    break;
                                }
                            }
                        }
                    }
            }
        }
    }
    if(done && homes)H->log("rescue stairs: %s verified %d and %d pairs",g_levelKey,bankState.stairLinks[0],bankState.stairLinks[1]);
    if(done && !strcmp(g_levelKey,"mp_downtown_Heist0"))
        H->log("heist stairs: %d west, %d east, %d lobby verified stair links",
               bankState.stairLinks[0],bankState.stairLinks[1],bankState.stairLinks[2]);
    bankState.stairReady = done;
}
// Score snapshots come from the launcher's local chat bridge. A HUD exit
// transition is global, so it cannot identify the second pickup or a recovery.
static int heist_live(int k)
{
    if (k < 0 || k >= H->botCount)
        return 0;
    BankJob *j = bankJobs + k;
    return j->team == 2 && j->player && j->player == H->bots[k] && j->life &&
           j->life == bot_soldier(j->player) && g_bot[k].alive && j->last >= g_bot[k].spawnAt;
}
static void heist_claim(int k, int a, ULONGLONG t, int award)
{
    BagRoute *r = bagRoute + a;
    BankJob *j = bankJobs + k;
    if (!heist_live(k) || !bankState.bags[a] || j->haul || r->runner || r->human)
        return;
    const float *p = player_pos(j->player);
    if (!p)
        return;
    j->leg =
        bank_mode() == 2 && r->dropUntil > t && (p[2] > 15 || p[2] < -20 || p[0] < 10 || p[0] > 66) ? 2 : 0;
    j->haul = 1;
    j->load = a;
    j->until = award ? ~(ULONGLONG)0 : t + 300000;
    j->since = j->exitSince = j->atExit = 0;
    j->scoredPickup = award;
    Bot *carrier=&g_bot[k];
    carrier->exploreUntil=carrier->escapeUntil=carrier->unstickUntil=carrier->slideUntil=0;
    carrier->npts=carrier->wp=0;
    carrier->planAt=0;
    carrier->route=carrier->lroute=-1;
    nav_cancel_path(k);
    j->escortOf = j->clearFor = 0;
    *r = (BagRoute){k + 1, t};
    memcpy(r->pos, p, 12);
    H->log("heist carrier: %s table %d %s", (char *)j->player + OFF_PLAYER_NAME, a,
           award ? "pickup score" : "interaction estimate");
}
// A return does not move the HUD icon. Listen at both the last drop and
// the original table, including when the native return beats our estimate.
static float package_gap(const BagRoute *r,int a,const float *p,ULONGLONG t)
{
    const float *home=bankState.bag[a];
    float gap=fabsf(home[1]-p[1])<1.8f ? dist2d(home,p) : 1e6f;
    if(t<r->dropUntil && fabsf(r->pos[1]-p[1])<1.8f)
        gap=fminf(gap,dist2d(r->pos,p));
    return gap;
}
static void heist_scores(ULONGLONG t, int first)
{
    static ULONGLONG pulse, received;
    if (t >= pulse) {
        char watch[64];
        snprintf(watch,sizeof watch,"Thugbot_heist.%d.watch", H->gamePort);
        FILE *w = fopen(watch, "wb");
        if (w)
            fclose(w);
        pulse = t + 3000;
    }
    for (int k = 0; k < H->botCount; k++) {
        if (!heist_live(k))
            continue;
        BankJob *j = bankJobs + k;
        const float *p = player_pos(j->player);
        if (!p || j->haul)
            continue;
        float best = 3.2f;
        for (int a = 0; a < 2; a++) {
            BagRoute *r = bagRoute + a;
            if (!bankState.bags[a] || r->runner)
                continue;
            if(r->human)continue;
            float gap=package_gap(r,a,p,t);
            if (gap < best) {
                j->touch = t;
                j->table = a;
                best = gap;
            }
        }
    }
    // Match a human pickup to the same score, proximity and life checks.
    int humans=0;
    for(int h=0;h<g_playerCount && humans<64;h++){
        void *pl=g_players[h];
        if(!pl || is_bot_player(pl) || FIELD(pl,OFF_PLAYER_TEAM,int)!=2)continue;
        void *life=bot_soldier(pl);
        const float *p=life?player_pos(pl):NULL;
        if(!p)continue;
        HumanPickup *u=humanPickups+humans++;
        if(u->player!=pl || u->life!=life)*u=(HumanPickup){pl,life};
        float best=3.2f;
        for(int a=0;a<2;a++){
            BagRoute *r=bagRoute+a;
            if(!bankState.bags[a] || r->runner || r->human)continue;
            float gap=package_gap(r,a,p,t);
            if(gap<best){best=gap;u->table=a;u->touch=t;}
        }
    }
    WIN32_FILE_ATTRIBUTE_DATA info;
    char file[64];
    snprintf(file,sizeof file,"Thugbot_heist.%d.scores",H->gamePort);
    if (GetFileAttributesExA(file, GetFileExInfoStandard, &info)) {
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        ULARGE_INTEGER stamp, clock;
        memcpy(&stamp, &info.ftLastWriteTime, 8);
        memcpy(&clock, &now, 8);
        static ULONGLONG seen;
        if (clock.QuadPart - stamp.QuadPart < 20000000 && seen != stamp.QuadPart) {
            FILE *f = fopen(file, "rb");
            if (f) {
                seen = stamp.QuadPart;
                received = t;
                char line[256];
                while (fgets(line, sizeof line, f)) {
                    int points, kills, off = 0;
                    if (sscanf(line, "%d%d%n", &points, &kills, &off) != 2 || line[off] != '\t')
                        continue;
                    char *name = line + off + 1;
                    name[strcspn(name, "\r\n")] = 0;
                    for(int h=0;h<humans;h++){
                        HumanPickup *u=humanPickups+h;
                        if(strcmp((char*)u->player+OFF_PLAYER_NAME,name))continue;
                        BagRoute *r=bagRoute+u->table;
                        if(u->sample && t-u->sample<2400 && u->touch && t-u->touch<2400 &&
                           points-u->score==150 && kills==u->kills && bankState.bags[u->table] &&
                           !r->runner && !r->human && bagRoute[1-u->table].human!=u->player){
                            *r=(BagRoute){0};r->human=u->player;r->humanLife=u->life;r->last=t;
                            memcpy(r->pos,soldier_pos(u->life),12);
                            H->log("heist human carrier: %s table %d pickup score",name,u->table);
                        }
                        u->score=points;u->kills=kills;u->sample=t;
                    }
                    for (int k = 0; k < H->botCount; k++) {
                        BankJob *j = bankJobs + k;
                        if (!heist_live(k) || strcmp((char *)j->player + OFF_PLAYER_NAME, name))
                            continue;
                        if (j->sample && t - j->sample < 2400 && points - j->score == 150 &&
                            j->kills == kills && j->touch && t - j->touch < 2400) {
                            j->award = t;
                            j->awardedTable = j->table;
                        }
                        j->score = points;
                        j->kills = kills;
                        j->sample = t;
                        break;
                    }
                }
                fclose(f);
            }
        }
    }
    if (!bankState.exit)
        return;
    for (int k = 0; k < H->botCount; k++) {
        BankJob *j = bankJobs + k;
        if (j->award && t - j->award < 2200 && heist_live(k)) {
            heist_claim(k, j->awardedTable, t, 1);
            j->award = 0;
        }
    }
    // Standalone server without the bridge. Prefer the current user of the
    // package, and only infer a single runner on a new extraction signal.
    if (first && (!received || t - received > 2500)) {
        int best = -1;
        float cost = 3.2f;
        for (int k = 0; k < H->botCount; k++) {
            BankJob *j = bankJobs + k;
            if (!heist_live(k) || !j->touch || t - j->touch > 700 || j->haul)
                continue;
            const float *p = player_pos(j->player);
            if (!p)
                continue;
            float d = dist2d(p, bankState.bag[j->table]) - (j->since ? 1 : 0);
            if (d < cost) {
                cost = d;
                best = k;
            }
        }
        if (best >= 0)
            heist_claim(best, bankJobs[best].table, t, 0);
    }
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
    BANK_TRANSIT,
    BANK_CHASE
};
// Keep two live criminals covering a possible return, independently of
// the search at the drop. Refill casualties and avoid stealing close escorts.
static void package_recovery(int a,ULONGLONG t)
{
    BagRoute *r=bagRoute+a;
    if(!bankState.bags[a] || r->runner || r->human || !r->recovering)return;
    if(r->dropUntil && t>=r->dropUntil){
        memset(r->retrieve,0,sizeof r->retrieve);
        r->dropUntil=0; // expired, still awaiting a new pickup
        H->log("heist recovery: table %d ends drop search",a);
        for(int k=0;k<H->botCount;k++){
            BankJob *j=bankJobs+k;
            if(j->team!=2 || j->action!=BANK_PICK || j->load!=a || j->haul)continue;
            if(dist2d(j->point,bankState.bag[a])<2 && fabsf(j->point[1]-bankState.bag[a][1])<1.5f)continue;
            j->since=j->localAt=j->approachSince=0;
            j->count=j->index=0;
            Bot *b=g_bot+k;
            b->npts=b->wp=0;b->planAt=0;b->route=b->lroute=-1;
            nav_cancel_path(k);
        }
    }
    if(t<r->nextHome)return;
    r->nextHome=t+1500;
    BagRoute *other=bagRoute+1-a;
    // Select by travel distance and floor. A nearby escort can take over
    // immediately, even while the team still has another active runner.
    if(t<r->dropUntil){
        for(int n=0;n<3;n++){
            int best=-1;float cost=1e9f;
            for(int k=0;k<H->botCount;k++){
                BankJob *j=bankJobs+k;
                if(!heist_live(k) || j->haul || g_bot[k].inVehicle || t-j->last>2000 ||
                   (j->since && (j->action!=BANK_PICK || j->load!=a)) ||
                   (j->escortOf && j->escortOf==other->runner) ||
                   (other->dropUntil>t && (other->retrieve[0]==k+1 || other->retrieve[1]==k+1 || other->retrieve[2]==k+1)))continue;
                if((n>0 && r->retrieve[0]==k+1) || (n>1 && r->retrieve[1]==k+1))continue;
                const float *p=player_pos(j->player);
                if(!p)continue;
                float gap=dist2d(p,r->pos)+5*fabsf(p[1]-r->pos[1]);
                if(r->retrieve[n]==k+1)gap-=12;
                if(gap<cost){cost=gap;best=k;}
            }
            if(best>=0 && r->retrieve[n]!=best+1)
                H->log("heist retrieve: %s rushes table %d drop at %.1f %.1f %.1f",
                    (char*)bankJobs[best].player+OFF_PLAYER_NAME,a,r->pos[0],r->pos[1],r->pos[2]);
            r->retrieve[n]=best+1;
        }
    }
    for(int n=0;n<2;n++){
        int best=-1;float cost=1e9f;
        for(int k=0;k<H->botCount;k++){
            BankJob *j=bankJobs+k;
            if(r->retrieve[0]==k+1 || r->retrieve[1]==k+1 || r->retrieve[2]==k+1 ||
               other->retrieve[0]==k+1 || other->retrieve[1]==k+1 || other->retrieve[2]==k+1)continue;
            if(!heist_live(k) || j->haul || j->escortOf || g_bot[k].inVehicle ||
               t-j->last>2000 || r->home[1-n]==k+1 ||
               (other->recovering && !other->human && (other->home[0]==k+1 || other->home[1]==k+1)))continue;
            const float *p=player_pos(j->player);
            if(!p)continue;
            float gap=dist2d(p,bankState.bag[a])+4*fabsf(p[1]-bankState.bag[a][1]);
            if(j->since && (j->action!=BANK_PICK || j->load!=a || gap>4))continue;
            if(j->action==BANK_PICK && j->load!=a && dist2d(p,j->point)<12)continue;
            if(r->dropUntil>t && dist2d(p,r->pos)<6 && gap>9)continue;
            if(r->home[n]==k+1)gap-=18;
            if(gap<cost){cost=gap;best=k;}
        }
        if(best>=0 && r->home[n]!=best+1)
            H->log("heist recovery: %s returns to table %d",(char*)bankJobs[best].player+OFF_PLAYER_NAME,a);
        r->home[n]=best+1;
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
    bankState.nReserve = bankState.nNeutral = bankState.nDoors = bankState.nExits = 0;
    ctf_scan(2, NULL, NULL);
    if (bank_mode() == 3) {
        heist_tables();
        static float lastDoors[8][3];
        static int owners[8], count;
        static char lastLevel[96];
        if (strcmp(lastLevel, g_levelKey)) {
            snprintf(lastLevel, sizeof lastLevel, "%s", g_levelKey);
            count = 0;
        }
        for (int a = 0; a < bankState.nDoors; a++) {
            const float *d = bankState.doors[a];
            int seen = 0;
            for (int k = 0; k < bankState.nAccess; k++)
                if (dist2d(bankState.access[k], d) < 2 && fabsf(bankState.access[k][1] - d[1]) < 1.6f)
                    seen = 1;
            if (!seen && bankState.nAccess < 8)
                memcpy(bankState.access[bankState.nAccess++], d, 12);
            if (a >= count || owners[a] != bankState.owner[a] || memcmp(lastDoors[a], d, 12)) {
                H->log("heist access: %.1f %.1f %.1f team %d", d[0], d[1], d[2], bankState.owner[a]);
                memcpy(lastDoors[a], d, 12);
                owners[a] = bankState.owner[a];
            }
        }
        count = bankState.nDoors;
    }
    // A grid saved before the vault opened still has the closed wall.
    // Only check exposed packages. Temporary links disappear on level reset.
    if (g_nav && !g_navBuilding && bank_mode() >= 2) {
        if (bankState.openingGrid != g_nav->serial) {
            bankState.openingGrid = g_nav->serial;
            memset(bankState.stairCell, 0, sizeof bankState.stairCell);
            memset(bankState.stairLinks,0,sizeof bankState.stairLinks);
            bankState.stairReady = 0;
            bankState.walkMask = 0;
            bankState.accessRow = 0;
            bankState.checked[0] = bankState.checked[1] = 0;
        }
        objective_stairs(NULL,0);
        for (int slot = 0; slot < 2; slot++) {
            if (!bankState.bags[slot] || bankState.checked[slot] >= 7)
                continue;
            int row = bankState.checked[slot]++;
            int added = nav_open_passage_row(g_nav, ray_cast, bankState.bag[slot], row - 3);
            if (added)
                H->log("heist passage: %d temporary links at table %d", added, slot);
            break;
        }
    }
    if (bank_mode() == 3)
        heist_check_walk();
    // A remote entrance can be outside the table scan. Retest the actual
    // doorway on its own floor after opening, one strip per scan.
    if (g_nav && !g_navBuilding && bankState.nAccess && (bankState.bags[0] || bankState.bags[1])) {
        int row = bankState.accessRow++;
        if (row < bankState.nAccess * 7) {
            int n = nav_open_passage_row(g_nav, ray_cast, bankState.access[row / 7], row % 7 - 3);
            if (n)
                H->log("heist entrance: %d links at access %d", n, row / 7);
        } else if (row >= bankState.nAccess * 7 + 40)
            bankState.accessRow = 0;
    }
    if (bank_mode() == 2) {
        // The two breach markers don't describe a second opening once
        // the bags are exposed. Check the actual passages independently.
        float rearA[] = {20.45f, 66.52f, 14}, rearB[] = {20.45f, 66.52f, 10.5f};
        float frontA[] = {32.15f, 66.52f, -3}, frontB[] = {32.15f, 66.52f, 1.5f};
        bankState.rearChecks = ray_cast(rearA, rearB, NULL, NULL) ? 0 : bankState.rearChecks + 1;
        bankState.frontChecks = ray_cast(frontA, frontB, NULL, NULL) ? 0 : bankState.frontChecks + 1;
        if (!bankState.rearOpen && bankState.rearChecks >= 3) {
            bankState.rearOpen = 1;
            if (bankState.nAccess < 8)
                memcpy(bankState.access[bankState.nAccess++], breaches[0], 12);
            bankState.accessRow = 0;
            if (!bankState.frontOpen)
                bankState.side = 1;
            H->log("bank passage: rear wall open");
        }
        if (!bankState.frontOpen && bankState.frontChecks >= 3) {
            bankState.frontOpen = 1;
            if (bankState.nAccess < 8)
                memcpy(bankState.access[bankState.nAccess++], drill, 12);
            bankState.accessRow = 0;
            H->log("bank passage: front open");
        }
    }
    if (bankState.drill && !bankState.rearOpen)
        bankState.side = 0;
    if (bank_mode() == 2 && previous && (bankState.bags[0] || bankState.bags[1])) {
        bankState.knownBreach = 1;
        bankState.side = previous == 1;
        H->log("bank breach: packages available, checking both passages");
    }
    if (bankState.drill && !bankState.exit && !bankState.bags[0] && !bankState.bags[1])
        memset(bagRoute, 0, sizeof bagRoute);
    for (int a = 0; a < 2; a++) {
        BagRoute *r = bagRoute + a;
        if (!bankState.bags[a]) {
            *r = (BagRoute){0};
            continue;
        }
        if(r->human){
            const float *at=NULL;
            for(int h=0;h<g_playerCount;h++){
                void *pl=g_players[h];
                if(pl==r->human && !is_bot_player(pl) && FIELD(pl,OFF_PLAYER_TEAM,int)==2 &&
                   bot_soldier(pl)==r->humanLife){at=player_pos(pl);break;}
            }
            if(at){memcpy(r->pos,at,12);r->last=t;continue;}
            r->human=r->humanLife=NULL;r->recovering=1;r->dropUntil=t+35000;
        }
        if (r->runner) {
            // Door and vault interactions can own several seconds of movement.
            // A live carrier still has its package during those ticks.
            int k = r->runner - 1;
            if (heist_live(k)) {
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
            r->recovering=1;
            r->dropUntil=dist2d(r->pos,bankState.out)>4 ? t+35000 : 0;
        }
    }
    heist_scores(t, !hadExit && bankState.exit);
    for(int a=0;a<2;a++)package_recovery(a,t);
    if (old != bankState.drill + bankState.bags[0] * 2 + bankState.bags[1] * 4 + bankState.exit)
        H->log("bank stage: drill %d bags %d %d exit %d", bankState.drill, bankState.bags[0], bankState.bags[1],
               bankState.exit);
    if(!hadExit && bankState.exit && !strcmp(g_levelKey,"mp_downtown_Heist0")){
        for(int a=0;a<bankState.nExits;a++){
            const float *q=bankState.exits[a];
            H->log("heist handoff: %.1f %.1f %.1f",q[0],q[1],q[2]);
        }
    }
}
static const char *bankText[] = {"",
                                 "collecting cash",
                                 "returning cash",
                                 "setting up break-in",
                                 "stopping break-in",
                                 "taking package",
                                 "extracting package",
                                 "guarding vault",
                                 "escorting runner",
                                 "flanking vault", "pursuing carrier"};
// Short last leg around the vault entrance on the local half-metre grid.
static int bank_approach(BankJob *j, Bot *b, void *life, const float *p, const float *goal, ULONGLONG t)
{
    if (fabsf(p[1] - goal[1]) > 1.2f || dist2d(p, goal) > 13 || b->doorId || b->openingUntil > t)
        return 0;
    if (door_walk(p, goal)) {
        steer_towards(b, life, goal);
        return 1;
    }
    // Keep a usable corner until reached. Rebuilding the local route mid-turn
    // can send a bot back to the opposite side of the same doorway.
    if (t >= j->localAt) {
        j->localAt = t + 3500;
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
    while (j->index < j->count && fabsf(p[1]-j->local[j->index*3+1])<1.25f &&
           dist2d(p, j->local + j->index * 3) < .65f)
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
// Keep the carrier and its cover together when a street handoff and
// a rooftop handoff are active. Never substitute a dormant marker.
static const float *heist_exit(const float *selected)
{
    // While landings are being checked, prefer a street handoff if one is
    // active. Once the scan ends let each package use its assigned exit.
    if (bankState.nExits < 2 || (bankState.stairReady && strcmp(g_levelKey, "mp_growhouse_Heist0")))
        return selected;
    float threshold = !strcmp(g_levelKey, "mp_downtown_Heist0")    ? 200
                      : !strcmp(g_levelKey, "mp_growhouse_Heist0") ? 72
                                                                   : 1e9f;
    if (!strcmp(g_levelKey, "xp2_cargoship_Heist0"))
        threshold = 80;
    if (!strcmp(g_levelKey, "mp_glades_Heist0") && fabsf(selected[0] - 133.6f) < 2)
        for (int k = 0; k < bankState.nExits; k++)
            if (fabsf(bankState.exits[k][0] - 133.6f) > 2)
                return bankState.exits[k];
    if (!strcmp(g_levelKey, "xp3_cistern02_Heist0") && fabsf(selected[0]) < 2 && fabsf(selected[2]) < 2)
        for (int k = 0; k < bankState.nExits; k++)
            if (fabsf(bankState.exits[k][0]) > 2)
                return bankState.exits[k];
    if (selected[1] >= threshold)
        for (int k = 0; k < bankState.nExits; k++)
            if (bankState.exits[k][1] < threshold)
                return bankState.exits[k];
    return selected;
}
// On a stacked stair the closest grid point can be the flight overhead.
// Stay on the same landing and look ahead only through verified walkable spans.
static int heist_pass(Bot *b, void *life, const float *p, const float *goal, int act, ULONGLONG t)
{
    if (act != BANK_PICK && act != BANK_ESCAPE && act != BANK_GUARD && act != BANK_ARM)
        return 0;
    int out = act == BANK_ESCAPE;
    if (!strcmp(g_levelKey, "mp_growhouse_Heist0")) {
        // Once clear of the last step, release the stair guide completely.
        // Otherwise its nearest endpoint pulls the bot back from the next room.
        if (!out && p[1] < 57.55f && p[0] < 44.1f) {
            static const float turn[] = {41.6f, 57.3f, 204.6f};
            if (p[2] < 203.2f && p[2] > 196.f && p[0] > 39.f && goal[2] > 208 && heist_lane(p, turn)) {
                b->why = "clearing vault landing";
                steer_towards(b, life, turn);
                b->buttons |= BTN_SPRINT;
                return 1;
            }
            return 0;
        }
        if (out && p[1] > 63.8f && p[0] > 68.65f)
            return 0;
        int approach =
            !out && goal[1] > 58.6f && goal[0] > 57 && goal[0] < 60 && goal[2] > 203.5f && goal[2] < 207;
        if ((approach && p[0] < 61.8f) || (!out && !approach && goal[1] > 58.6f) || p[0] < 41 || p[0] > 78 ||
            p[2] < 194 || p[2] > 208 || p[1] < 57 || p[1] > 64.4f || (p[1] < 58 && p[0] > 46) ||
            (p[0] > 58 && p[2] < 203.5f))
            return 0;
        static const float way[][3] = {{43.2f, 57.3f, 198.1f}, {46.5f, 59.2f, 198.1f}, {54.1f, 59.2f, 198.1f},
                                       {54.1f, 59.2f, 205.f},  {60.1f, 59.2f, 205.f},  {61.4f, 59.3f, 205.f},
                                       {64.5f, 61.3f, 205.f},  {67.f, 63.f, 205.f},    {69.4f, 64.f, 205.f}};
        int n = sizeof(way) / sizeof(way[0]), at = -1;
        float best = 7.f;
        for (int k = 0; k < n; k++) {
            float d = dist2d(p, way[k]) + 2 * fabsf(p[1] - way[k][1]);
            if (d < best && (d < .45f || heist_lane(p, way[k]))) {
                at = k;
                best = d;
            }
        }
        if (at < 0 || (!out && at == 0 && best < 1.f) || (out && at == n - 1 && best < 1.f))
            return 0;
        int dir = out ? 1 : -1;
        for (int ahead = 3; ahead >= 0; ahead--) {
            int j = at + dir * ahead;
            if ((approach && j < 4) || j < 0 || j >= n || (!ahead && best < 1.1f))
                continue;
            if (heist_lane(p, way[j])) {
                b->why = out ? "leaving vault stairs" : "entering vault stairs";
                steer_towards(b, life, way[j]);
                b->buttons |= BTN_SPRINT;
                return 1;
            }
        }
    } else if (out && !strcmp(g_levelKey, "xp3_cistern02_Heist0") && p[0] > 9 && p[0] < 20 && p[2] > 88 &&
               p[2] < 101 && p[1] > 57 && p[1] < 61.2f) {
        static const float way[][3] = {
            {14.3f, 58.5f, 95.1f}, {15.3f, 58.8f, 92}, {17.3f, 59.8f, 90}, {19.3f, 60.8f, 88}};
        if (dist2d(p, way[3]) < 2.75f && !heist_lane(p, way[3])) {
            static const float button[] = {18.95f, 60.58f, 91.04f};
            float dx = button[0] - p[0], dz = button[2] - p[2], gap = hypotf(dx, dz);
            float eye[] = {p[0], p[1] + 1.25f, p[2]}, hit[3];
            if (gap > 1.8f || fabsf(eye[1] - button[1]) > 1.5f ||
                (ray_cast(eye, button, hit, NULL) && dist2d(hit, button) > .3f)) {
                if (!heist_lane(p, way[2]))
                    return 0;
                steer_towards(b, life, way[2]);
            } else {
                b->fwd = b->strafe = 0;
                b->turn = turn_input(soldier_yaw(life), atan2f(dx, dz), 3);
                float pitch = view_elevation(life);
                if (isfinite(pitch))
                    b->pitch = fmaxf(
                        -1, fminf(1, g_pvUp * (atan2f(button[1] - p[1] - 1.55f, fmaxf(.4f, gap)) - pitch) * 3));
                b->buttons |= ((t / 800) % 3) ? BTN_INTERACT : BTN_USE_RELEASE;
            }
            b->why = "opening stair door";
            return 1;
        }
        for (int k = 3; k >= 0; k--) {
            if (way[k][2] > p[2] + .2f || !heist_lane(p, way[k]))
                continue;
            steer_towards(b, life, way[k]);
            b->buttons |= BTN_SPRINT;
            b->why = "leaving vault stairs";
            return 1;
        }
    }
    return 0;
}
static int heist_same(const float *a, const float *b) { return dist2d(a, b) < 2 && fabsf(a[1] - b[1]) < 2; }
static const float *heist_assign(BankJob *j, const float *p, const float *preferred, ULONGLONG t)
{
    int other = bagRoute[1 - j->load].runner - 1;
    BankJob *mate = heist_live(other) ? bankJobs + other : NULL;
    const float *chosen = preferred;
    float best = 1e9f;
    // A live handoff stays assigned. Only replan the route around a blockage.
    if(j->exitSince){
        for(int a=0;a<bankState.nExits;a++)
            if(heist_same(j->escapeDest,bankState.exits[a]))return j->escapeDest;
    }
    for (int a = 0; a < bankState.nExits; a++) {
        const float *e = bankState.exits[a];
        int busy = mate && mate->haul && mate->exitSince && heist_same(mate->escapeDest, e);
        float cost = (busy ? 20000.f : 0) +
                     (heist_same(e, preferred) ? -1000.f : 0) + dist2d(e, p) + 3 * fabsf(e[1] - p[1]);
        if (cost < best) {
            chosen = e;
            best = cost;
        }
    }
    int change = !j->exitSince || !heist_same(chosen, j->escapeDest);
    if (change) {
        H->log("heist exit: %s table %d to %.1f %.1f %.1f active %d", (char *)j->player + OFF_PLAYER_NAME,
               j->load, chosen[0], chosen[1], chosen[2], bankState.nExits);
        j->atExit = j->since = 0;
        memcpy(j->escapeDest, chosen, 12);
        j->exitSince = t;
    }
    return chosen;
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
    int bankLayout = !strcmp(g_levelKey, "mp_bank_BloodMoney0") || !strcmp(g_levelKey, "xp25_bank_BloodMoney0");
    if (mode == 1) {
        if (!bankLayout) {
            if (t >= bankState.next) {
                bankState.next = t + 800;
                bankState.moneySeen = 0;
                ctf_scan(2, NULL, NULL);
            }
            if (bankState.moneySeen != 7)
                return 0;
            memcpy(pile, bankState.money[0], 12);
        }
        if (j->haul) {
            goal = bankLayout ? vaults[team] : bankState.money[team];
            act = BANK_STORE;
        } else if (role < 21) {
            goal = bankLayout ? posts[team - 1][(b->seed >> 15) % 4] : bankState.money[team];
            act = BANK_GUARD;
        } else if (role >= 84) {
            goal = bankLayout ? vaults[3 - team] : bankState.money[3 - team];
            act = BANK_TAKE;
        } else {
            goal = pile;
            act = BANK_TAKE;
        }
    } else if (mode == 3) {
        bank_scan(t);
        if (j->haul && bagRoute[j->load].runner != i + 1)
            j->haul = 0;
        if (j->haul && bankState.exit) {
            j->leg = 2;
            goal = bankState.exits[j->load % bankState.nExits];
            if (!strcmp(g_levelKey, "mp_downtown_Heist0") && bankState.nExits > 1) {
                // Match each package to an exit on its side of the interchange.
                // Re-evaluate only when the active pair changes.
                const float *a = bankState.exits[0], *z = bankState.exits[1];
                int upper = bankState.bag[0][1] > bankState.bag[1][1] ? 0 : 1;
                int aHigh = fabsf(a[1] - z[1]) > 4 ? a[1] > z[1] : a[2] < z[2];
                // The lower hall leads to the west tower via the subway
                // stairs. Leave the upper floor for the north/east street.
                const float *high=aHigh?a:z,*low=aHigh?z:a;
                if(high[1]>220 && high[0]<-40 && low[1]>120 && low[1]<150)
                    aHigh=!aHigh;
                goal = (j->load == upper) == aHigh ? a : z;
            }
            goal = heist_assign(j, p, heist_exit(goal), t);
            act = BANK_ESCAPE;
        } else if (j->haul) {
            b->why = "waiting for extraction";
            b->fwd = b->strafe = 0;
            combat_tick(i, b, life, team);
            return 2;
        } else {
            int available[2] = {0};
            for (int a = 0; a < 2; a++)
                available[a] = bankState.bags[a] && !bagRoute[a].runner && !bagRoute[a].human;
            for (int k = 0; k < H->botCount; k++) {
                BankJob *mate = bankJobs + k;
                if (k != i && mate->player == H->bots[k] && mate->team == 2 && t - mate->last < 1500 &&
                    (mate->haul || (mate->action == BANK_PICK && mate->since)))
                    available[mate->load] = 0;
            }
            if (!available[slot])
                slot = 1 - slot;
            if (bankState.nDoors && !(bankState.bags[0] && bankState.bags[1]) &&
                (role < 45 || (!available[slot] && !bankState.exit))) {
                // Reassign a stalled approach, without interrupting the use hold.
                // Prefer another unclaimed vault to stacking guards on a live one.
                if (!j->tryOtherAt)
                    j->tryOtherAt = t + 38000 + role * 180;
                if (t >= j->tryOtherAt && !j->since) {
                    j->doorChoice++;
                    j->tryOtherAt = t + 32000 + role * 180;
                }
                int a = ((b->seed >> 12) + j->doorChoice) % bankState.nDoors;
                // Leave a squad at an active break-in. Nearby criminals defend
                // the timer while a second group works the other vault.
                // Police keep watch over unopened entrances as well.
                if (team == 2 && role >= 40 && !j->since) {
                    float nearest = 1e9f;
                    for (int k = 0; k < bankState.nDoors; k++) {
                        if (bankState.owner[k] != 2)
                            continue;
                        const float *door = bankState.doors[k];
                        float cost = dist2d(p, door) + 3 * fabsf(p[1] - door[1]);
                        if (cost < nearest) {
                            nearest = cost;
                            a = k;
                        }
                    }
                }
                if (!j->since && role < (team == 2 ? 40 : 28) && bankState.owner[a] == team) {
                    for (int k = 1; k < bankState.nDoors; k++) {
                        int other = (a + k) % bankState.nDoors;
                        if (bankState.owner[other] != team) {
                            a = other;
                            break;
                        }
                    }
                }
                if(team==1 && !j->since){
                    float closest=1e9f;
                    for(int k=0;k<bankState.nDoors;k++){
                        if(bankState.owner[k]!=2)continue;
                        const float *door=bankState.doors[k];
                        float cost=dist2d(p,door)+3*fabsf(p[1]-door[1]);
                        if(cost<closest){closest=cost;a=k;}
                    }
                }
                goal = bankState.doors[a];
                act = team == bankState.owner[a] ? BANK_GUARD : team == 2 ? BANK_ARM : BANK_STOP;
            } else if (available[slot] && (!bankState.exit || role < 68 ||
                          (team==2 && dist2d(p,bankState.bag[slot])<18))) {
                goal = bagRoute[slot].dropUntil > t ? bagRoute[slot].pos : bankState.bag[slot];
                act = team == 2 ? BANK_PICK : BANK_GUARD;
                j->load = slot;
            } else if (bankState.exit) {
                unsigned squad = b->seed >> 18;
                goal = bankState.exits[squad % bankState.nExits];
                // Split police between active handoffs, the next possible
                // landing zones and patrols along the approach streets.
                if (team == 1 && role >= 28 && bankState.nReserve && role < 60)
                    goal = bankState.reserve[squad % bankState.nReserve];
                else if (team == 1 && role >= 60 && !strcmp(g_levelKey, "mp_bloodout_Heist0")) {
                    static const float watch[][3] = {{-58, 69, -31}, {-76, 70, -26}, {-46, 69, -12},
                                                     {-20, 68, -40}, {-66, 69, -49}, {-26, 68, -23}};
                    goal = watch[squad % 6];
                } else if (team == 1 && role >= 60 && !strcmp(g_levelKey, "mp_downtown_Heist0")) {
                    static const float watch[][3] = {{-12, 122, -46}, {33, 121, -80}, {12, 122, -25},
                                                     {-65, 110, 0},   {45, 112, -30}, {15, 112, -117}};
                    goal = watch[squad % 6];
                } else if (team == 2) {
                    goal = heist_exit(goal);
                    // Leave the lift lobby to the runner and close escorts.
                    // Cover the street entrances and upper concourse instead.
                    if (goal[1] > 200 && !strcmp(g_levelKey, "mp_downtown_Heist0") && role >= 18 &&
                        p[1] < 190) {
                        static const float posts[][3] = {{-11, 112, -18}, {20, 112, -26}, {30, 112, -39},
                                                         {-9, 122, -48},  {15, 122, -52}, {21, 122, -27}};
                        static const float westPosts[][3]={{-21,116.8f,-70},{-40,115.7f,-74},
                            {-11,122,-71},{-53,116,-76},{-26,116.8f,-65},{-65,118.3f,-79}};
                        goal = goal[0]<-40 ? westPosts[squad%6] : posts[squad % 6];
                    }
                }
                // The roof detail below owns the pad. Ordinary patrols
                // cover approaches instead of piling into the same shaft.
                if(team==1 && goal[1]>200 && !strcmp(g_levelKey,"mp_downtown_Heist0")){
                    static const float outer[][3]={{-61,118,-55},{-38,116,-54},{-25,112,-35},
                                                   {-45,118,-11},{-10,112,-12},{-26,117,-68}};
                    static const float inner[][3]={{37,121,-42},{14,122,-52},{0,122,-55},
                                                   {24,112,-28},{-10,112,-12},{35,122,-54}};
                    goal=goal[0]<-40?outer[squad%6]:inner[squad%6];
                }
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
        if (j->haul && bagRoute[j->load].runner != i + 1)
            j->haul = 0;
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
        } else if (!j->haul && !bankState.rearOpen && !bankState.side && (role >= 34 && role < 44) &&
                   (bankState.bags[0] || bankState.bags[1] || bankState.drill)) {
            // Keep a small team on the secondary interaction as the drill completes.
            static const float approachRear[] = {20.45f, 65.2f, 14.1f};
            goal = breaches[0];
            act = BANK_ARM;
            if (p[2] < 12 || dist2d(p, approachRear) > 2.3f || fabsf(p[1] - 65.25f) > 1.4f) {
                goal = approachRear;
                act = BANK_TRANSIT;
            }
        } else if (j->haul && !bankState.exit) {
            b->why = "waiting for extraction";
            b->fwd = b->strafe = 0;
            combat_tick(i, b, life, team);
            return 2;
        } else if (j->haul && bankState.exit) {
            const float *preferred = j->load && bankState.roof   ? bankState.top
                                     : j->load && bankState.west ? bankState.street
                                                                 : bankState.out;
            heist_assign(j, p, preferred, t);
            // Leave by the east corridor and go around the defended lobby.
            static const float east[3] = {65, 65.45f, -4}, south[3] = {65, 64.2f, 30},
                               north[3] = {72, 64.2f, -53};
            const float *corner = j->escapeDest[2] > 0 ? south : north;
            if ((bankState.side && !bankState.frontOpen) || (bankState.rearOpen && p[2] > 12 && p[0] < 35))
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
                if (bagRoute[a].human || (bagRoute[a].runner && bagRoute[a].runner != i + 1))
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

    int homePickup=0;
    j->retrieving=0;
    if(mode>=2 && team==2 && !j->haul){
        for(int a=0;a<2;a++){
            BagRoute *r=bagRoute+a;
            if(r->dropUntil<=t || r->runner || r->human || !bankState.bags[a])continue;
            if(r->retrieve[0]!=i+1 && r->retrieve[1]!=i+1 && r->retrieve[2]!=i+1)continue;
            if(j->since && (j->action!=BANK_PICK || j->load!=a))continue;
            j->retrieving=1;slot=j->load=a;act=BANK_PICK;goal=r->pos;break;
        }
    }
    if(!j->retrieving && mode>=2 && team==2 && !j->haul){
        for(int a=0;a<2;a++){
            BagRoute *r=bagRoute+a;
            if(!bankState.bags[a] || r->runner || r->human || !r->recovering ||
               (r->home[0]!=i+1 && r->home[1]!=i+1))continue;
            if(j->since && (j->action!=BANK_PICK || j->load!=a))continue;
            // Keep the two return runners on task when air support is
            // overhead. The other teammates still engage vehicles.
            if(mode==3 && !strcmp(g_levelKey,"mp_downtown_Heist0"))j->retrieving=1;
            homePickup=1;slot=j->load=a;act=BANK_PICK;goal=bankState.bag[a];break;
        }
    }
    // Stage police before the first pickup. Once the exits activate,
    // keep the detail at the actual tower even while other cops pursue.
    j->roofGuard=0;
    // Keep a small advance party on each active roof between pickups.
    // A carrier handoff must not strand them halfway up a stairwell.
    if(mode==3 && !strcmp(g_levelKey,"mp_downtown_Heist0") && !j->since &&
       (team==1 || ((act==BANK_GUARD || (act==BANK_PICK && dist2d(p,goal)>45 && role>=68)) &&
                   !j->haul && !j->retrieving && !homePickup))){
        int *detail=team==1?bankState.guards:bankState.advance;
        ULONGLONG *refresh=team==1?&bankState.roofRefresh:&bankState.advanceRefresh;
        if(t>=*refresh){
            *refresh=t+2500;
            int total=0;
            for(int k=0;k<H->botCount;k++)if(H->bots[k] && FIELD(H->bots[k],OFF_PLAYER_TEAM,int)==team)total++;
            const float *active[8];
            int roofs=0;
            for(int m=0;m<bankState.nExits;m++)
                if(bankState.exits[m][1]>200)active[roofs++]=bankState.exits[m];
            int slots=total/4;if(slots>6)slots=6;
            // Scout while teammates guard the drill. Keep the pickup
            // team at the vault until the server reveals the active pair.
            if(team==2 && !bankState.exit && slots>4)slots=4;
            if(bankState.exit && slots>3*roofs)slots=3*roofs;
            for(int h=0;h<6;h++){
                int pick=-1;float best=1e9f;
                for(int k=0;h<slots && k<H->botCount;k++){
                    Bot *o=g_bot+k;
                    if(!o->alive || o->inVehicle || !o->player || o->player!=H->bots[k] ||
                       FIELD(o->player,OFF_PLAYER_TEAM,int)!=team || bankJobs[k].since)continue;
                    if(team==2 && (bankJobs[k].haul || bankJobs[k].retrieving ||
                        bankJobs[k].action!=BANK_GUARD || bankJobs[k].escortOf))continue;
                    int used=0;
                    for(int m=0;m<h;m++)if(detail[m]==k+1)used=1;
                    if(used)continue;
                    const float *q=player_pos(o->player);
                    if(!q)continue;
                    float aim[]={h%2?8.f:-84.f,122,h%2?-25.f:-86.f};
                    if(roofs)memcpy(aim,active[h%roofs],12);
                    int upstairs=q[1]>210;
                    int sameTower=(q[0]<-40)==(aim[0]<-40);
                    float cost=dist2d(q,aim)-(detail[h]==k+1?60:0);
                    if(upstairs)cost+=sameTower?-150.f:180.f;
                    if(cost<best){best=cost;pick=k;}
                }
                detail[h]=pick+1;
            }
        }
        int rank=0;
        while(rank<6 && detail[rank]!=i+1)rank++;
        if(rank<6){
            static const float towers[][3]={{-83.2f,239.8f,-84.6f},{-.5f,263.8f,-29.7f}};
            const float *roof=bankState.exit?NULL:towers[rank%2];
            int n=0;
            for(int k=0;k<bankState.nExits;k++)
                if(bankState.exits[k][1]>200)n++;
            if(n){
                int wanted=rank%n;
                for(int k=0;k<bankState.nExits;k++)
                    if(bankState.exits[k][1]>200 && wanted--==0){roof=bankState.exits[k];break;}
            }
            if(roof){
                j->roofGuard=1;goal=roof;act=BANK_GUARD;
            }
        }
    }
    // Coastal's lower vault sits under the upper deck. Take the south
    // switchback, which has connected steps in both directions.
    if (mode == 3 && !strcmp(g_levelKey, "xp2_coastal_Heist0") &&
        (act == BANK_ARM || act == BANK_STOP || act == BANK_PICK || act == BANK_GUARD) && goal[1] < 132 &&
        fabsf(goal[0] - 302.3f) < 4 && fabsf(goal[2] - 466.6f) < 4 && p[1] > 131.4f) {
        static const float ramp[][3] = {
            {315.3f, 135.7f, 492.2f}, {320.8f, 135, 498.2f}, {319.3f, 132.8f, 500.2f}, {312, 130.3f, 499.5f}};
        if (p[1] > 134.6f && p[2] < 490.7f)
            goal = ramp[0];
        else if (p[1] > 134.6f && p[2] < 497.4f)
            goal = ramp[1];
        else if (p[1] > 133.6f)
            goal = ramp[2];
        else
            goal = ramp[3];
        act = BANK_TRANSIT;
    }
    // The Block has a solid partition directly east of the breach.
    // Approach its two flanks before converging at the interaction point.
    if (mode == 3 && !strcmp(g_levelKey, "mp_bloodout_Heist0")) {
        static const float postsBlock[][3] = {{14, 67, -32},  {-20, 68, -45}, {10, 67, -9},
                                              {-40, 69, -21}, {-12, 67, -4},  {20, 67, -55}};
        // Keep a response squad at the breach. Once it is armed send
        // reinforcements, while the other squads still cover the escape lanes.
        if (team == 1 && !bankState.exit &&
            ((act == BANK_GUARD && role >= 20) || (act == BANK_STOP && role >= 40))) {
            goal = postsBlock[(b->seed >> 14) % 6];
            act = BANK_GUARD;
        }
        if (team == 2 && act == BANK_GUARD && bankState.drill == 2 && !bankState.exit && role >= 48) {
            static const float cover[][3] = {{35.7f, 67, -34}, {40, 67, -37}, {32, 67, -26}, {32, 67, -40}};
            goal = cover[(b->seed >> 18) % 4];
        }
        if (team == 2 && (act == BANK_ARM || (act == BANK_PICK && goal == bankState.bag[slot]))) {
            static const float flank[][3] = {{56, 66.9f, -18}, {56, 66.9f, -52}};
            static const float north[] = {39.5f, 67, -40.5f}, northDoor[] = {39.5f, 67, -37};
            static const float south[] = {36, 67, -19.5f}, southDoor[] = {31.3f, 67, -19.5f};
            static const float aisle[] = {32.4f, 67, -27.5f}, corner[] = {35.6f, 67, -27.4f},
                               insideTurn[] = {35.8f, 67, -34};
            const float *via = NULL;
            if (p[0] > 58)
                via = flank[role < 48 ? 0 : 1];
            else if (p[2] < -49.6f && p[0] > 34) {
                static const float gap[] = {43.3f, 67, -51.6f}, past[] = {43.3f, 67, -47};
                via = fabsf(p[0] - 43.3f) > .48f || p[2] < -53 ? gap : past;
            } else if (p[2] < -38.1f && p[0] > 33.7f)
                via = fabsf(p[0] - 39.5f) > 1.4f || p[2] < -42 ? north : northDoor;
            else if (p[2] < -35 && p[0] > 37 && p[0] < 41.5f) {
                static const float turn[] = {41.2f, 67, -36.9f}, past[] = {41.2f, 67, -33.6f};
                via = p[0] < 40.65f ? turn : past;
            } else if (p[2] > -26 && p[0] > 33.7f)
                via = p[0] > 37 || fabsf(p[2] + 19.5f) > 1.9f ? south : southDoor;
            else if (p[0] < 33.7f && p[2] > -26.9f)
                via = aisle;
            else if (p[0] < 34.7f && p[2] > -30)
                via = corner;
            else if (p[0] < 37 && p[2] > -32)
                via = insideTurn;
            if (via) {
                goal = via;
                act = BANK_TRANSIT;
            }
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
    if (!homePickup && !j->retrieving && mode == 2 && team == 2 && !j->haul && bankState.west && bankState.exit && role >= 44 && role < 88 &&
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
    if (!homePickup && !j->roofGuard && !j->retrieving && !j->haul && ((mode == 1 && role >= 55 && role < 78) ||
                     (mode >= 2 && team == 2 &&
                      (partner || act == BANK_GUARD || (act == BANK_PICK && !j->since && dist2d(p, goal) > 10))))) {
        float best = 100;
        for (int k = 0; k < H->botCount; k++) {
            BankJob *lead = bankJobs + k;
            if ((mode >= 2 && (!heist_live(k) || lead->load < 0 || lead->load >= 2 || bagRoute[lead->load].runner != k + 1)) || !lead->haul ||
                lead->team != team || t - lead->last > 1200 || !lead->player || lead->player != H->bots[k] ||
                lead->life != bot_soldier(lead->player))
                continue;
            const float *q = player_pos(lead->player);
            if (!q)
                continue;
            float gap = dist2d(p, q);
            // Keep the assigned pair through a tower ride. A player
            // directly underneath another tower is never a close escort.
            int tower = mode==3 && lead->exitSince && lead->escapeDest[1]>200 &&
                        !strcmp(g_levelKey,"mp_downtown_Heist0");
            int riding = tower && partner==k+1 && q[1]>210 && p[1]<195 &&
                         dist2d(p,lead->escapeDest)<32 && dist2d(q,lead->escapeDest)<33;
            if (!riding && (gap > (partner == k+1 ? (tower?52:38) : (tower?33:32)) ||
                fabsf(p[1]-q[1]) > (partner==k+1 ? (tower?8.f:7.f) : 2.5f)))
                continue;
            if (mode == 2 && ((p[0] > 11 && p[0] < 34 && p[2] > -.8f && p[2] < 12) ||
                              (q[0] > 11 && q[0] < 34 && q[2] > -.8f && q[2] < 12)))
                continue;
            int assigned = 0;
            for (int a = 0; a < H->botCount; a++) {
                BankJob *mate = bankJobs + a;
                if (mate->escortOf == k + 1 && mate->player && mate->player == H->bots[a] && mate->life &&
                    mate->life == bot_soldier(mate->player) && t - mate->last < 1200)
                    assigned++;
            }
            float cost = gap + assigned * 8 - (partner == k + 1 ? 15 : 0);
            if ((partner == k + 1 || assigned < 2) && cost < best) {
                best = cost;
                j->escortOf = k + 1;
                goal = q;
                act = BANK_ESCORT;
            }
        }
    }
    if (mode >= 2 && j->escortOf && j->escortOf != partner)
        H->log("heist escort: %s follows %s", (char *)j->player + OFF_PLAYER_NAME,
               (char *)bankJobs[j->escortOf - 1].player + OFF_PLAYER_NAME);
    // Rank cops by distance on each level. Leave the others on their existing posts.
    void *previous=b->pursuitTarget;
    b->pursuitTarget=NULL;
    if(mode>=2 && team==1 && bankState.exit && !j->roofGuard && !j->since && act==BANK_GUARD){
        float best=115;
        for(int a=0;a<2;a++){
            BagRoute *r=bagRoute+a;
            if(!bankState.bags[a])continue;
            int k=r->runner-1;
            void *carrier=heist_live(k) && bankJobs[k].haul && bankJobs[k].load==a ? bankJobs[k].player : NULL;
            if(!carrier && r->human){
                for(int h=0;h<g_playerCount;h++)
                    if(g_players[h]==r->human && bot_soldier(g_players[h])==r->humanLife){carrier=g_players[h];break;}
            }
            if(!carrier && r->dropUntil<=t)continue;
            const float *q=carrier?player_pos(carrier):r->pos;
            if(!q)continue;
            float my=dist2d(p,q)+fabsf(p[1]-q[1])*4-(carrier && previous==carrier?12:0);
            if(my>=best || (!carrier && my>42))continue;
            int closer=0;
            for(int h=0;h<H->botCount;h++){
                Bot *o=g_bot+h;
                if(h==i || !o->alive || o->inVehicle || !o->player || o->player!=H->bots[h] ||
                   bankJobs[h].team!=1 || bankJobs[h].since || bankJobs[h].action==BANK_STOP ||
                   t-bankJobs[h].last>2000)continue;
                float cost=dist2d(o->lastPos,q)+4*fabsf(o->lastPos[1]-q[1])-
                           (carrier && o->pursuitTarget==carrier?12:0);
                if(cost<my || (cost==my && h<i))closer++;
            }
            if(closer>=(carrier?4:2))continue;
            best=my;goal=q;act=BANK_CHASE;b->pursuitTarget=carrier;
        }
        if(act==BANK_CHASE){
            b->pursuitUntil=t+1200;
            if(previous!=b->pursuitTarget && b->pursuitTarget)
                H->log("heist pursuit: %s chases %s at %.0f m",(char*)b->player+OFF_PLAYER_NAME,
                      (char*)b->pursuitTarget+OFF_PLAYER_NAME,dist2d(p,goal));
        }
    }
    // Keep the close escort slots. Send a separate fireteam to secure each live handoff.
    int former=j->clearFor;
    j->clearFor=0;
    if(!homePickup && !j->roofGuard && !j->retrieving && mode>=2 && team==2 && bankState.exit && !j->haul && !j->escortOf && !j->since &&
       (act==BANK_GUARD || (act==BANK_PICK && dist2d(p,goal)>35 && role>=50))){
        float best=1e9f;
        for(int a=0;a<2;a++){
            int k=bagRoute[a].runner-1;
            if(!heist_live(k))continue;
            BankJob *lead=bankJobs+k;
            if(!lead->haul || lead->load!=a || !lead->exitSince || t-lead->last>2500)continue;
            int count=0;
            for(int h=0;h<H->botCount;h++){
                BankJob *mate=bankJobs+h;
                if(h!=i && mate->clearFor==k+1 && t-mate->last<2000 && heist_live(h))count++;
            }
            if(count>=(mode==3 && lead->escapeDest[1]>200 && !strcmp(g_levelKey,"mp_downtown_Heist0")?2:4))continue;
            float cost=dist2d(p,lead->escapeDest)+count*80-(former==k+1?300:0);
            if(cost<best){best=cost;j->clearFor=k+1;}
        }
        if(j->clearFor){
            BankJob *lead=bankJobs+j->clearFor-1;
            goal=mode==2?bankState.out:lead->escapeDest;
            act=BANK_GUARD;
            if(former!=j->clearFor)
                H->log("heist clear: %s secures %.1f %.1f %.1f for %s",
                   (char*)j->player+OFF_PLAYER_NAME,lead->escapeDest[0],lead->escapeDest[1],
                   lead->escapeDest[2],(char*)lead->player+OFF_PLAYER_NAME);
        }
    }
    // The vault is a separate island when the mesh is built with the door closed.
    static const float front[3] = {32.3f, 65.45f, -3.3f}, rear[3] = {20.45f, 65.25f, 15.1f},
                       rearInside[3] = {20.45f, 65.45f, 8.6f};
    int rearRoute = bankState.side;
    if (mode == 2 && bankState.rearOpen) {
        rearRoute =
            !bankState.frontOpen || (act == BANK_ESCAPE ? (j->escapeDest[2] > 0) : (p[2] > 7 && p[0] < 38));
    }
    // Repeated searches from the rear lot can exhaust the same nav island.
    // Use the open front breach while that route is unavailable.
    if(mode==2 && bankState.frontOpen && rearRoute){
        if(b->noRouteSince && t-b->noRouteSince>3500 &&
           dist2d(b->target,rear)<2.5f &&
           !foot_connector(p,rear)){
            j->rearRetryAfter=t+20000;
            b->npts=b->wp=0;b->planAt=0;nav_cancel_path(i);
        }
        if(t<j->rearRetryAfter)rearRoute=0;
    }
    const float *entrance = rearRoute ? rear : front;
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
        if (!rearRoute && t - j->blocked > 3500 && (t - j->blocked) % 4000 < 1400 && p[2] < 2 &&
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
    if (rearRoute && mode == 2 && bankState.rearOpen && fabsf(p[0] - 20.45f) < 1.15f &&
        fabsf(p[2] - 12.35f) < 1.5f && fabsf(p[1] - 65.45f) < .85f && (crossing || act == BANK_PICK)) {
        b->why = "crossing rear vault opening";
        // Keep the same direction over the lip, even after crossing the
        // inside/outside boundary. Never turn a pickup back out of the room.
        const float *across = inVault ? rearInside : rear;
        steer_towards(b, life, across);
        b->buttons |= BTN_SPRINT;
        if ((t / 350) % 3 == 0) {
            b->buttons |= BTN_JUMP;
            b->action = PP_ACT_JUMP;
        }
        return 2;
    }
    // The pre-breach grid can link the destructible rear wall to the
    // inner aisle. Go round the building to reach the drilled opening.
    if (crossing && inVault && !inside && !rearRoute && p[2] > 3 && p[0] < 34 && p[0] > -15) {
        static const float westHall[3] = {-10.9f, 65.4f, 12.9f}, westTurn[3] = {-9, 65.4f, -.1f};
        static const float eastHall[3] = {41.5f, 65.45f, -4.2f};
        goal = p[0] > 26 ? eastHall : p[2] > 14 ? westHall : westTurn;
    }
    if (mode == 2 && team == 2 && bankState.rearOpen && act == BANK_GUARD && fabsf(p[0] - 20.45f) < 2.0f &&
        p[2] > 9 && p[2] < 15 && fabsf(p[1] - 65.45f) < 1.2f) {
        float aside[] = {p[0] < 20.45f ? 17.8f : 23.1f, p[1], inside ? 9.5f : 15.2f};
        if (door_walk(p, aside)) {
            b->why = "clearing rear vault opening";
            steer_towards(b, life, aside);
            return 2;
        }
    }
    if (mode == 2 && team == 2 && inside && act == BANK_GUARD) {
        goal = bankState.frontOpen ? front : entrance;
        if (bankState.frontOpen)
            rearRoute = 0;
        crossing = 1;
    }
    if (crossing && inside && rearRoute && (p[2] < 5 || fabsf(p[0] - 20.45f) > 4))
        goal = rearInside;
    if (crossing && inside && !rearRoute && (p[2] > 5.7f || p[0] < 28))
        goal = p[0] < 20 ? middle : lane;

    if (inVault && !inside && !crossing && dist2d(p, entrance) < 4) {
        goal = rearRoute ? rearInside : lane;
        crossing = 1;
    }
    if (mode == 2 && !rearRoute && inside && act == BANK_PICK && goal == bankState.bag[0] && p[0] > 23) {
        goal = middle;
        crossing = 1;
    }
    // Split the first two carriers between live exits instead of both
    // crossing the map again when the first helicopter leaves.
    const float *exitGoal =
        mode == 3 && bankState.exit && (act == BANK_ESCAPE || act == BANK_GUARD) ? goal : bankState.out;
    if (mode == 2 && act == BANK_ESCAPE)
        exitGoal = j->escapeDest;
    if (mode == 2 && bankState.roof && act == BANK_GUARD && slot == 1)
        exitGoal = bankState.top;
    // A small advance party checks the garage during the drill. Reassign
    // them immediately if the server activates only the two street exits.
    static const float lookout[3] = {17.4f, 79.7f, -82.9f};
    if(mode==2 && j->clearFor && goal==bankState.out)
        exitGoal=bankJobs[j->clearFor-1].escapeDest;
    int scout = !homePickup && !j->retrieving && !j->clearFor && act != BANK_ESCORT && mode == 2 && team == 2 && !j->haul && role >= 88 &&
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
    // Growhouse: the lower corridor runs underneath the street. Use the
    // east steps and follow the south ramp west until reaching street height.
    // Return from the package room to the foot of the breached stairs.
    // The rear warehouse door leads into a different stairwell.
    static const float foot[] = {42.4f, 57.3f, 198.5f};
    if (mode == 3 && act == BANK_ESCAPE && !strcmp(g_levelKey, "mp_growhouse_Heist0") && p[1] < 58.3f &&
        p[0] > 36 && p[0] < 74 && p[2] > 201 && p[2] < 232) {
        goal = foot;
        act = BANK_TRANSIT;
    }
    // The parallel stair opposite the vault ends at a separate landing.
    // Climb back to street level before approaching the correct entrance.
    if (mode == 3 && team == 2 && !j->haul && !j->since && !strcmp(g_levelKey, "mp_growhouse_Heist0") &&
        goal[1] < 61 && p[0] > 66 && p[0] < 78 && p[2] > 199.9f && p[2] < 203.45f && p[1] > 59 &&
        p[1] < 63.7f && !b->enemy) {
        static const float back[][3] = {
            {74.6f, 59.2f, 201.7f}, {72.4f, 60.f, 201.7f}, {69.4f, 62.f, 201.7f}, {66.f, 64.f, 201.7f}};
        for (int a = 3; a >= 0; a--)
            if (back[a][0] < p[0] - .35f && heist_lane(p, back[a])) {
                b->why = "returning to street";
                steer_towards(b, life, back[a]);
                b->buttons |= BTN_SPRINT;
                return 2;
            }
    }
    // Growhouse has one shared stair into the vault. Limit incoming traffic
    // before the first step. Once a runner enters, keep its place until it
    // clears the landing. Teammates outside cover the street and both flanks.
    if (mode == 3 && team == 2 && !j->since && !j->haul && !j->escortOf &&
        !strcmp(g_levelKey, "mp_growhouse_Heist0") && goal[1] < 61 && p[1] > 63.45f &&
        (act == BANK_ARM || act == BANK_GUARD || act == BANK_PICK)) {
        static const float entry[] = {69.4f, 64.f, 205.f};
        static const float posts[][3] = {{43, 64.1f, 194}, {54, 64.1f, 187}, {78, 64.1f, 190},
                                         {88, 64.1f, 196}, {99, 64.1f, 212}, {45, 64.1f, 217},
                                         {60, 64.1f, 227}, {81, 64.1f, 231}};
        int ahead = 0;
        float my = dist2d(p, entry);
        for (int k = 0; k < H->botCount; k++) {
            Bot *o = g_bot + k;
            if (k == i || !o->alive || o->inVehicle || !o->player || H->bots[k] != o->player ||
                FIELD(o->player, OFF_PLAYER_TEAM, int) != team)
                continue;
            const float *a = o->lastPos;
            if (a[1] > 58.7f && a[1] <= 63.45f && a[0] > 55 && a[0] < 69 && a[2] > 203.5f && a[2] < 208)
                ahead++;
            else if (a[1] > 63.45f && a[1] < 65.6f) {
                float d = dist2d(a, entry);
                if ((bankJobs[k].action == BANK_PICK || bankJobs[k].action == BANK_ARM ||
                     (bankJobs[k].action == BANK_TRANSIT && dist2d(bankJobs[k].point, entry) < 1)) &&
                    (d < my || (d == my && k < i)))
                    ahead++;
            }
        }
        if (ahead >= 6 && my > 2.5f) {
            goal = posts[(i / 2 + (b->seed >> 16)) % 8];
            act = BANK_GUARD;
        } else if (my > 1.6f && my < 46 && fabsf(p[1] - entry[1]) < .9f && (!b->enemy || my < 12) &&
                   foot_connector(p, entry)) {
            // Guide the front of the queue to the head of the stairs,
            // away from the patch of street directly above the vault.
            b->why = "approaching vault stairs";
            steer_towards(b, life, entry);
            b->buttons |= BTN_SPRINT;
            return 2;
        } else if (my > 1.6f && !(p[2] > 203.55f && p[2] < 206.45f && p[0] < 69.5f && p[0] > 66)) {
            goal = entry;
            act = BANK_TRANSIT;
        }
    }
    // Reserve the exact use point for nearby operators. Never offset a
    // carrier, an ongoing hold, or a portal/garage waypoint.
    if (j->since && !j->haul && supportSlots[i].life == life)
        supportSlots[i].used = t;
    if (!j->haul && !j->since && !garage && !crossing &&
        (act == BANK_GUARD || act == BANK_ARM || act == BANK_STOP || act == BANK_PICK || act == BANK_TAKE)) {
        // Extraction cover must stay on the handoff floor. Negative limit disables outer posts.
        int cap = (j->clearFor || j->roofGuard) ? -1 : act == BANK_GUARD ? 0 : act == BANK_TAKE ? 4 : act == BANK_PICK ? 2 : 3;
        const float *cover = j->retrieving && act==BANK_PICK && dist2d(p,goal)>7 ?
            goal : support_position(i, team, p, goal, cap, t);
        if (cover != goal) {
            goal = cover;
            act = BANK_GUARD;
        }
    }
    if (act==BANK_PICK && j->action==BANK_PICK && !j->since && dist2d(p,goal)<48 &&
        (b->route>=0 || b->lroute>=0) && b->npts && dist2d(b->planTo,goal)<4){
        b->npts=b->wp=0;b->route=b->lroute=-1;b->planAt=0;
        nav_cancel_path(i);
    }
    if (j->action != act || dist2d(goal, j->point) > 4 || fabsf(goal[1] - j->point[1]) > 2) {
        j->localAt = j->approachSince = 0;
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
    else if (t - j->atExit > 18000 && j->scoredPickup) {
        // Keep a score-backed owner until delivery, death or a round reset.
        // A stale handoff should trigger another approach, not a fake drop.
        j->atExit = t;
        j->since = 0;
        j->localAt = 0;
        j->count = 0;
        b->buttons |= BTN_USE_RELEASE;
        return 2;
    } else if (t - j->atExit > 18000) {
        H->log("bank retry: %s no delivery for table %d", (char *)b->player + OFF_PLAYER_NAME, j->load);
        bagRoute[j->load] = (BagRoute){0};
        bagRoute[j->load].recovering=1;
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
    if(j->roofGuard)b->why=team==1?"defending rooftop extraction":"clearing rooftop extraction";
    if(homePickup && act==BANK_PICK)b->why="checking returned package";
    if(j->clearFor)b->why="clearing extraction";
    if(act==BANK_CHASE && !b->pursuitTarget)b->why="securing dropped package";
    b->targetFlag = -1;
    b->objRoute = 1;
    memcpy(b->target, goal, 12);
    // Hold an actual position on the pad. Generic unstick manoeuvres
    // at a completed waypoint can take the defender back over the edge.
    if(j->roofGuard && close && d<6 && p[1]>220 && !strcmp(g_levelKey,"mp_downtown_Heist0")){
        b->fwd=b->strafe=0;b->progressAt=b->idleAt=t;
        b->turn=.18f;
        combat_tick(i,b,life,team);
        return 2;
    }
    if(mode==3 && !strcmp(g_levelKey,"mp_downtown_Heist0") && j->escortOf && p[1]<195){
        BankJob *lead=bankJobs+j->escortOf-1;
        if(lead->haul && lead->exitSince && lead->escapeDest[1]>200 &&
           ((lead->escapeDest[0]<-40 && p[0]<13 && p[0]>-63 && p[2]<-50 && p[2]>-82 && p[1]>114) ||
            (dist2d(p,lead->escapeDest)<32 && (goal[1]>210 || dist2d(goal,lead->escapeDest)<13)))){
            if(tower_lobby(i,b,life,p,lead->escapeDest,t))return 2;
            return 1;
        }
    }
    if(mode==3 && goal[1]>200 && !strcmp(g_levelKey,"mp_downtown_Heist0") &&
       (j->roofGuard || j->haul || j->clearFor || j->retrieving || act==BANK_CHASE || act==BANK_ESCORT) &&
       tower_lobby(i,b,life,p,goal,t))return 2;
    if (mode == 3 && !j->since && (j->haul || !b->enemy) &&
        (bankState.bags[0] || bankState.bags[1] || act == BANK_ARM) && heist_pass(b, life, p, goal, act, t)) {
        if (strcmp(g_levelKey, "mp_growhouse_Heist0") && !j->haul && !b->enemy && !(b->buttons & BTN_INTERACT))
            crowd_step(i, b, life, team, p, goal, 0, t);
        return 2;
    }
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
            if (act == BANK_GUARD)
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
    if (mode==3 && act==BANK_ESCORT && !b->enemy && d>6 &&
        !strcmp(g_levelKey,"mp_downtown_Heist0"))b->buttons|=BTN_SPRINT;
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
    if(act==BANK_CHASE){
        if(close && d<3.5f && foot_connector(p,goal)){
            b->fwd=b->strafe=0;
            combat_tick(i,b,life,team);
            return 2;
        }
        if(!b->enemy && d>9)b->buttons|=BTN_SPRINT;
        return 1;
    }
    if (act == BANK_GUARD || act == BANK_ESCORT) {
        if (close && d < (act == BANK_GUARD ? 1.65f : 3.f) && !b->enemy && foot_connector(p, goal)) {
            if (crowd_step(i, b, life, team, p, goal, 1, t))
                return 2;
            b->fwd = b->strafe = 0;
            b->progressAt = b->idleAt = t;
            b->turn = .18f;
            combat_tick(i, b, life, team);
            return 2;
        }
        return 1;
    }
    if (act == BANK_TRANSIT) {
        if (goal == foot && dist2d(p, foot) < 8 && heist_lane(p, foot)) {
            steer_towards(b, life, foot);
            b->buttons |= BTN_SPRINT;
            return 2;
        }
        if (mode == 3 && d < 8 && mapped_door_tick(b, life, p, goal, t))
            return 2;
        if (dist2d(p, goal) < 10 && bank_approach(j, b, life, p, goal, t)) {
            if (mode == 3 && d < 4.5f && !b->enemy) {
                b->buttons |= BTN_SPRINT;
                return 2;
            }
            combat_tick(i, b, life, team);
            return 2;
        }
        return 1;
    }
    int pileZone = mode == 1 && goal == pile && close &&
                   (bankLayout ? p[0] > 17.72f && p[0] < 22.22f && p[2] > -10.52f && p[2] < -7.48f : d < 1.45f);
    // Cemetery's upper objective is in shallow water. The shore search
    // otherwise steers away from the prompt as soon as the bot steps in.
    int fountain = mode == 3 && !strcmp(g_levelKey, "xp4_cemetery_Heist0") &&
                   (act == BANK_ARM || act == BANK_STOP || act == BANK_PICK) && goal[2] > 104 &&
                   goal[2] < 112 && fabsf(goal[0] - 574) < 2 && p[1] > 63.4f && p[1] < 65.7f && d < 9;
    if (fountain) {
        close = 1;
        // Pass the side pillars before turning toward the marker.
        float flat[] = {goal[0], p[1], goal[2] - (act == BANK_PICK ? 0 : .85f)};
        float dx = p[0] - goal[0];
        if (p[2] > 109.6f) {
            flat[0] = goal[0] + (dx < 0 ? -4.4f : 4.4f);
            flat[2] = fabsf(dx) < 3.9f ? 112.6f : 107.25f;
        } else if (fabsf(dx) > 1.1f)
            flat[2] = 107.35f;
        if (!j->since && dist2d(p, flat) > .42f) {
            if (!j->approachSince)
                j->approachSince = t;
            // The floor probe hits the water surface. Check the path at
            // chest height here, and allow a fresh approach after a detour.
            float eye[] = {p[0], p[1] + 1, p[2]}, end[] = {flat[0], eye[1], flat[2]}, hit[3];
            if (t - j->approachSince > 8500)
                j->approachSince = t;
            if (t - j->approachSince < 7000 && !ray_cast(eye, end, hit, NULL)) {
                b->poolSince = 0;
                steer_towards(b, life, flat);
                b->buttons |= BTN_SPRINT;
                if (d > 1.8f && (t - j->approachSince) % 1800 < 280 && fabsf(b->turn) < .5f) {
                    b->action = PP_ACT_JUMP;
                    b->buttons |= BTN_JUMP;
                }
                if (d > 3)
                    combat_tick(i, b, life, team);
                return 2;
            }
        }
    }
    // Approach the exposed face after a failed Downtown locker hold.
    int lowerLocker=mode==3 && act==BANK_PICK && fabsf(goal[0]-78.9f)<.9f &&
                    fabsf(goal[2]-16.5f)<.9f && fabsf(goal[1]-110.5f)<1.2f;
    // Keep the corner across ticks even when rounding it increases range.
    if(mode==3 && act==BANK_PICK && close && !j->since && d<4 &&
       !strcmp(g_levelKey,"mp_downtown_Heist0") && (lowerLocker || (fabsf(goal[0]-52.2f)<.8f &&
       fabsf(goal[2]-7.2f)<.8f && fabsf(goal[1]-119.4f)<1.2f))){
        if(!j->lockerStep && (lowerLocker || p[0]>52.5f) && j->approachSince && t-j->approachSince>1600 &&
           t>j->lockerUntil){
            j->lockerStep=1;j->lockerUntil=t+3400;
        }
        static const float corner[][3]={{54,119.5f,5},{50.9f,119.5f,5},{50.9f,119.5f,7.2f}};
        float lower[][3]={{80.8f,110.8f,p[2]<16.5f?14.9f:18.2f},{80.7f,110.8f,16.1f},{80.1f,110.8f,16.1f}};
        while(j->lockerStep && j->lockerStep<=3 && t<j->lockerUntil){
            const float *point=lowerLocker?lower[j->lockerStep-1]:corner[j->lockerStep-1];
            if(dist2d(p,point)<.52f){j->lockerStep++;continue;}
            steer_towards(b,life,point);
            b->why="rounding package locker";
            return 2;
        }
        if(j->lockerStep){j->lockerStep=0;j->lockerUntil=t+3000;}
    }else j->lockerStep=0;
    if (mode == 3 && close && !j->since && d < 2.6f &&
        (act == BANK_ARM || act == BANK_STOP || act == BANK_PICK)) {
        // Close in plan view can still be on the wrong side of the wall.
        // Try the local corridor before committing to a stationary use hold.
        if (!j->approachSince)
            j->approachSince = t;
        float eye[] = {p[0], p[1] + 1.2f, p[2]}, target[] = {goal[0], goal[1] + 1, goal[2]}, hit[3];
        if (d > .65f && ray_cast(eye, target, hit, NULL) && dist2d(hit, target) > .45f &&
            bank_approach(j, b, life, p, goal, t))
            return 2;
        // Give a nearby dropped bag a short approach, then start the use
        // timer even if another teammate prevents that last half-step.
        if (act == BANK_PICK && d > 1.38f && (d > 1.95f || t - j->approachSince < 900)) {
            steer_towards(b, life, goal);
            b->buttons |= BTN_BAG_INPUT | BTN_BAG_USE | BTN_INTERACT;
            return 2;
        }
    } else if (!j->since && !fountain)
        j->approachSince = 0;
    if (!pileZone &&
        (!close || d > (act == BANK_TAKE                      ? 1.15f
                        : act == BANK_STORE                   ? 1.1f
                        : act == BANK_ARM || act == BANK_STOP ? (j->since && mode == 3 ? 2.15f : 1.8f)
                        : act == BANK_PICK                    ? (j->since ? 2.8f : 1.95f)
                        : mode == 3 && act == BANK_ESCAPE && goal == exitGoal ? 2.55f
                                                                              : 1.85f))) {
        j->since = 0;
        if (((mode == 3 && act == BANK_ARM) || act == BANK_PICK || act == BANK_STORE || act == BANK_ESCAPE ||
             (act == BANK_TAKE && (!bankLayout || goal != pile))) &&
            bank_approach(j, b, life, p, goal, t)) {
            if (mode == 3 && act == BANK_ARM && d > 3)
                combat_tick(i, b, life, team);
            return 2;
        }
        return 1;
    }
    if (mode == 1 && bankLayout && goal == pile && !pileZone) {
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
    if (mode == 3 && act == BANK_ESCAPE && goal == exitGoal && d > 1.45f) {
        // Stay on interact while stepping into a crowded handoff.
        b->fwd = fabsf(b->turn) < .5f ? .65f : 0;
        if (dt > 650)
            b->strafe = ((b->seed >> 9) & 1) ? .35f : -.35f;
    }
    if ((mode == 2 && act == BANK_ARM && goal == breaches[0]) ||
        (mode == 3 && (act == BANK_ARM || act == BANK_STOP))) {
        float aimY = mode == 2 ? 66.6f : fmaxf(p[1] + .12f, goal[1] + 1);
        if (fountain)
            aimY = p[1] + .72f;
        if (mode == 3 && !fountain && d > (p[1] > goal[1] + .65f ? .46f : 1.16f) && dt < 1100 &&
            fabsf(b->turn) < .45f)
            b->fwd = .5f;
        float pitch = view_elevation(life);
        if (isfinite(pitch))
            b->pitch = fmaxf(-1, fminf(1, g_pvUp * (atan2f(aimY - p[1] - 1.55f, fmaxf(.35f, d)) - pitch) * 3));
        if (dt < 250)
            b->buttons |= BTN_USE_RELEASE;
        else {
            b->buttons &= ~BTN_USE_RELEASE;
            b->buttons |= BTN_INTERACT;
        }
    } else if (act == BANK_PICK) {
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
    if (dt > (act == BANK_TAKE                ? 3650
              : act == BANK_STORE             ? 2000
              : act == BANK_ARM               ? 11900
              : act == BANK_STOP              ? 6500
              : act == BANK_PICK && mode == 3 ? 1550
                                              : 1050)) {
        if (fountain)
            j->approachSince = 0;
        if (act == BANK_PICK && (!homePickup || t>=bagRoute[slot].dropUntil) && bankState.exit && (!j->sample || t - j->sample > 3000) && d < 2.f)
            heist_claim(i, slot, t, 0);
        if (act == BANK_TAKE) {
            j->haul = 1;
            j->load = slot;
            j->leg = 0;
            j->until = t + 180000;
            H->log("bank run: T%d %s leaving %s", team, (char *)b->player + OFF_PLAYER_NAME,
                   goal == pile ? "pile" : "raid");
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
