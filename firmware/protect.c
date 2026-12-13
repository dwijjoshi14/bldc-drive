#include "protect.h"

#include <math.h>
#include <stddef.h>

/* A time of zero or less still needs one period to compare against. */
static uint32_t periods_for_ms(uint32_t ms, uint32_t period_us)
{
    const uint32_t periods = (ms * 1000u) / period_us;
    return (periods == 0u) ? 1u : periods;
}

void protect_init(protect_t *protect, const protect_limits_t *limits,
                  uint32_t period_us)
{
    if (protect == NULL || limits == NULL) {
        return;
    }
    protect->limits = *limits;
    protect->period_us = (period_us == 0u) ? 1u : period_us;
    protect->overcurrent_trip_periods =
        periods_for_ms(limits->overcurrent_ms, protect->period_us);
    protect->stall_trip_periods =
        periods_for_ms(limits->stall_ms, protect->period_us);
    protect_reset(protect);
}

void protect_reset(protect_t *protect)
{
    if (protect == NULL) {
        return;
    }
    protect->latched = (uint32_t)PROTECT_NONE;
    protect->present = (uint32_t)PROTECT_NONE;
    protect->overcurrent_periods = 0u;
    protect->stall_periods = 0u;
}

bool protect_step(protect_t *protect, const float current[3], float vbus,
                  float temp_c, float speed_rpm, bool demand_at_limit)
{
    if (protect == NULL) {
        return false;
    }
    const protect_limits_t *limits = &protect->limits;

    /*
     * Overcurrent: the largest phase current, held for the time. A current
     * that falls back takes the condition away, so the latch can be cleared.
     * The latch itself stays: that is what makes it a latch.
     */
    if (limits->overcurrent_a > 0.0f && current != NULL) {
        const float peak = fmaxf(fabsf(current[0]),
                                 fmaxf(fabsf(current[1]), fabsf(current[2])));
        if (peak > limits->overcurrent_a) {
            protect->overcurrent_periods++;
            if (protect->overcurrent_periods >=
                protect->overcurrent_trip_periods) {
                protect->present |= (uint32_t)PROTECT_OVERCURRENT;
            }
        } else {
            protect->overcurrent_periods = 0u;
            protect->present &= ~(uint32_t)PROTECT_OVERCURRENT;
        }
    } else {
        protect->overcurrent_periods = 0u;
        protect->present &= ~(uint32_t)PROTECT_OVERCURRENT;
    }

    /* Overvoltage: trip high, clear low. */
    if (limits->overvoltage_v > 0.0f) {
        if (vbus > limits->overvoltage_v) {
            protect->present |= (uint32_t)PROTECT_OVERVOLTAGE;
        } else if (vbus < limits->overvoltage_clear_v) {
            protect->present &= ~(uint32_t)PROTECT_OVERVOLTAGE;
        }
    }

    /* Undervoltage: trip low, clear high. */
    if (limits->undervoltage_v > 0.0f) {
        if (vbus < limits->undervoltage_v) {
            protect->present |= (uint32_t)PROTECT_UNDERVOLTAGE;
        } else if (vbus > limits->undervoltage_clear_v) {
            protect->present &= ~(uint32_t)PROTECT_UNDERVOLTAGE;
        }
    }

    /* Overtemperature: trip high, clear low, with the limits swapped here. */
    if (limits->overtemperature_c > 0.0f) {
        if (temp_c > limits->overtemperature_c) {
            protect->present |= (uint32_t)PROTECT_OVERTEMP;
        } else if (temp_c < limits->overtemperature_clear_c) {
            protect->present &= ~(uint32_t)PROTECT_OVERTEMP;
        }
    }

    /*
     * Stall: the speed loop asks for the current limit and the shaft does not
     * turn. Both parts are needed. Idle at standstill is not a stall.
     */
    if (limits->stall_rpm > 0.0f && demand_at_limit &&
        fabsf(speed_rpm) < limits->stall_rpm) {
        protect->stall_periods++;
        if (protect->stall_periods >= protect->stall_trip_periods) {
            protect->present |= (uint32_t)PROTECT_STALL;
        }
    } else {
        protect->stall_periods = 0u;
        protect->present &= ~(uint32_t)PROTECT_STALL;
    }

    protect->latched |= protect->present;
    return protect->latched != (uint32_t)PROTECT_NONE;
}

uint32_t protect_latched(const protect_t *protect)
{
    return (protect == NULL) ? (uint32_t)PROTECT_NONE : protect->latched;
}

uint32_t protect_present(const protect_t *protect)
{
    return (protect == NULL) ? (uint32_t)PROTECT_NONE : protect->present;
}

bool protect_tripped(const protect_t *protect)
{
    return protect_latched(protect) != (uint32_t)PROTECT_NONE;
}

bool protect_clear(protect_t *protect)
{
    if (protect == NULL) {
        return false;
    }
    if (protect->present != (uint32_t)PROTECT_NONE) {
        return false;
    }
    protect_reset(protect);
    return true;
}
