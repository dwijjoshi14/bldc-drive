#!/usr/bin/env sh
# Rebuild firmware.wasm from the real firmware and simulator HAL.
# Needs Zig 0.13 or newer on PATH (zig cc can target wasm32-wasi out of the box).
set -eu
cd "$(dirname "$0")/.."
zig cc -target wasm32-wasi -Os -I firmware -I sim \
  demo/harness.c \
  firmware/svm.c firmware/shunt.c firmware/current_loop.c firmware/hall.c \
  firmware/speed_loop.c firmware/position_loop.c firmware/protect.c \
  firmware/telemetry.c firmware/drive.c sim/hal_sim.c \
  -Wl,--no-entry -Wl,--strip-all \
  -Wl,--export=bldc_reset -Wl,--export=bldc_set_speed -Wl,--export=bldc_set_load \
  -Wl,--export=bldc_set_vbus -Wl,--export=bldc_clear_start -Wl,--export=bldc_step \
  -Wl,--export=bldc_mode -Wl,--export=bldc_fault -Wl,--export=bldc_pwm_on \
  -Wl,--export=bldc_period -Wl,--export=bldc_speed_rpm -Wl,--export=bldc_target_rpm \
  -Wl,--export=bldc_iq_a -Wl,--export=bldc_ia -Wl,--export=bldc_ib \
  -Wl,--export=bldc_ic -Wl,--export=bldc_vbus \
  -Wl,--export-memory -o demo/firmware.wasm
echo "built demo/firmware.wasm"
