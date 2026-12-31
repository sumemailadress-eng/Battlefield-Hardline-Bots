// Thugbot objectives (included by brain.inc after combat.inc): where each bot goes when it is not fighting.
//
//   Flags (Conquest, Turf War - any mode with takeable ServerCapturePointEntity flags):
//     defenders (DefendShare of each team, a fixed set of bots) hold the owned flag under the most threat (enemies
//     within 45 m), patrolling inside it; with nothing owned they attack like everyone else.
//     attackers go for flags their team doesn't own: nearest first, spread over the flags (a flag that already has its
//     share of the team's attackers costs more), neutral flags preferred, lightly guarded ones preferred. They stay in
//     the capture area until it turns, then pick again. A bot keeps its flag unless another is clearly better (40 m),
//     so they don't dither between two.
//     team owns every flag: patrol a random one (changes every 30 s per bot).
//   No flags (Team Deathmatch, or modes whose objectives aren't mapped yet - Heist, Blood Money, Hotwire, Crosshair,
//   Rescue): hunt - the nearest live enemy (humans too), spread by a per-bot jitter; with none alive, the learned
//   death heat (where fights happen).
// Returns 1 when it set b->target (and b->targetFlag: flag index, or -1).

typedef struct FlagInfo { int ok, owner; float pos[3], radius; int enemies[3], friends[3], attackers[3]; } FlagInfo;
// In the capture area: within scale x its radius across and on its floor (earlier prototype)
static int in_area(const float *pos, const FlagInfo *fi, float scale) { return dist2d(pos, fi->pos) < fi->radius * scale && fabsf(pos[1] - fi->pos[1]) < 8; }
static FlagInfo g_fi[MAX_CPS];
static int supply_flag_site(const float *pos)
{
    for (int f = 0; f < g_cpCount && f < MAX_CPS; f++) {
        if (!g_fi[f].ok || !flag_takeable(f) || fabsf(pos[1]-g_fi[f].pos[1]) > 2.7f) continue;
        if (dist2d(pos,g_fi[f].pos) <= g_fi[f].radius + 10) return f;
    }
    return -1;
}
static unsigned g_fiFrame = ~0u;
static int g_flagRole[MAX_BOTS], g_flagVoted[MAX_BOTS], g_eligibleTeam[3];
static unsigned g_defendUntilFlag[MAX_BOTS];
static ULONGLONG g_defendChooseAt[MAX_BOTS];
static void *g_flagGroundCp[MAX_CPS];
static int g_flagRaw[MAX_CPS], g_flagStable[MAX_CPS], g_flagStableSet[MAX_CPS];
static ULONGLONG g_flagRawAt[MAX_CPS];
static float g_flagGroundY[MAX_CPS];
static ULONGLONG groundRound[MAX_CPS];
static const NavGrid *groundGrid[MAX_CPS];

// A point ray can fall through an opening or hit the top of a prop.
// A different storey must have support in at least three directions.
// Keep the centre height if the surrounding floor corroborates it.
static float supported_floor(float center,const float *samples,int n)
{
    int winner=-1,most=0,agree=0;
    for(int a=0;a<n;a++){
        int count=0;
        if(fabsf(samples[a]-center)<=1.25f)agree++;
        for(int b=0;b<n;b++)if(fabsf(samples[a]-samples[b])<.8f)count++;
        if(count>most){winner=a;most=count;}
    }
    if(agree>=3 || most<5 || most*2<=n || most<agree+3 || winner<0)return center;
    float sum=0;
    for(int j=0;j<n;j++)if(fabsf(samples[winner]-samples[j])<.8f)sum+=samples[j];
    return sum/most;
}

static float survey_floor(const float *pos,float center,float rayHeight)
{
    float samples[12];int n=0;
    for(int j=0;j<12;j++){
        float r=j%2?4.25f:2.4f,angle=j*.52359878f;
        float a[]={pos[0]+r*sinf(angle),pos[1]+rayHeight,pos[2]+r*cosf(angle)};
        float b[]={a[0],pos[1]-14,a[2]},hit[3],normal[3],snapped[3];
        if(!ray_cast(a,b,hit,normal) || normal[1]<.68f || last_hit_is_water())continue;
        if(!nav_snap(g_nav,hit[0],hit[1],hit[2],snapped) || dist2d(hit,snapped)>2 ||
           fabsf(snapped[1]-hit[1])>1.1f || nav_is_water(g_nav,hit[0],hit[1],hit[2]))continue;
        float lo[]={hit[0],hit[1]+.18f,hit[2]},hi[]={hit[0],hit[1]+1.75f,hit[2]};
        if(!ray_cast(lo,hi,NULL,NULL))samples[n++]=hit[1];
    }
    return supported_floor(center,samples,n);
}

