// Sample physical movement independently of route waypoints and replans.
#define MOTION_SAMPLES 20
typedef struct MotionMemory {
    ULONGLONG last, cooldown;
    float points[MOTION_SAMPLES][3];
    unsigned next, count;
} MotionMemory;
enum { MOTION_OK, MOTION_STILL, MOTION_LOOP };

static int motion_record(MotionMemory *memory, const float *pos, ULONGLONG now, int foot)
{
    if (now < memory->cooldown || (memory->last && now - memory->last < 950)) return MOTION_OK;
    if (now - memory->last > 2600) memory->count = 0;
    memory->last = now;
    float travel = 0, radius = 0;
    const float *previous = pos;
    int result = MOTION_OK;
    for (unsigned age = 1; age <= memory->count; age++) {
        const float *sample = memory->points[(memory->next + MOTION_SAMPLES - age) % MOTION_SAMPLES];
        float step = dist2d(previous, sample), net = dist2d(pos, sample);
        if (step > (foot ? 12 : 40)) { memory->count = age - 1; break; }
        radius = fmaxf(radius, net);
        if (radius > (foot ? 7 : 19) || fabsf(pos[1] - sample[1]) > (foot ? 1.15f : 2.75f)) break;
        travel += step;
        previous = sample;
        // Detect a sustained push against a wall even if animations
        // move the character back and forth by a few centimetres.
        if (age >= (foot ? 4u : 6u) && radius < (foot ? .85f : 1.25f) &&
            travel < (foot ? 2.6f : 3.5f)) result = MOTION_STILL;
        // Reversing over the same short patch produces little net yaw.
        // Recognize the return before another steering cycle begins.
        if (!foot && age>=6 && travel>12 && radius>=5 && net<3.5f &&
            fabsf(pos[1]-sample[1])<1.1f) result=MOTION_LOOP;
        if (age >= (foot ? 6u : 9u) && travel >= (foot ? 8 : 15) &&
            net < (foot ? 2.8f : 7.0f) && net < travel * 0.30f) result = MOTION_LOOP;
        if (result) break;
    }
    memcpy(memory->points[memory->next], pos, 12);
    memory->next = (memory->next + 1) % MOTION_SAMPLES;
    if (memory->count < MOTION_SAMPLES) memory->count++;
    if (result) {
        memory->count = 0;
        memory->cooldown = now + (foot ? 4500 : 9000);
    }
    return result;
}
