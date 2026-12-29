/*
 * Protection tests: one per condition, the latch, and a normal run.
 *
 * The thresholds come from params/motor.json, the same numbers the firmware
 * gets. The plant is the stage 1 to stage 4 model. The last test runs the whole
 * cascade and checks that protection stays quiet when nothing is wrong.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "current_loop.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "protect.h"
#include "speed_loop.h"
#include "tests.h"

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
#define STEP_S (1.0f / (float)PWM_HZ)
#define TWO_PI_TEST_F 6.28318530717958647692f
#define RPM_TO_RAD_S (TWO_PI_TEST_F / 60.0f)
#define OC_TRIP_PERIODS (((uint32_t)PROTECT_OVERCURRENT_MS * 1000u) / PERIOD_US)
#define STALL_TRIP_PERIODS (((uint32_t)PROTECT_STALL_MS * 1000u) / PERIOD_US)

static protect_limits_t make_limits(void)
{
    protect_limits_t limits;
    limits.overcurrent_a = PROTECT_OVERCURRENT_A;
    limits.overvoltage_v = PROTECT_OVERVOLTAGE_V;
    limits.overvoltage_clear_v = PROTECT_OVERVOLTAGE_CLEAR_V;
    limits.undervoltage_v = PROTECT_UNDERVOLTAGE_V;
    limits.undervoltage_clear_v = PROTECT_UNDERVOLTAGE_CLEAR_V;
    limits.overtemperature_c = PROTECT_OVERTEMP_C;
    limits.overtemperature_clear_c = PROTECT_OVERTEMP_CLEAR_C;
    limits.stall_rpm = PROTECT_STALL_RPM;
    limits.overcurrent_ms = (uint32_t)PROTECT_OVERCURRENT_MS;
    limits.stall_ms = (uint32_t)PROTECT_STALL_MS;
    return limits;
}

static protect_t make_protect(void)
{
    const protect_limits_t limits = make_limits();
    protect_t protect;
    protect_init(&protect, &limits, PERIOD_US);
    return protect;
}

/*
 * Overcurrent: a peak above the limit has to hold for the time, and a peak at
 * the 5 A current limit never trips.
 */
int protect_trips_on_overcurrent(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    const float at_limit[3] = {5.0f, -2.5f, -2.5f};
    const float over[3] = {7.0f, -3.0f, -4.0f};

    protect_t p = make_protect();
    for (uint32_t k = 0u; k < 4000u; k++) {
        if (protect_step(&p, at_limit, BUS_NOMINAL_V, 25.0f, 0.0f, false)) {
            printf("FAIL: 5 A tripped, peak limit %.1f A\n",
                   (double)PROTECT_OVERCURRENT_A);
            return 1;
        }
    }

    /* One period over the limit is not enough. */
    protect_step(&p, over, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    CHECK(!protect_tripped(&p));

    /* One period under it clears the count, so it starts again from zero. */
    protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    for (uint32_t k = 0u; k + 1u < OC_TRIP_PERIODS; k++) {
        protect_step(&p, over, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    }
    CHECK(!protect_tripped(&p));
    printf("peak 7 A on a %.1f A limit: not tripped after %u periods, then ",
           (double)PROTECT_OVERCURRENT_A, (unsigned)(OC_TRIP_PERIODS - 1u));

    protect_step(&p, over, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    printf("latched 0x%02x after %u periods (%.1f ms)\n",
           (unsigned)protect_latched(&p), (unsigned)OC_TRIP_PERIODS,
           (double)PROTECT_OVERCURRENT_MS);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERCURRENT);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_OVERCURRENT);
    return 0;
}

/* Overvoltage: a trip value and a clear value, and the gap holds the fault. */
int protect_trips_on_overvoltage(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    protect_t p = make_protect();

    /* Inside the gap, no latch, so no trip. */
    protect_step(&p, zero, 23.0f, 25.0f, 0.0f, false);
    CHECK(!protect_tripped(&p));

    protect_step(&p, zero, 25.0f, 25.0f, 0.0f, false);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERVOLTAGE);

    /* Back inside the gap: still present, because it has not cleared. */
    for (uint32_t k = 0u; k < 200u; k++) {
        protect_step(&p, zero, 23.0f, 25.0f, 0.0f, false);
    }
    printf("overvoltage: tripped at 25.0 V, %.1f V is inside the %.1f V clear "
           "band, present 0x%02x\n",
           (double)PROTECT_OVERVOLTAGE_V, (double)PROTECT_OVERVOLTAGE_CLEAR_V,
           (unsigned)protect_present(&p));
    CHECK(protect_present(&p) == (uint32_t)PROTECT_OVERVOLTAGE);
    CHECK(!protect_clear(&p));

    /* Below the clear value it goes away. */
    protect_step(&p, zero, 22.5f, 25.0f, 0.0f, false);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_NONE);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERVOLTAGE);
    CHECK(protect_clear(&p));
    CHECK(!protect_tripped(&p));
    return 0;
}

