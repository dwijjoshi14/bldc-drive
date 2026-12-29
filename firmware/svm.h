/*
 * Space vector modulation.
 *
 * Three duties drive three legs. The motor neutral floats, so only the
 * difference between a duty and the mean of the three duties reaches the
 * phases. These functions work in the stationary alpha-beta frame: one voltage
 * vector in, three duties out, and the inverse.
 *
 * The duties carry a common offset that centres the highest and the lowest
 * duty inside 0 to 1. That offset does not change the phase voltages. It is
 * the third harmonic injection that lifts the linear limit from vbus / 2 to
 * vbus / sqrt(3).
 *
 * Pure functions: no state, hardware access only through the HAL, no floating point beyond what the
 * target does in single precision.
 */
#ifndef BLDC_SVM_H
#define BLDC_SVM_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Largest peak phase voltage that the inverter can make without distortion, in
 * V. Equal to vbus / sqrt(3). Above this value the voltage vector is scaled
 * down and the flag `clipped` is set.
 */
float svm_linear_limit(float vbus);

/*
 * Voltage vector in V (peak phase volts, alpha and beta) to three high side
 * duties in 0 to 1. If the vector is longer than the linear limit, the output
 * is the limit in the same direction and *clipped is true. clipped may be NULL.
 */
void svm_duties(float valpha, float vbeta, float vbus, float duty[3],
                bool *clipped);

/*
 * Duties back to volt-seconds: the alpha and beta of the phase voltage that the
 * three duties produce against the floating neutral. This is the inverse of
 * svm_duties below the limit.
 */
void svm_volt_seconds(const float duty[3], float vbus, float *valpha,
                      float *vbeta);

/* The mean of the three duties. The floating neutral sits at this level. */
float svm_neutral(const float duty[3]);

/*
 * Dead time voltage per phase, in V, with the common part removed.
 *
 * During the dead time neither gate is on and the phase current picks the rail
 * through a diode. The high side is on for dead_time_ns less than the duty asks,
 * so the phase loses vbus * dead_time_ns * pwm_hz volts when the current is
 * positive and gains the same when it is negative.
 *
 * The three losses share a common part. The floating neutral absorbs that part,
 * so it is removed here: the sum of out[] is zero, and only the line to line
 * error remains. This is the error a current loop has to compensate.
 */
void svm_dead_time_volts(const float currents[3], float vbus,
                         uint32_t dead_time_ns, uint32_t pwm_hz, float out[3]);

#endif /* BLDC_SVM_H */
