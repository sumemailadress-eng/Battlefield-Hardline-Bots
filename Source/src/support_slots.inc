// Short-lived reservations keep a use prompt clear while nearby teammates cover it.
// Only live bots on this floor count. A dead or reassigned user relinquishes its place.
typedef struct {
    float anchor[3], spot[3];
    ULONGLONG until, used;
    void *life;
    int team, lead;
} SupportSlot;
static SupportSlot supportSlots[MAX_BOTS];

static int support_live(int k, int team, ULONGLONG t)
{
    SupportSlot *s = &supportSlots[k];
    Bot *o = &g_bot[k];
    return s->team == team && t - s->used < 700 && o->alive && !o->inVehicle && o->player &&
           o->player == H->bots[k] && bot_soldier(o->player) == s->life;
}
static const float *support_position(int i, int team, const float *pos, const float *goal, int limit,
                                     ULONGLONG t)
{
    SupportSlot *s = supportSlots + i;
    void *life = bot_soldier(H->bots[i]);
    if (!life || !goal || !g_nav || g_navBuilding)
        return goal;
    int same = s->life == life && s->team == team && t - s->used < 700 && dist2d(s->anchor, goal) < 2.4f &&
               fabsf(s->anchor[1] - goal[1]) < 1.4f;
    if (!same) {
        *s = (SupportSlot){0};
        s->team = team;
        s->life = life;
        memcpy(s->anchor, goal, 12);
    }
    s->used = t;
    int leads = 0;
    if (limit > 0) {
        float my = dist2d(pos, goal) + fabsf(pos[1] - goal[1]) * 3;
        for (int k = 0; k < H->botCount; k++) {
            SupportSlot *a = supportSlots + k;
            if (k == i || !a->lead || fabsf(a->anchor[1] - goal[1]) > 1.5f || dist2d(a->anchor, goal) > 2.6f ||
                !support_live(k, team, t))
                continue;
            const float *q = g_bot[k].lastPos;
            float gap = dist2d(q, goal) + fabsf(q[1] - goal[1]) * 3;
            if (gap <= my + (s->lead ? 0.f : 2.f) || gap < 2.3f)
                leads++;
        }
        if (leads < limit) {
            s->lead = 1;
            s->until = 0;
            memcpy(s->spot, goal, 12);
            return goal;
        }
    }
    s->lead = 0;
    if (t < s->until)
        return s->spot;
    float best = -1;
    for (int n = 0; n < 12; n++) {
        float angle = (i * 2.399963f + n * 1.91986f), r = 4.5f + ((i + n * 3) % 8);
        float pt[3], x = goal[0] + r * sinf(angle), z = goal[2] + r * cosf(angle);
        if (!nav_snap(g_nav, x, goal[1], z, pt) || fabsf(pt[1] - goal[1]) > 1.35f || dist2d(pt, goal) < 3.5f ||
            dist2d(pt, goal) > 14 || !playarea_inside(pt[0], pt[2], 1) || nav_fixed_wall_blocks(goal, pt))
            continue;
        float space = 6.f;
        for (int k = 0; k < H->botCount; k++) {
            if (k == i || !support_live(k, team, t))
                continue;
            const float *a = supportSlots[k].spot, *b = g_bot[k].lastPos;
            if (fabsf(a[1] - pt[1]) < 1.6f)
                space = fminf(space, dist2d(pt, a));
            if (fabsf(b[1] - pt[1]) < 1.6f)
                space = fminf(space, dist2d(pt, b));
        }
        if (space > best) {
            best = space;
            memcpy(s->spot, pt, 12);
            if (space >= 4.5f)
                break;
        }
    }
    if (best < 0)
        return goal;
    s->until = t + 4200 + (i % 7) * 320;
    return s->spot;
}

// At a choke point let the nearest two teammates continue. Others take
// short, staggered steps onto visible floor, keeping the doorway clear.
static int crowd_step(int i, Bot *b, void *life, int team, const float *pos, const float *aim, int waiting,
                      ULONGLONG t)
{
    static struct {
        void *life;
        ULONGLONG until, check;
        float p[3];
    } step[MAX_BOTS];
    if (step[i].life != life || step[i].check < b->spawnAt) {
        step[i].life = life;
        step[i].until = step[i].check = 0;
    }
    if (t < step[i].until && dist2d(pos, step[i].p) > .65f && fabsf(pos[1] - step[i].p[1]) < 1 &&
        dist2d(pos, step[i].p) < 4.5f) {
        steer_towards(b, life, step[i].p);
        b->why = "giving teammates room";
        return 1;
    }
    step[i].until = 0;
    if (t < step[i].check)
        return 0;
    step[i].check = t + 420 + (i % 7) * 55;
    int neighbors[MAX_BOTS], n = 0, ahead = 0;
    float base = atan2f(aim[0] - pos[0], aim[2] - pos[2]), dx = sinf(base), dz = cosf(base);
    for (int k = 0; k < H->botCount; k++) {
        Bot *o = g_bot + k;
        if (k == i || !o->alive || o->inVehicle || !o->player ||
            FIELD(o->player, OFF_PLAYER_TEAM, int) != team || fabsf(o->lastPos[1] - pos[1]) > 1.35f ||
            dist2d(pos, o->lastPos) > 5)
            continue;
        neighbors[n++] = k;
        float along = (o->lastPos[0] - pos[0]) * dx + (o->lastPos[2] - pos[2]) * dz;
        if (dist2d(pos, o->lastPos) < 2.9f && (along > .2f || (along >= -.2f && k < i)))
            ahead++;
    }
    if (n < 3 || (!waiting && ahead < 2) || (!ahead && n < 5))
        return 0;
    float best = 0;
    for (int j = 0; j < 8; j++) {
        float a = base + ((j & 1) ? -1 : 1) * (.65f + .54f * (j / 2));
        float q[3];
        if (!walk_side(pos, a, 2.7f, q) || !playarea_inside(q[0], q[2], 1) || nav_fixed_wall_blocks(pos, q) ||
            !floor_continuous(pos, q))
            continue;
        float gap = 3.2f;
        for (int h = 0; h < n; h++) {
            int k = neighbors[h];
            gap = fminf(gap, dist2d(q, g_bot[k].lastPos));
            if (step[k].until > t)
                gap = fminf(gap, dist2d(q, step[k].p));
        }
        float score = gap + .6f * cosf(a - base);
        if (gap > 1.5f && score > best) {
            best = score;
            memcpy(step[i].p, q, 12);
        }
    }
    if (!best)
        return 0;
    step[i].until = t + 850;
    step[i].check = t + 2400 + (i % 7) * 130;
    b->why = "giving teammates room";
    steer_towards(b, life, step[i].p);
    return 1;
}