/* Undervoltage: a sag trips at once, and 17.0 V is not enough to clear it. */
int protect_trips_on_undervoltage(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    protect_t p = make_protect();

    protect_step(&p, zero, 17.0f, 25.0f, 0.0f, false);
    CHECK(!protect_tripped(&p));

    protect_step(&p, zero, 15.0f, 25.0f, 0.0f, false);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_UNDERVOLTAGE);

    protect_step(&p, zero, 17.0f, 25.0f, 0.0f, false);
    printf("undervoltage: tripped at 15.0 V, 17.0 V is inside the %.1f V clear "
           "band, present 0x%02x\n",
           (double)PROTECT_UNDERVOLTAGE_CLEAR_V,
           (unsigned)protect_present(&p));
    CHECK(protect_present(&p) == (uint32_t)PROTECT_UNDERVOLTAGE);
    CHECK(!protect_clear(&p));

    protect_step(&p, zero, 18.0f, 25.0f, 0.0f, false);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_NONE);
    CHECK(protect_clear(&p));
    CHECK(!protect_tripped(&p));
    return 0;
}

/* Overtemperature: the NTC trips at 90 C and clears at 75 C. */
int protect_trips_on_overtemperature(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    protect_t p = make_protect();

    protect_step(&p, zero, BUS_NOMINAL_V, 80.0f, 0.0f, false);
    CHECK(!protect_tripped(&p));

    protect_step(&p, zero, BUS_NOMINAL_V, 95.0f, 0.0f, false);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERTEMP);

    for (uint32_t k = 0u; k < 4000u; k++) {
        protect_step(&p, zero, BUS_NOMINAL_V, 80.0f, 0.0f, false);
    }
    printf("overtemperature: tripped at 95 C, held at 80 C with a %.1f C clear "
           "value, present 0x%02x\n",
           (double)PROTECT_OVERTEMP_CLEAR_C, (unsigned)protect_present(&p));
    CHECK(protect_present(&p) == (uint32_t)PROTECT_OVERTEMP);
    CHECK(!protect_clear(&p));

    protect_step(&p, zero, BUS_NOMINAL_V, 70.0f, 0.0f, false);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_NONE);
    CHECK(protect_clear(&p));
    return 0;
}

/*
 * Stall: full current demand and no rotation for the time. Full current with
 * rotation is an acceleration, and no current demand is a held standstill.
 */
int protect_trips_on_stall(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    protect_t p = make_protect();

    for (uint32_t k = 0u; k + 1u < STALL_TRIP_PERIODS; k++) {
        protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 10.0f, true);
    }
    CHECK(!protect_tripped(&p));

    protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 10.0f, true);
    printf("stall: 10 rpm at full demand for %u periods (%.0f ms), latched "
           "0x%02x\n",
           (unsigned)STALL_TRIP_PERIODS, (double)PROTECT_STALL_MS,
           (unsigned)protect_latched(&p));
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_STALL);

    /* Turning again takes the condition away, so the latch can be cleared. */
    protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 1000.0f, true);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_NONE);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_STALL);
    CHECK(protect_clear(&p));

    /* A full current demand that turns the shaft is not a stall. */
    protect_reset(&p);
    for (uint32_t k = 0u; k < 2u * STALL_TRIP_PERIODS; k++) {
        if (protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 1000.0f, true)) {
            printf("FAIL: 1000 rpm at full demand tripped\n");
            return 1;
        }
    }

    /* A held standstill with no demand is not a stall either. */
    protect_reset(&p);
    for (uint32_t k = 0u; k < 2u * STALL_TRIP_PERIODS; k++) {
        if (protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 0.0f, false)) {
            printf("FAIL: idle at standstill tripped\n");
            return 1;
        }
    }
    CHECK(!protect_tripped(&p));
    return 0;
}