static int g_flagOwnerSeen[MAX_CPS];
static unsigned g_flagChanges;
static void objective_flags_dump(void);
static void flags_survey(void)
{
    if (g_fiFrame == H->frame) return;
    g_fiFrame = H->frame;
    memset(g_fi, 0, sizeof g_fi);
    for (int f = 0; f < g_cpCount; f++) {
        FlagInfo *fi = &g_fi[f];
        if (!flag_takeable(f)) continue;
        fi->ok = 1;
        // The owner field flaps while a flag is contested (team -> neutral -> team, frame to frame: "flag 2: team 2 ->
        // team 0" a dozen times in a row). Bots re-chose their flag every frame and twitched left / right between two
        // (the tester: "movement is glitching out"). Only a value that holds for 1.5 s counts.
        {
            int raw = FIELD(g_cps[f], OFF_CP_OWNER_TEAM, int);
            ULONGLONG now = now_ms();
            if (raw != g_flagRaw[f]) { g_flagRaw[f] = raw; g_flagRawAt[f] = now; }
            if (now - g_flagRawAt[f] >= 1500 || !g_flagStableSet[f]) { g_flagStable[f] = raw; g_flagStableSet[f] = 1; }
            fi->owner = g_flagStable[f];
        }
        memcpy(fi->pos, (char *)g_cps[f] + OFF_CP_POSITION, 12);
        // The flag's position is the centre of its capture sphere, often metres above the floor (Museum: no grid node
        // within 3 m of it, so no route led there). Use the floor under it: a ray straight down, once per flag.
        const NavGrid *grid=g_navBuilding?NULL:g_nav;
        if (g_flagGroundCp[f] != g_cps[f] || groundRound[f]!=roundStarted || groundGrid[f]!=grid) {
            float a[3] = { fi->pos[0], fi->pos[1] + 1.0f, fi->pos[2] }, b[3] = { fi->pos[0], fi->pos[1] - 40.0f, fi->pos[2] }, h[3];
            g_flagGroundY[f] = ray_cast(a, b, h, NULL) ? h[1] : fi->pos[1];
            if(g_rayCaster){
                g_flagGroundCp[f]=g_cps[f];groundRound[f]=roundStarted;groundGrid[f]=grid;
                if(grid){
                    float y=survey_floor(fi->pos,g_flagGroundY[f],1.f);
                    float node[3];
                    // Some capture centres are below the lowest floor.
                    // Require a missing goal and a locally supported deck.
                    // Never relax nearest_node's floor limit for soldiers.
                    if(fabsf(fi->pos[1]-y)<.2f &&
                       !nav_snap(g_nav,fi->pos[0],y,fi->pos[2],node)){
                        float deck=survey_floor(fi->pos,y,4.5f);
                        if(deck>y+1.4f && deck<y+4.4f &&
                           nav_snap(g_nav,fi->pos[0],deck,fi->pos[2],node) &&
                           dist2d(node,fi->pos)<4 && fabsf(node[1]-deck)<1.f)y=deck;
                    }
                    H->log("flag floor %d: center %.2f ray %.2f supported %.2f",f,fi->pos[1],g_flagGroundY[f],y);
                    g_flagGroundY[f]=y;
                }
            }
        }
        fi->pos[1] = g_flagGroundY[f];
        fi->radius = FIELD(g_cps[f], OFF_CP_RADIUS, float);
        if (!(fi->radius > 2 && fi->radius < 80)) fi->radius = 15;
        for (int j = 0; j < g_playerCount; j++) {
            int t = FIELD(g_players[j], OFF_PLAYER_TEAM, int);
            void *s = bot_soldier(g_players[j]);
            if (!s || t < 1 || t > 2 || dist2d(soldier_pos(s), fi->pos) > 45 || fabsf(soldier_pos(s)[1]-fi->pos[1]) > 9) continue;
            fi->friends[t]++;                 // per team: players of team t within 45 m
        }
        fi->enemies[1] = fi->friends[2];
        fi->enemies[2] = fi->friends[1];
        if (fi->owner != g_flagOwnerSeen[f]) {
            if (g_flagChanges++ < 200) H->log("flag %d at %.0f %.0f: team %d -> team %d (players near: team 1 %d, team 2 %d)", f, fi->pos[0], fi->pos[2],
                                              g_flagOwnerSeen[f], fi->owner, fi->friends[1], fi->friends[2]);
            g_flagOwnerSeen[f] = fi->owner;
        }
    }
    int owned[3] = {0}, total = 0, roster[3] = {0};
    memset(g_eligibleTeam, 0, sizeof g_eligibleTeam);
    for (int f = 0; f < g_cpCount; f++) if (g_fi[f].ok) {
        total++; if (g_fi[f].owner == 1 || g_fi[f].owner == 2) owned[g_fi[f].owner]++;
    }
    for (int i=0; i<H->botCount; i++) if (H->bots[i]) {
        int team = FIELD(H->bots[i], OFF_PLAYER_TEAM, int);
        if (team == 1 || team == 2) g_eligibleTeam[team]++;
    }
    for (int i = 0; i < H->botCount; i++) {
        g_flagRole[i] = 0; g_flagVoted[i] = -1;
        if (!H->bots[i]) continue;
        int team = FIELD(H->bots[i], OFF_PLAYER_TEAM, int);
        if (team != 1 && team != 2) continue;
        int rank = roster[team]++, count = g_eligibleTeam[team];
        int hostile = total-owned[team];
        float share = g_set.defendShare;
        if (share > 0 && owned[team] && hostile > 0 && count >= 12)
            share = fmaxf(share, fminf(0.55f, 1.0f - (10.0f * hostile)/count));
        int guards = (int)(count*share + 0.5f);
        g_flagRole[i] = ((rank+1)*guards + count/2)/count > (rank*guards + count/2)/count;
        int f = g_bot[i].targetFlag;
        if (f >= 0 && f < g_cpCount && bot_soldier(H->bots[i]) && !g_bot[i].inVehicle) {
            g_fi[f].attackers[team]++; g_flagVoted[i] = f;
        }
    }
}

