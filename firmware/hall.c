#include "hall.h"

#include <math.h>
#include <stddef.h>

#define TWO_PI_F 6.28318530717958647692f
#define PI_F 3.14159265358979323846f
#define SECTOR_RAD (PI_F / 3.0f)
#define THREE_OVER_PI_F 0.9549296585513720f

/*
 * One state per 60 degree sector, for halls 120 degrees apart. Consecutive
 * states differ in one bit, which is what a Gray coded hall set does.
 * Bit 0 is phase a, bit 1 is phase b, bit 2 is phase c.
 */
static const uint8_t SECTOR_HALLS[6] = {5u, 4u, 6u, 2u, 3u, 1u};

/* The inverse of the table above, indexed by the state. */
static const int8_t HALL_SECTOR[8] = {-1, 5, 3, 4, 1, 0, 2, -1};

bool hall_state_valid(uint8_t halls)
{
    return halls >= 1u && halls <= 6u;
}

float hall_angle(uint8_t halls)
{
    if (!hall_state_valid(halls)) {
        return 0.0f;
    }
    const int8_t sector = HALL_SECTOR[halls & 7u];
    return ((float)sector + 0.5f) * SECTOR_RAD;
}

float hall_angle_with_offset(uint8_t halls, float offset_rad)
{
    float angle = hall_angle(halls) - offset_rad;
    if (angle < 0.0f || angle >= TWO_PI_F) {
        angle = fmodf(angle, TWO_PI_F);
        if (angle < 0.0f) {
            angle += TWO_PI_F;
        }
    }
    return angle;
}

uint8_t hall_state_from_angle(float theta_elec)
{
    float theta = fmodf(theta_elec, TWO_PI_F);
    if (theta < 0.0f) {
        theta += TWO_PI_F;
    }
    uint32_t sector = (uint32_t)(theta * THREE_OVER_PI_F);
    if (sector > 5u) {
        sector = 5u;
    }
    return SECTOR_HALLS[sector];
}
