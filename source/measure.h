// measure.h: guided drift measurement (release, spin, release...) on the stick output.
#pragma once
#include <stdbool.h>
#include <switch.h>

typedef enum { MEAS_IDLE, MEAS_RUNNING, MEAS_DONE } MeasState;

typedef struct {
    MeasState state;
    int step;
    u64 step_start_tick;
    float max_mag[2];      // largest deflection while released, 0..1 of full scale
    double sum_x[2], sum_y[2];
    u32 samples[2];
    u32 moving[2];         // released samples that were not exactly centered
} Measure;

void measure_start(Measure *m);
/** Feeds one frame. use[i] says whether stick i belongs to the controller. */
void measure_update(Measure *m, const HidAnalogStickState st[2], const bool use[2]);
/** Text telling the user what to do now (empty when idle). */
const char *measure_prompt(const Measure *m);
/** 0..1 progress of the whole sequence. */
float measure_progress(const Measure *m);
/** Largest released deflection over the sticks in use, 0..1. */
float measure_worst(const Measure *m, const bool use[2]);
