/*
 * Three hall sensors to an electrical angle.
 *
 * The halls are 120 degrees apart and change every 60 electrical degrees, so a
 * hall read gives the angle only to the middle of a 60 degree sector. That is
 * plenty for a start up check and for a coarse speed, and it is not enough for
 * a field oriented current loop, which needs the angle to a few degrees. The
 * loop uses the encoder; the halls give the sector the encoder angle must be
 * in.
 *
 * The table in hall.c is one particular order of the six states. Another motor
 * wires the halls differently, so the order is a property of the motor and the
 * board, not of the maths: swap two hall wires and the table changes.
 *
 * One offset, in rad, absorbs the mounting error between the hall edge and the
 * zero of the electrical angle. It is the mean error, not the 60 degree
 * quantisation, which no offset can remove.
 */
#ifndef BLDC_HALL_H
#define BLDC_HALL_H

#include <stdbool.h>
#include <stdint.h>

/* True for a state that one of the six positions can make: 1 to 6. */
bool hall_state_valid(uint8_t halls);

/* Electrical angle of the middle of the sector, in rad, 0 to 2 pi. */
float hall_angle(uint8_t halls);

/* Same, with the mounting offset taken out and the result wrapped. */
float hall_angle_with_offset(uint8_t halls, float offset_rad);

/* The hall state that a given electrical angle makes. The simulator uses this
 * to drive the hall pins from the plant angle. */
uint8_t hall_state_from_angle(float theta_elec);

#endif /* BLDC_HALL_H */
