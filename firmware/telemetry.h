/*
 * Telemetry: one fixed size record per period, a ring buffer that holds the
 * newest records, and a replay that walks them back in order.
 *
 * A record holds integers, not floats. A float log cannot show its own
 * quantisation, and a record that carries mA, 0.01 V and 0.1 C is small enough
 * to send over a serial link unchanged. The limits are +-32.767 A, 327.67 V and
 * 0 to 1000 on a duty of one.
 *
 * The ring buffer is the recorder. It holds the newest N records and counts
 * the ones it overwrote, so a caller can see that a window was too short. The
 * oldest record is index 0, so a replay reads a window in the order it
 * happened, whatever the buffer did inside.
 *
 * The replay is the analysis of a window: how many records, the first and last
 * record that carries a fault bit, which bits, and the peak current and speed.
 * It does not run the control code again. It answers the question the log is
 * for: did the drive stop, when, and with which fault.
 *
 * None of this touches the hardware. The drive fills the record and pushes it.
 */
#ifndef BLDC_TELEMETRY_H
#define BLDC_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

/* What the record carries besides the measurements. */
typedef enum {
    TELEMETRY_AT_LIMIT = 1u << 0, /* the speed loop asked for the current limit */
    TELEMETRY_PWM_ON = 1u << 1,   /* the outputs were enabled this period */
    TELEMETRY_CLIPPED = 1u << 2   /* the voltage vector hit the linear limit */
} telemetry_flags_t;

typedef struct {
    int16_t ia_ma;     /* A * 1000 */
    int16_t ib_ma;     /* A * 1000 */
    int16_t ic_ma;     /* A * 1000 */
    int16_t iq_ma;     /* A * 1000, the current demand on the q axis */
    int16_t speed_rpm; /* rpm, mechanical, from the angle */
    int16_t vbus_cv;   /* V * 100, so 1950 is 19.50 V */
    int16_t temp_c10;  /* C * 10 */
    int16_t duty_a_pm; /* per mille, 500 is 0.500 */
    int16_t duty_b_pm;
    int16_t duty_c_pm;
    uint8_t mode;    /* drive_mode_t as a number: 0 idle, 1 running, 2 fault */
    uint8_t faults;  /* protect_fault_t bits, latched, at the end of the period */
    uint8_t flags;   /* telemetry_flags_t */
    uint8_t reserved;
} telemetry_frame_t;

/* Fill a record from one period. Out of range values clamp, a NaN becomes 0. */
void telemetry_frame_fill(telemetry_frame_t *frame, const float current[3],
                          float iq_a, float speed_rpm, float vbus_v,
                          float temp_c, const float duty[3], uint8_t mode,
                          uint32_t faults, uint8_t flags);

/*
 * A ring buffer over storage that the caller owns. No allocation, so the same
 * code runs on the board and on the laptop.
 */
typedef struct {
    telemetry_frame_t *frames;
    uint16_t capacity;
    uint16_t head;    /* the next slot to write */
    uint16_t count;   /* records held, at most capacity */
    uint32_t dropped; /* records overwritten since the last clear */
} recorder_t;

/* Point the recorder at storage. A capacity of zero makes it hold nothing. */
void recorder_init(recorder_t *recorder, telemetry_frame_t *frames,
                   uint16_t capacity);

/* Store one record. When the buffer is full the oldest record is overwritten. */
bool recorder_push(recorder_t *recorder, const telemetry_frame_t *frame);

/* Forget the records and the drop count, keep the storage. */
void recorder_clear(recorder_t *recorder);

uint16_t recorder_count(const recorder_t *recorder);

/* Records lost to the overwrite since the last clear. */
uint32_t recorder_dropped(const recorder_t *recorder);

bool recorder_full(const recorder_t *recorder);

/* Index 0 is the oldest record. NULL when the index is past the count. */
const telemetry_frame_t *recorder_at(const recorder_t *recorder,
                                     uint16_t index);

typedef struct {
    const recorder_t *recorder;
    uint16_t index;
} replay_t;

/* Start at the oldest record. */
void replay_start(replay_t *replay, const recorder_t *recorder);

/* Copy the next record, oldest first. False at the end of the window. */
bool replay_next(replay_t *replay, telemetry_frame_t *frame);

/* What a window says about the fault. */
typedef struct {
    uint16_t frames;           /* records in the window */
    uint16_t first_fault_index; /* 0xffff when no record has a fault bit */
    uint16_t last_fault_index;  /* 0xffff when no record has a fault bit */
    uint8_t first_fault;        /* the latch bits at the first fault record */
    uint8_t last_fault;         /* the latch bits at the last fault record */
    int16_t peak_current_ma;    /* largest of the three phase currents */
    int16_t peak_speed_rpm;     /* largest absolute speed */
} replay_summary_t;

/* Walk the window and fill the summary. */
void replay_summary(const recorder_t *recorder, replay_summary_t *summary);

#endif /* BLDC_TELEMETRY_H */