// Squads (2026-11-16, ported from earlier prototype). A player's squad id is what RCON listPlayers prints as "squadId" (RVA
// 0x235910): the virtual at +0x38 of the player's spawn extent, player + [image + RVA_EXTENT_OFFSET] (also read by the
// order handler 0x436280: team * 33 + squad is the squad key). 0 = no squad. At the first use the getter is read: a plain
// "mov eax, [rcx + X]; ret" gives the field (read directly from then on), anything else is called.
// "squads" lists them; "squadplay 0" turns squad play off (each bot picks its own flag / lane / car again).
static int g_squadPlay = 1, g_squadOff = -1;   // -1: not looked at yet, 0: call the getter, else the field's offset in the extent
static uintptr_t g_squadGetter;
static int player_squad(void *pl)
{
    if (!pl) return 0;
    unsigned g = rd_ok((void *)(H->image + RVA_EXTENT_OFFSET), 4) ? *(unsigned *)(H->image + RVA_EXTENT_OFFSET) : 0;
    if (!g || g > 0x10000) return 0;   // (set at start-up)
    char *ext = (char *)pl + g;
    if (!rd_ok(ext, 8)) return 0;
    if (g_squadOff < 0) {
        uintptr_t *vt = *(uintptr_t **)ext;
        if (!rd_ok(vt, 0x40) || !rd_ok((void *)vt[7], 8)) return 0;
        const unsigned char *c = (const unsigned char *)vt[7];
        g_squadGetter = vt[7];
        if (c[0] == 0x8B && c[1] == 0x81 && c[6] == 0xC3) g_squadOff = *(int *)(c + 2);
        else if (c[0] == 0x8B && c[1] == 0x41 && c[3] == 0xC3) g_squadOff = c[2];
        else g_squadOff = 0;
        H->log("squads: extent at player +%#x, squad getter RVA %#llx (%02x %02x %02x %02x %02x %02x %02x) - %s +%#x", g, (unsigned long long)(g_squadGetter - H->image),
               c[0], c[1], c[2], c[3], c[4], c[5], c[6], g_squadOff ? "reads the field at extent" : "called (not a plain field read)", g_squadOff);
    }
    int s = 0;
    if (g_squadOff > 0) { if (!rd_ok(ext + g_squadOff, 4)) return 0; s = *(int *)(ext + g_squadOff); }
    else {
        __try {
            uintptr_t *vt = *(uintptr_t **)ext;
            if (vt[7] != g_squadGetter) return 0;   // (not that class: no extent here)
            s = ((int (*)(void *))g_squadGetter)(ext);
        } __except (EXCEPTION_EXECUTE_HANDLER) { s = 0; }
    }
    return s > 0 && s < 64 ? s : 0;
}
static void squads_dump(void)
{
    for (int team = 1; team <= 2; team++) {
        char line[900]; int n = snprintf(line, sizeof line, "squads: team %d -", team), none = 0;
        for (int s = 1; s < 64 && n < 820; s++) {
            int any = 0;
            for (int j = 0; j < g_playerCount && n < 820; j++) {
                void *p = g_players[j];
                if (!p || FIELD(p, OFF_PLAYER_TEAM, int) != team || player_squad(p) != s) continue;
                n += snprintf(line + n, sizeof line - n, "%s%s%s", any ? ", " : " [", (char *)p + OFF_PLAYER_NAME, is_bot_player(p) ? "" : "*"); any = 1;
            }
            if (any) n += snprintf(line + n, sizeof line - n, "]");
        }
        for (int j = 0; j < g_playerCount; j++) if (g_players[j] && FIELD(g_players[j], OFF_PLAYER_TEAM, int) == team && !player_squad(g_players[j])) none++;
        H->log("%s; %d without a squad (* = human)%s", line, none, g_squadPlay ? "" : " - squadplay off");
    }
}
// The squad's leader among the bots: its lowest-numbered live bot (the one the rest follow). -1: none / no squad.
static int squad_leader(int i)
{
    if (!g_squadPlay) return -1;
    int sq = player_squad(H->bots[i]); if (!sq) return -1;
    int team = FIELD(H->bots[i], OFF_PLAYER_TEAM, int);
    for (int o = 0; o < H->botCount; o++) {
        if (!H->bots[o] || !bot_soldier_raw(H->bots[o]) || FIELD(H->bots[o], OFF_PLAYER_TEAM, int) != team || player_squad(H->bots[o]) != sq) continue;
        return o;
    }
    return -1;
}
// Route variants are picked with a per-bot seed; squad mates share one, so they take the same lane.
static unsigned route_seed(int i, Bot *b)
{
    int sq = g_squadPlay ? player_squad(H->bots[i]) : 0;
    if (!sq) return b->seed;
    return 0x9e3779b9u * (unsigned)(FIELD(H->bots[i], OFF_PLAYER_TEAM, int) * 64 + sq);
}

