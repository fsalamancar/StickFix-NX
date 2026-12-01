// measure.c: see measure.h. Timing uses the system tick, not the frame count.
#include "measure.h"

#include <math.h>
#include <string.h>

typedef struct {
    u32 duration_ms;
    u32 skip_ms;      // ignore the first part of a "released" step (spring settling)
    bool measured;
    const char *text;
} Step;

static const Step kSteps[] = {
    {5000, 1000, true, "Let go of the sticks and DON'T touch them..."},
    {3000, 0, false, "Spin the stick in full circles, all the way to the edge"},
    {2500, 600, true, "LET GO! Hands off..."},
    {3000, 0, false, "Spin the stick in circles the other way"},
    {2500, 600, true, "LET GO! Hands off..."},
    {3000, 0, false, "Flick the stick up, down, left and right"},
    {2500, 600, true, "LET GO! Hands off..."},
};
#define N_STEPS ((int)(sizeof kSteps / sizeof kSteps[0]))

static u32 elapsed_ms(u64 since) {
    return (u32)(armTicksToNs(armGetSystemTick() - since) / 1000000ULL);
}

void measure_start(Measure *m) {
    memset(m, 0, sizeof *m);
    m->state = MEAS_RUNNING;
    m->step_start_tick = armGetSystemTick();
}

void measure_update(Measure *m, const HidAnalogStickState st[2], const bool use[2]) {
    if (m->state != MEAS_RUNNING) return;
    const Step *s = &kSteps[m->step];
    const u32 t = elapsed_ms(m->step_start_tick);
    if (s->measured && t >= s->skip_ms) {
        for (int i = 0; i < 2; i++) {
            if (!use[i]) continue;
            const float x = (float)st[i].x / (float)JOYSTICK_MAX;
            const float y = (float)st[i].y / (float)JOYSTICK_MAX;
            const float mag = sqrtf(x * x + y * y);
            if (mag > m->max_mag[i]) m->max_mag[i] = mag;
            m->sum_x[i] += x;
            m->sum_y[i] += y;
            m->samples[i]++;
            if (st[i].x != 0 || st[i].y != 0) m->moving[i]++;
        }
    }
    if (t >= s->duration_ms) {
        m->step++;
        m->step_start_tick = armGetSystemTick();
        if (m->step >= N_STEPS) {
            m->step = N_STEPS - 1;
            m->state = MEAS_DONE;
        }
    }
}

const char *measure_prompt(const Measure *m) {
    return m->state == MEAS_RUNNING ? kSteps[m->step].text : "";
}

float measure_progress(const Measure *m) {
    if (m->state == MEAS_DONE) return 1.0f;
    if (m->state != MEAS_RUNNING) return 0.0f;
    u32 total = 0, done = 0;
    for (int i = 0; i < N_STEPS; i++) {
        total += kSteps[i].duration_ms;
        if (i < m->step) done += kSteps[i].duration_ms;
    }
    u32 t = elapsed_ms(m->step_start_tick);
    if (t > kSteps[m->step].duration_ms) t = kSteps[m->step].duration_ms;
    return (float)(done + t) / (float)total;
}

float measure_worst(const Measure *m, const bool use[2]) {
    float w = 0.0f;
    for (int i = 0; i < 2; i++)
        if (use[i] && m->max_mag[i] > w) w = m->max_mag[i];
    return w > 1.0f ? 1.0f : w;
}
