/* Browser harness for the BLDC Drive firmware. Build with demo/build_wasm.sh. */
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "drive.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "protect.h"
#include "current_loop.h"
#include "speed_loop.h"

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
static drive_t g_drive;

static protect_limits_t make_limits(void) {
    protect_limits_t l;
    l.overcurrent_a = PROTECT_OVERCURRENT_A;
    l.overvoltage_v = PROTECT_OVERVOLTAGE_V;
    l.overvoltage_clear_v = PROTECT_OVERVOLTAGE_CLEAR_V;
    l.undervoltage_v = PROTECT_UNDERVOLTAGE_V;
    l.undervoltage_clear_v = PROTECT_UNDERVOLTAGE_CLEAR_V;
    l.overtemperature_c = PROTECT_OVERTEMP_C;
    l.overtemperature_clear_c = PROTECT_OVERTEMP_CLEAR_C;
    l.stall_rpm = PROTECT_STALL_RPM;
    l.overcurrent_ms = (uint32_t)PROTECT_OVERCURRENT_MS;
    l.stall_ms = (uint32_t)PROTECT_STALL_MS;
    return l;
}

static drive_config_t make_config(int comp, uint32_t dead_ns) {
    drive_config_t c;
    current_loop_gains(PHASE_R_OHM, PHASE_L_H, CURRENT_LOOP_HZ, &c.current_kp, &c.current_ki);
    speed_loop_gains(INERTIA_KG_M2, KT_NM_PER_A, SPEED_LOOP_BW_HZ, &c.speed_kp, &c.speed_ki);
    c.current_limit_a = CURRENT_LIMIT_A;
    c.pole_pairs = POLE_PAIRS;
    c.pwm_hz = PWM_HZ;
    c.speed_hz = SPEED_LOOP_HZ;
    c.dead_time_ns = dead_ns;
    c.dead_time_comp = comp != 0;
    c.limits = make_limits();
    return c;
}

void bldc_reset(float target_rpm, float load_nm, float vbus, int comp, int dead_ns) {
    sim_reset();
    sim_set_dead_time_ns((uint32_t)dead_ns);
    sim_set_load_nm(load_nm);
    sim_set_vbus(vbus);
    drive_config_t c = make_config(comp, (uint32_t)dead_ns);
    drive_init(&g_drive, &c, NULL);
    drive_set_speed_rpm(&g_drive, target_rpm);
    drive_start(&g_drive);
}

void bldc_set_speed(float target_rpm) { drive_set_speed_rpm(&g_drive, target_rpm); }
void bldc_set_load(float load_nm) { sim_set_load_nm(load_nm); }
void bldc_set_vbus(float vbus) { sim_set_vbus(vbus); }
int bldc_clear_start(void) {
    drive_clear(&g_drive);
    for (uint32_t k = 0; k < 1200u; k++) { (void)drive_step(&g_drive); sim_advance_us(PERIOD_US); }
    return drive_start(&g_drive) ? 1 : 0;
}
int bldc_step(int periods) {
    for (int i = 0; i < periods; i++) {
        (void)drive_step(&g_drive);
        sim_advance_us(PERIOD_US);
    }
    return (int)drive_mode(&g_drive);
}
int bldc_mode(void) { return (int)g_drive.mode; }
int bldc_fault(void) { return (int)drive_fault(&g_drive); }
int bldc_pwm_on(void) { return drive_pwm_on(&g_drive) ? 1 : 0; }
int bldc_period(void) { return (int)g_drive.period; }
float bldc_speed_rpm(void) { return drive_speed_rpm(&g_drive); }
float bldc_target_rpm(void) { return g_drive.speed_ref_rad_s * 60.0f / 6.28318530717958647692f; }
float bldc_iq_a(void) { return drive_iq_a(&g_drive); }
float bldc_ia(void) { return sim_get_state().ia; }
float bldc_ib(void) { return sim_get_state().ib; }
float bldc_ic(void) { return sim_get_state().ic; }
float bldc_vbus(void) { return sim_get_state().vbus; }
