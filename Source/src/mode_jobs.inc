// Objective icons are sampled on the game thread. Never reuse a marker after a level change.
enum { MJ_NONE, MJ_CROSS, MJ_SQUAD, MJ_HOT, MJ_CASH };
typedef struct {
    int kind, team;
    float p[3];
} ModeIcon;
typedef struct {
    ULONGLONG use, carry, claim, until;
    void *life;
    float focus[3];
    int index;
} ModeRunner;
static struct {
    int mode, n;
    ModeIcon icons[48];
    ULONGLONG next;
    ModeRunner runner[MAX_BOTS];
    struct {
        float p[3];
        int team, owner;
        ULONGLONG at, until;
    } drops[MAX_BOTS];
} jobs;
static void jobs_reset(void) { memset(&jobs, 0, sizeof jobs); }
static int jobs_mode(void)
{
    return strstr(g_levelKey, "_Hit0")          ? MJ_CROSS
           : strstr(g_levelKey, "_SquadHeist0") ? MJ_SQUAD
           : strstr(g_levelKey, "_Hotwire0")    ? MJ_HOT
           : strstr(g_levelKey, "_CashGrab0")   ? MJ_CASH
                                                : MJ_NONE;
}
static void jobs_marker(int kind, int flags, int ta, int team, const float *p)
{
    if (!(flags & 8) || ta || jobs.n >= 48 || (kind != 0 && kind != 10 && kind != 15) || !isfinite(p[0]) ||
        !isfinite(p[1]) || !isfinite(p[2]) || (!p[0] && !p[2]))
        return;
    for (int k = 0; k < jobs.n; k++) {
        ModeIcon *v = jobs.icons + k;
        if (v->kind == kind && v->team == team && dist2d(p, v->p) < .75f && fabsf(v->p[1] - p[1]) < 1.6f)
            return;
    }
    ModeIcon *v = jobs.icons + jobs.n++;
    v->kind = kind;
    v->team = team;
    memcpy(v->p, p, 12);
    v->p[1] -= .85f;
}
static void jobs_scan(ULONGLONG t)
{
    if (t < jobs.next)
        return;
    jobs.next = t + 300;
    jobs.n = 0;
    if (ctf_scan(3, NULL, NULL) < 0)
        jobs.n = 0;
}
static void jobs_drop(int i, Bot *b, ULONGLONG t)
{
    if (jobs_mode() != MJ_CASH || !b->player || b->player != H->bots[i] || b->inVehicle)
        return;
    int team = FIELD(b->player, OFF_PLAYER_TEAM, int);
    if (team < 1 || team > 2 || (!b->lastPos[0] && !b->lastPos[2]))
        return;
    jobs.drops[i].team = team;
    jobs.drops[i].at = t;
    jobs.drops[i].owner = 0;
    memcpy(jobs.drops[i].p, b->lastPos, 12);
}
static int jobs_route(Bot *b, const float *goal, const char *why)
{
    if (!goal)
        return 0;
    if (dist2d(goal, b->target) > 6 || fabsf(goal[1] - b->target[1]) > 2) {
        b->npts = b->wp = 0;
        b->planAt = 0;
    }
    memcpy(b->target, goal, 12);
    b->targetFlag = -1;
    b->objRoute = 1;
    b->why = why;
    return 1;
}
static int jobs_target(int i, Bot *b, int team, const float *p, void *life, ULONGLONG t)
{
    int mode = jobs_mode();
    if (!mode || team < 1 || team > 2)
        return 0;
    jobs.mode = mode;
    ModeRunner *r = jobs.runner + i;
    if (r->life != life || r->claim < b->spawnAt || t - r->claim > 1800)
        *r = (ModeRunner){.life = life};
    r->claim = t;
    unsigned role = (b->seed >> 7) % 100;
    if (mode == MJ_CASH) {
        // Collection is by touch. Fall back to the last grounded position of a
        // downed player when the token icon is still at its storage position.
        int pick = -1;
        float score = 65;
        for (int k = 0; k < H->botCount; k++) {
            if (!jobs.drops[k].at || t - jobs.drops[k].at > 22000 ||
                (jobs.drops[k].owner && jobs.drops[k].owner != i + 1 && t < jobs.drops[k].until))
                continue;
            float *q = jobs.drops[k].p;
            float cost = dist2d(q, p) + fabsf(q[1] - p[1]) * 4 + (jobs.drops[k].team == team ? 10 : 0);
            if (cost < score) {
                score = cost;
                pick = k;
            }
        }
        if (pick < 0)
            return 0;
        float *q = jobs.drops[pick].p;
        jobs.drops[pick].owner = i + 1;
        jobs.drops[pick].until = t + 1000;
        if (dist2d(p, q) < .85f && fabsf(p[1] - q[1]) < 1.3f)
            jobs.drops[pick].at = 0;
        return jobs_route(b, q, jobs.drops[pick].team == team ? "denying bounty" : "collecting bounty");
    }
    jobs_scan(t);
    const float *obj = NULL, *door = NULL, *exits[16];
    int n = 0, owner = 0;
    for (int k = 0; k < jobs.n; k++) {
        ModeIcon *m = jobs.icons + k;
        if ((m->kind == 15 && mode == MJ_CROSS) || (m->kind == 10 && mode == MJ_SQUAD) ||
            (m->kind == 0 && mode == MJ_HOT)) {
            if (n < 16)
                exits[n++] = m->p;
        } else if (m->kind == 0 && !m->team)
            obj = m->p;
        else if (m->kind == 0) {
            door = m->p;
            owner = m->team;
        }
    }
    if (mode == MJ_HOT) {
        if (!n || !g_set.vehicles)
            return 0;
        const float *car = exits[(b->seed >> 9) % n];
        const float *point = support_position(i, team, p, car, 2, t);
        return jobs_route(b, point, point == car ? "taking marked car" : "covering marked car");
    }
    if (mode == MJ_CROSS) {
        if (!n)
            return 0;
        void *vip = NULL;
        float best = 3.2f;
        for (int k = 0; obj && k < g_playerCount; k++) {
            void *pl = g_players[k];
            if (!pl || FIELD(pl, OFF_PLAYER_TEAM, int) != 1)
                continue;
            const float *u = player_pos(pl);
            if (!u || fabsf(u[1] - obj[1]) > 2.6f)
                continue;
            float gap = dist2d(u, obj);
            if (gap < best) {
                best = gap;
                vip = pl;
            }
        }
        const float *exit = exits[(b->seed >> 9) % n];
        if (team == 1 && vip == b->player) {
            for (int k = 0; k < n; k++)
                if (dist2d(p, exits[k]) + 3 * fabsf(p[1] - exits[k][1]) <
                    dist2d(p, exit) + 3 * fabsf(p[1] - exit[1]))
                    exit = exits[k];
            return jobs_route(b, exit, "VIP escaping");
        }
        if (vip && role < 40)
            return jobs_route(b, support_position(i, team, p, obj, team == 1 ? 0 : 2, t),
                              team == 1 ? "escorting VIP" : "intercepting VIP");
        if (!vip && team == 1)
            return jobs_route(b, support_position(i, team, p, exit, 2, t), "reaching VIP exit");
        return jobs_route(b, support_position(i, team, p, exit, 0, t),
                          team == 1 ? "clearing VIP exit" : "watching VIP exit");
    }
    // Squad Heist advances through two sequential vaults. Only an active
    // handoff can replace the next vault as a carrier's destination.
    const float *dest = n ? exits[0] : door;
    if (team == 1) {
        const float *point = (role < 65 && dest) ? dest : obj ? obj : dest;
        if (!point)
            return 0;
        const float *q = support_position(i, team, p, point, owner == 2 && point == door ? 2 : 0, t);
        if (q == door && owner == 2 && dist2d(p, q) < 1.8f && fabsf(p[1] - q[1]) < 1.5f)
            b->buttons |= BTN_INTERACT;
        return jobs_route(b, q, n ? "guarding handoff" : "defending squad vault");
    }
    if (owner == 2 && door && !n) {
        r->carry = r->use = 0;
        return jobs_route(b, support_position(i, team, p, door, 0, t), "covering active squad vault");
    }
    int has = r->carry > t;
    const float *goal = has && dest ? dest : obj ? obj : dest;
    if (!goal)
        return 0;
    if (!has && role >= 50 && dest && obj && dist2d(p, obj) > 7)
        return jobs_route(b, support_position(i, team, p, dest, 0, t), "covering squad approach");
    // A hold is provisional until the marker changes. Keep at most three
    // prospective carriers inside the vault, with the rest covering the lane.
    const float *q = support_position(i, team, p, goal, has ? 3 : 2, t);
    if (q != goal) {
        r->use = 0;
        return jobs_route(b, q, "covering squad pickup");
    }
    jobs_route(b, goal, goal == obj ? "taking squad item" : n ? "delivering squad loot" : "using squad vault");
    if (dist2d(p, goal) > 1.8f || fabsf(p[1] - goal[1]) > 1.65f) {
        r->use = 0;
        return 1;
    }
    if (!r->use || dist2d(r->focus, goal) > 1.5f) {
        r->use = t;
        memcpy(r->focus, goal, 12);
    }
    ULONGLONG dt = t - r->use;
    b->fwd = b->strafe = 0;
    b->turn = turn_input(soldier_yaw(life), atan2f(goal[0] - p[0], goal[2] - p[2]), 3);
    b->progressAt = b->idleAt = t;
    if (dt < 220)
        b->buttons |= BTN_USE_RELEASE;
    else {
        b->buttons &= ~BTN_USE_RELEASE;
        b->buttons |= BTN_INTERACT;
        if (goal == obj)
            b->buttons |= BTN_BAG_USE | BTN_BAG_INPUT;
    }
    if (dt > (goal == obj ? 2100 : n ? 3400 : 9400)) {
        r->carry = goal == obj ? t + 65000 : 0;
        r->use = 0;
        b->buttons |= BTN_USE_RELEASE;
    }
    return 2;
}