static int team_size(int team)
{
    int n = 0;
    for (int i = 0; i < H->botCount; i++) n += FIELD(H->bots[i], OFF_PLAYER_TEAM, int) == team;
    return n ? n : 1;
}

static int is_defender(Bot *b) { return g_flagRole[b-g_bot]; }

static void flag_vote(int i, int team, int f)
{
    if (g_bot[i].inVehicle || f == g_flagVoted[i] || team < 1 || team > 2) return;
    int old = g_flagVoted[i];
    if (old >= 0 && old < g_cpCount && g_fi[old].attackers[team] > 0) g_fi[old].attackers[team]--;
    g_flagVoted[i] = f;
    if (f >= 0 && f < g_cpCount) {
        g_fi[f].attackers[team]++;
        ULONGLONG now=now_ms();
        if(now>radioTacticalAfter[team] && now>roundStarted+12000 &&
           radio_line(g_bot+i,g_fi[f].owner==team?"Moving to defend our flag.":"Moving on the next flag."))
            radioTacticalAfter[team]=now+35000;
    }
}

// Keep a reachable position through the capture instead of picking
// another destination while the soldier is still approaching cover.
static void flag_mill(Bot *b, int f, ULONGLONG t, float spread,const float *pos)
{
    FlagInfo *fi = &g_fi[f];
    if (t > b->millAt || b->targetFlag != f || b->millAt<=b->spawnAt ||
        fabsf(b->target[1]-fi->pos[1])>1.7f || dist2d(b->target,fi->pos)>fi->radius) {
        if(b->targetFlag==f && b->millAt>b->spawnAt && b->wp>=0 && b->wp<b->npts &&
           dist2d(b->target,fi->pos)<fi->radius*.7f && fabsf(b->target[1]-fi->pos[1])<1.6f &&
           t<b->planAt+16000)return;
        // Spread over the capture area (the tester, The Block: "a lot of bots around each other at a playground" - every bot
        // milled within 6 m of the centre). Best of 8 spots up to 12 m out: furthest from other players and the spots
        // teammates already picked, a little bonus next to a wall / object (cover).
        float rmax = fminf(fi->radius * spread, 20.0f), best[3], bestScore = -1e9f;
        memcpy(best, fi->pos, 12);
        for (int k = 0; k < 8; k++) {
            unsigned rnd = b->seed * 2654435761u ^ (unsigned)(t / 7) * 40503u ^ (unsigned)k * 2246822519u;
            rnd ^= rnd >> 16; rnd *= 0x7feb352du; rnd ^= rnd >> 15;
            float r = rmax * sqrtf((float)(rnd % 1000) / 1000.0f), a = (float)((rnd >> 10) % 628) / 100.0f;
            float pt[3] = { fi->pos[0] + r * sinf(a), fi->pos[1], fi->pos[2] + r * cosf(a) };
            if (g_nav && !g_navBuilding && !nav_snap(g_nav, pt[0], pt[1], pt[2], pt)) continue;
            // Cover belongs to the flag floor, including multi-storey garages.
            if(fabsf(pt[1]-fi->pos[1])>1.6f)continue;
            if(fabsf(pos[1]-fi->pos[1])<1.5f && (dist2d(pos,pt)>11 || !foot_connector(pos,pt)))continue;
            if (soldier_in_pit(pt)) continue;   // (not down in a pit / an empty pool: mp_hills' D flag had 6 bots stuck in one)
            float nearest = 30;
            for (int j = 0; j < g_playerCount; j++) {
                void *s = bot_soldier(g_players[j]);
                if (s && g_players[j] != b->player) nearest = fminf(nearest, dist2d(soldier_pos(s), pt));
            }
            for (int q = 0; q < H->botCount; q++)
                if (&g_bot[q] != b && g_bot[q].targetFlag == f) nearest = fminf(nearest, dist2d(g_bot[q].target, pt));
            float score = fminf(nearest, 8.0f);
            if (g_nav && !g_navBuilding) { int c = nav_node_clearance(g_nav, pt[0], pt[1], pt[2]); if (c == 1) score += 1.5f; else if (c == 0) score -= 2; }
            if (score > bestScore) { bestScore = score; memcpy(best, pt, 12); }
        }
        if(bestScore<-1e8f && fabsf(pos[1]-fi->pos[1])<1.25f && dist2d(pos,fi->pos)<fi->radius*.55f)
            memcpy(best,pos,12);
        memcpy(b->target, best, 12);
        b->millAt = t + 18000 + (b->seed % 7000);
        b->npts = 0;
    }
    b->targetFlag = f;
}

