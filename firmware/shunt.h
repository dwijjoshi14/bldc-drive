/*
 * Three shunt current reconstruction.
 *
 * Each leg has a shunt in series with its low side switch. The shunt carries
 * the phase current only while that low side is on. With a centre aligned
 * carrier the high side of a leg is on for duty * T in the middle of the
 * period, so the low side is on at the edges, for (1 - duty) * T / 2 on each
 * side of the middle.
 *
 * The amplifier and the ADC need a minimum time to settle, so a leg whose duty
 * is close to one has too short a window at the edge to measure. That leg is
 * skipped. Two good legs are enough: the neutral floats, so the third current
 * is minus the sum of the other two.
 *
 * These functions are pure: no state, and hardware access only through the HAL.
 */
#ifndef BLDC_SHUNT_H
#define BLDC_SHUNT_H

#include <stdbool.h>
#include <stdint.h>

/* One set of phase currents, with a record of which ones were measured. */
typedef struct {
    float phase[3];   /* A, positive into the motor */
    uint8_t measured; /* bit k is set when phase k came from its own shunt */
    bool complete;    /* true when all three currents are known this period */
} shunt_frame_t;

/*
 * Largest duty that still leaves the low side on for min_on_ns at each edge of
 * the period. Above this duty the window is too short to measure.
 */
float shunt_max_duty(float min_on_ns, uint32_t pwm_hz);

/* True when a leg at this duty has a long enough low side window. */
bool shunt_window_ok(float duty, float min_on_ns, uint32_t pwm_hz);

/*
 * Rebuild the three phase currents from the shunt readings.
 *
 * raw[] is what the ADC read on each shunt, in A. duty[] is the duty that the
 * period ran at, so the low side windows are known. frame carries the last good
 * values: with fewer than two good legs the phase currents are left as they
 * were and frame.complete becomes false, which is the hold a real drive does
 * for that period.
 */
void shunt_reconstruct(const float raw[3], const float duty[3],
                       float min_on_ns, uint32_t pwm_hz, shunt_frame_t *frame);

#endif /* BLDC_SHUNT_H */