/* The latch stays after the measurement returns to normal, until it is clear. */
int protect_latch_holds_until_clear(void)
{
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    const float over[3] = {9.0f, -4.5f, -4.5f};
    protect_t p = make_protect();

    for (uint32_t k = 0u; k < OC_TRIP_PERIODS; k++) {
        protect_step(&p, over, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    }
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERCURRENT);

    /* A second of clean operation must not wipe the latch. */
    for (uint32_t k = 0u; k < 20000u; k++) {
        protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    }
    printf("after a trip and 1000 ms of 0 A: latched 0x%02x, present 0x%02x\n",
           (unsigned)protect_latched(&p), (unsigned)protect_present(&p));
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERCURRENT);
    CHECK(protect_present(&p) == (uint32_t)PROTECT_NONE);
    CHECK(protect_clear(&p));
    CHECK(!protect_tripped(&p));

    /* A condition still raised blocks the clear. */
    protect_step(&p, zero, 25.0f, 25.0f, 0.0f, false);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERVOLTAGE);
    const bool cleared = protect_clear(&p);
    printf("clear with a 25.0 V bus: returned %d, latched 0x%02x\n", (int)cleared,
           (unsigned)protect_latched(&p));
    CHECK(!cleared);
    CHECK(protect_latched(&p) == (uint32_t)PROTECT_OVERVOLTAGE);

    protect_step(&p, zero, BUS_NOMINAL_V, 25.0f, 0.0f, false);
    CHECK(protect_clear(&p));
    CHECK(!protect_tripped(&p));
    return 0;
}

/*
 * The cascade of stage 4, with protection on every period. A 1000 rpm step and a
 * load step pull 5 A at the start. Nothing here may trip.
 */
int protect_holds_a_normal_run(void)
{
    const float ref = 1000.0f * RPM_TO_RAD_S;

    current_loop_t cl;
    float kp = 0.0f;
    float ki = 0.0f;
    current_loop_gains(PHASE_R_OHM, PHASE_L_H, CURRENT_LOOP_HZ, &kp, &ki);
    current_loop_init(&cl, kp, ki, STEP_S);
    current_loop_set_dead_time(&cl, DEAD_TIME_NS, PWM_HZ, true);

    speed_loop_t sl;
    speed_loop_gains(INERTIA_KG_M2, KT_NM_PER_A, SPEED_LOOP_BW_HZ, &kp, &ki);
    speed_loop_init(&sl, kp, ki, 1.0f / (float)SPEED_LOOP_HZ, CURRENT_LIMIT_A);

    protect_t p = make_protect();

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    const uint32_t tick = (uint32_t)PWM_HZ / (uint32_t)SPEED_LOOP_HZ;
    const uint32_t total = 4000u;
    float duty[3] = {0.5f, 0.5f, 0.5f};
    float theta_prev = hal_read_angle();
    float iq_ref = 0.0f;
    float peak_current = 0.0f;
    float peak_demand = 0.0f;
    float peak_speed = 0.0f;
    uint32_t limited = 0u;

    for (uint32_t k = 0u; k < total; k++) {
        if (k == 2000u) {
            sim_set_load_nm(0.02f);
        }
        if (k % tick == 0u) {
            const float theta = hal_read_angle();
            const float speed = speed_from_angle(theta_prev, theta,
                                                 1.0f / (float)SPEED_LOOP_HZ,
                                                 POLE_PAIRS);
            theta_prev = theta;
            if (speed_loop_step(&sl, ref, speed, &iq_ref)) {
                limited++;
            }
        }

        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        current_loop_step(&cl, 0.0f, iq_ref, cur, hal_read_angle(),
                          hal_read_vbus(), duty);
        hal_pwm_set(duty[0], duty[1], duty[2]);

        const float peak = fmaxf(fabsf(ia), fmaxf(fabsf(ib), fabsf(ic)));
        if (peak > peak_current) {
            peak_current = peak;
        }
        if (fabsf(iq_ref) > peak_demand) {
            peak_demand = fabsf(iq_ref);
        }
        const float rpm = sim_get_state().omega_mech / RPM_TO_RAD_S;
        if (rpm > peak_speed) {
            peak_speed = rpm;
        }

        const bool at_limit = fabsf(iq_ref) >= CURRENT_LIMIT_A - 1e-3f;
        if (protect_step(&p, cur, hal_read_vbus(), hal_read_temp(), rpm,
                         at_limit)) {
            printf("FAIL: tripped at period %u, latched 0x%02x, %.1f rpm\n",
                   (unsigned)k, (unsigned)protect_latched(&p), (double)rpm);
            return 1;
        }

        sim_advance_us(PERIOD_US);
    }

    printf("1000 rpm step then 0.02 N m of load, 200 ms, protection on each "
           "period:\n");
    printf("peak phase current %.2f A of a %.1f A trip, peak demand %.2f A, "
           "peak speed %.1f rpm, %u limited ticks, latched 0x%02x\n",
           (double)peak_current, (double)PROTECT_OVERCURRENT_A,
           (double)peak_demand, (double)peak_speed, (unsigned)limited,
           (unsigned)protect_latched(&p));

    CHECK(!protect_tripped(&p));
    CHECK(peak_current < PROTECT_OVERCURRENT_A);
    CHECK(limited > 0u);
    return 0;
}