static int player_present(void *player);
static struct SquadFlagRequest {
    int flag;
    void *by;
    ULONGLONG until;
    char level[96];
} g_squadFlag[3][64];

static int ordered_flag(Bot *b, int team, const float *pos, ULONGLONG t)
{
    if (!g_ordersOn || !g_squadPlay || team < 1 || team > 2) return 0;
    int squad = player_squad(b->player);
    if (!squad) return 0;
    struct SquadFlagRequest *order = &g_squadFlag[team][squad];
    if (!order->by || t >= order->until || strcmp(order->level, g_levelKey) ||
        !player_present(order->by) || FIELD(order->by, OFF_PLAYER_TEAM, int) != team ||
        player_squad(order->by) != squad) return 0;
    int flag = order->flag;
    if (flag < 0 || flag >= g_cpCount || !g_fi[flag].ok) return 0;
    if (in_area(pos, &g_fi[flag], 0.7f)) flag_mill(b, flag, t, 0.55f,pos);
    else {
        if (b->targetFlag != flag) b->npts = 0;
        b->targetFlag = flag;
        memcpy(b->target, g_fi[flag].pos, 12);
    }
    return 1;
}

static int objective_flags(int i, Bot *b, int team, const float *pos)
{
    ULONGLONG t = now_ms();
    flags_survey();
    int owned = 0, total = 0;
    for (int f = 0; f < g_cpCount; f++) if (g_fi[f].ok) { total++; owned += g_fi[f].owner == team; }
    if (!total) return 0;
    if (ordered_flag(b, team, pos, t)) { flag_vote(i,team,b->targetFlag); return 1; }

    // Divert surplus infantry only after this approach has actually stalled.
    if(!b->inVehicle && !b->takingAt && !b->doorId && !b->openingUntil && !is_defender(b) &&
       b->targetFlag>=0 && b->targetFlag<g_cpCount && g_fi[b->targetFlag].owner!=team &&
       !in_area(pos,&g_fi[b->targetFlag],1.0f)){
        if(b->crowdSample<=b->spawnAt || b->crowdFlag!=b->targetFlag || dist2d(pos,b->crowdAnchor)>4){
            b->crowdSample=t;b->crowdFlag=b->targetFlag;memcpy(b->crowdAnchor,pos,12);
        }else if(t-b->crowdSample>11000){
            int held=0,others=0;
            for(int j=0;j<H->botCount;j++){
                Bot *mate=g_bot+j;
                if(j==i || !mate->alive || mate->inVehicle || !mate->player || mate->targetFlag!=b->targetFlag ||
                   FIELD(mate->player,OFF_PLAYER_TEAM,int)!=team || fabsf(mate->lastPos[1]-pos[1])>2.2f ||
                   dist2d(pos,mate->lastPos)>11 || mate->crowdSample<=mate->spawnAt || t-mate->crowdSample<7000)continue;
                held++;if(j<i)others++;
            }
            if(held>=3 && others>=2 && total-owned>=2){
                b->avoidFlag=b->targetFlag;b->avoidUntil=t+25000;b->targetFlag=-1;b->attackFlag=0;b->attackChooseAt=0;
                b->planAt=0;b->npts=0;nav_cancel_path(i);radio_line(b,"This approach is crowded. Moving to another flag.");
            }
            b->crowdSample=t;
        }
    }else b->crowdSample=0;

    // Defend: the owned flag under most threat (ties: nearest).
    int takingHere = 0;
    for (int f=0; f<g_cpCount; f++) if (g_fi[f].ok && g_fi[f].owner != team && in_area(pos,&g_fi[f],1.0f)) takingHere = 1;
    if (owned && (owned == total || (is_defender(b) && !takingHere))) {
        int best = -1; float bestScore = 1e9f;
        for (int f = 0; f < g_cpCount; f++) {
            if (!g_fi[f].ok || g_fi[f].owner != team) continue;
            int assigned = g_fi[f].attackers[team] - (g_flagVoted[i] == f);
            float threat = fminf(4.0f, (float)g_fi[f].enemies[team]);
            float score = fminf(350,dist2d(pos,g_fi[f].pos))*0.13f + assigned*34.0f - threat*16.0f;
            if (assigned == 0) score -= 48;
            if (g_defendUntilFlag[i] == (unsigned)(f+1) && t < g_defendChooseAt[i]) score -= 48;
            if (score < bestScore) { bestScore = score; best = f; }
        }
        int post=(int)g_defendUntilFlag[i]-1;
        if(post>=0 && post<g_cpCount && g_fi[post].ok && g_fi[post].owner==team &&
           t<g_defendChooseAt[i])best=post;
        if (best >= 0 && b == g_stTraceBot && g_stTraceFrames > 0) H->log("steertrace: defend -> flag %d (owned %d of %d)", best, owned, total);
        if (best >= 0) {
            if (g_defendUntilFlag[i] != (unsigned)(best+1) || t >= g_defendChooseAt[i]) {
                g_defendUntilFlag[i] = best+1; g_defendChooseAt[i] = t+14000+(b->seed%8000);
            }
            flag_vote(i, team, best);
            if (in_area(pos, &g_fi[best], 0.8f)) flag_mill(b, best, t, 0.6f,pos);
            else { if (b->targetFlag != best) b->npts = 0; b->targetFlag = best; memcpy(b->target, g_fi[best].pos, 12); }
            return 1;
        }
    }

    // Attack.
    if (owned < total) {
        // (a third of the team per flag at most before it costs: with 30 bots and two flags to take, half the team used
        // to pile onto each - the tester's playground crowd)
        int share = team_size(team) / (total - owned) + 1, cap = team_size(team) / 3 + 1;
        if (share > cap) share = cap;
        int best = -1, cur = -1; float bestScore = 1e9f, curScore = 1e9f;
        for (int f = 0; f < g_cpCount; f++) {
            FlagInfo *fi = &g_fi[f];
            if (!fi->ok || fi->owner == team) continue;
            if (f == b->avoidFlag && now_ms() < b->avoidUntil && total - owned > 1) continue;   // the watchdog gave up on it
            // "mine": the flag it chose last time it attacked (attackFlag, which nothing else resets). targetFlag is reset
            // in several places (spawn, the watchdog, hunting, cover); with it the bot's own vote on its old flag counted
            // against that flag, so it flipped between two flags every frame (Downtown, 63 bots: 8 flips a second).
            int mine = b->attackFlag == f + 1;
            int others = fi->attackers[team] - (g_flagVoted[i] == f);
            float score = dist2d(pos, fi->pos) + (float)((b->seed * 2654435761u + f * 40503u) % 40)
                        + others * 11.0f + (others >= share ? 60.0f * (others - share + 1) : 0)
                        - (others == 0 ? 70.0f : 0)
                        + (fi->owner == 0 ? -25.0f : 0)
                        + fi->enemies[team] * 6.0f
                        + (target_dead(fi->pos) ? 400.0f : 0);   // no route there right now (a rooftop flag only an elevator reaches): the others first
            if (mine) { cur = f; curScore = score; }
            if (score < bestScore) { bestScore = score; best = f; }
        }
        if (cur >= 0 && curScore < bestScore + 40) best = cur;   // keep the flag we're going for
        // A squad follower used to switch back every frame when its own vote
        // filled the last slot on the leader's flag. Commit to the same choice
        // until capture, a blocked approach, an order or the next review.
        int committed=cur>=0 && t<b->attackChooseAt &&
            (!target_dead(g_fi[cur].pos) || best<0 || best==cur || target_dead(g_fi[best].pos));
        if(committed)best=cur;
        // (earlier prototype) in its capture area and not ours yet: it stays, whatever another flag scores
        if (cur >= 0 && in_area(pos, &g_fi[cur], 1.0f) && g_fi[cur].owner != team) best = cur;
        {   // (2026-11-16) squad play: the squad goes for its leader's flag (unless this bot is in another flag's area, taking it)
            int ld = squad_leader(i);
            if (!committed && ld >= 0 && ld != i && g_bot[ld].attackFlag > 0) {
                int lf = g_bot[ld].attackFlag - 1;
                int taking = cur >= 0 && in_area(pos, &g_fi[cur], 1.0f) && g_fi[cur].owner != team;
                if (lf < g_cpCount && g_fi[lf].ok && g_fi[lf].owner != team && !taking && lf != best &&
                    !(lf==b->avoidFlag && t<b->avoidUntil) && !target_dead(g_fi[lf].pos) &&
                    g_fi[lf].attackers[team] < share && (best < 0 || g_fi[lf].attackers[team] <= g_fi[best].attackers[team]+2)) {
                    static unsigned sl; if (sl++ < 40) H->log("squad: %s follows its squad leader %s to flag %d (had flag %d)", (char *)b->player + OFF_PLAYER_NAME, (char *)H->bots[ld] + OFF_PLAYER_NAME, lf, best);
                    best = lf;
                }
            }
        }
        {   // how often bots really change flag, for the log
            static unsigned sw, swMade; static ULONGLONG swAt;
            if (cur >= 0 && best >= 0 && best != cur) sw++, swMade++;
            if (t - swAt > 60000) { if (swAt) H->log("objective: %u flag change(s) in the last minute (%u bots)", sw, H->botCount); sw = 0; swAt = t; }
            (void)swMade;
        }
        if (best >= 0) {
            if(!committed || best!=cur)b->attackChooseAt=t+18000+((b->seed*2654435761u)%12000u);
            b->attackFlag=best+1;
        }
        if (b == g_stTraceBot && g_stTraceFrames > 0) {
            char line[256]; int n = snprintf(line, sizeof line, "steertrace: attack -> flag %d (cur %d, owned %d of %d):", best, cur, owned, total);
            for (int f = 0; f < g_cpCount && n < 200; f++) if (g_fi[f].ok && g_fi[f].owner != team)
                n += snprintf(line + n, sizeof line - n, " f%d att%d en%d own%d", f, g_fi[f].attackers[team], g_fi[f].enemies[team], g_fi[f].owner);
            H->log("%s", line);
        }
        if (best >= 0) {
            flag_vote(i, team, best);
            if (in_area(pos, &g_fi[best], 0.6f)) flag_mill(b, best, t, 0.45f,pos);   // capturing: stay in
            else { if (b->targetFlag != best) b->npts = 0; b->targetFlag = best; memcpy(b->target, g_fi[best].pos, 12); }
            return 1;
        }
    }

    // Everything is ours: patrol.
    int k = (int)((b->seed + t / 30000) % (unsigned)total);
    for (int f = 0; f < g_cpCount; f++) if (g_fi[f].ok && k-- == 0) {
        if (dist2d(pos, g_fi[f].pos) < g_fi[f].radius) flag_mill(b, f, t, 0.8f,pos);
        else { if (b->targetFlag != f) b->npts = 0; b->targetFlag = f; memcpy(b->target, g_fi[f].pos, 12); }
        return 1;
    }
    return 0;
}

static int objective_hunt(int i, Bot *b, int team, const float *pos)
{
    (void)i;
    float bestScore = 1e9f; int found = 0;
    for (int j = 0; j < g_playerCount; j++) {
        if (!player_alive_enemy(g_players[j], team)) continue;
        const float *q = soldier_pos(bot_soldier(g_players[j]));
        float score = dist2d(pos, q) + (float)((b->seed * 2654435761u + (unsigned)j * 40503u) % 50);
        if (score < bestScore) { bestScore = score; memcpy(b->target, q, 12); found = 1; }
    }
    if (!found && g_learn && g_learn->nHeat) {   // nobody alive: where the fighting usually is
        int k = (int)((b->seed + now_ms() / 20000) % (unsigned)g_learn->nHeat);
        b->target[0] = g_learn->heat[k].cx * 10.0f + 5; b->target[2] = g_learn->heat[k].cz * 10.0f + 5; b->target[1] = pos[1];
        found = 1;
    }
    if (b->targetFlag != -1) b->npts = 0;
    b->targetFlag = -1;
    return found;
}

static int camp_target(int i, Bot *b, int team, const float *pos);   // camp.inc
static int ctf_target(int i, Bot *b, int team, const float *pos);    // ctf.inc

// brain.inc's choose_target asks here first.
static int objective_target(int i, Bot *b, int team, const float *pos)
{
    b->objRoute = 0;
    if (combat_target(i, b)) return 1;
    if (ctf_target(i, b, team, pos)) { b->objRoute = 1; return 1; }

    if (conquest_flags()) {
        flags_survey();
        // (earlier prototype) standing in the area of a flag that isn't ours: that is the one it attacks, no defend / camp job takes it away
        for (int f = 0; f < g_cpCount; f++)
            if (g_fi[f].ok && g_fi[f].owner != team && in_area(pos, &g_fi[f], 1.0f)) { b->attackFlag = f + 1; return objective_flags(i, b, team, pos); }
        if (camp_target(i, b, team, pos)) return 1;
        return objective_flags(i, b, team, pos);
    }
    if (tdm_mode() && !b->inVehicle && tdm_hunt(i,b,team,pos)) return 1;
    return objective_hunt(i, b, team, pos);
}

// "bots" adds a line per flag: owner, who is near, and how many bots of each team are going for it.
static void objective_flags_dump(void)
{
    flags_survey();
    for (int f = 0; f < g_cpCount; f++) {
        FlagInfo *fi = &g_fi[f];
        if (!fi->ok) continue;
        H->log("flag %d at %.0f %.0f (r %.0f): owner team %d, near: team 1 %d / team 2 %d, heading there: team 1 %d / team 2 %d", f, fi->pos[0], fi->pos[2],
               fi->radius, fi->owner, fi->friends[1], fi->friends[2], fi->attackers[1], fi->attackers[2]);
    }
}
