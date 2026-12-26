#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SIG_HOST_TEST 1
#include "signals.h"

static int g_pass = 0;

static void step_frames(SigState *st, SigInput *in, const SigConfig *cfg,
                        SigOutput *out, float total_ms, float dt_ms,
                        U *tick_count, U *tock_count, U *events_or) {
  int steps = (int)lroundf(total_ms / dt_ms);
  for (int i = 0; i < steps; i++) {
    in->now_ms += (U)lroundf(dt_ms);
    in->dt_ms = dt_ms;
    sigStep(st, in, cfg, out);
    if (out->tick.has_event) {
      if (out->tick.is_tick)
        (*tick_count)++;
      else
        (*tock_count)++;
    }
    if (events_or)
      *events_or |= out->sound_events;
  }
}

static void clear_edges(SigInput *in) {
  in->cmd_lane_left = 0;
  in->cmd_lane_right = 0;
  in->cmd_latch_left = 0;
  in->cmd_latch_right = 0;
  in->cmd_turn_cancel = 0;
  in->cmd_hazard_toggle = 0;
  in->cmd_lights_cycle = 0;
  in->cmd_highbeam_toggle = 0;
  in->cmd_wiper_cycle = 0;
  in->cmd_handbrake_toggle = 0;
  in->cmd_park_toggle = 0;
  in->cmd_ign_cycle = 0;
  in->cmd_check_left = 0;
  in->cmd_check_right = 0;
  in->cmd_check_rear = 0;
}

static void test_blink_cadence_1_5hz(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInit(&st);
  in.speed_ms = 10.0f;
  in.gear = 3;
  in.rpm = 2500.0f;

  in.cmd_latch_left = 1;
  in.now_ms = 1000;
  in.dt_ms = 10.0f;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);

  assert(out.turn_state == SIG_TURN_LEFT);
  assert(out.turn_mode == SIG_TMODE_LATCH);
  assert(out.lamp_turn_left == 1);
  assert(out.lamp_turn_right == 0);
  assert(out.tick.has_event && out.tick.is_tick == 1);
  assert(fabsf(out.tick.freq_hz - SIG_TICK_FREQ_HZ) < 0.01f);
  assert(out.haptic.triggered == 1);

  /* Run 4020 ms at 10 ms step -> strictly past 6 full cycles at 1.5 Hz (666.67 ms each). */
  U first_tock_ms = 0, second_tick_ms = 0;
  int seen_tock = 0, seen_tick2 = 0;
  U ticks = 1, tocks = 0;
  for (int i = 0; i < 402; i++) {
    in.now_ms += 10;
    in.dt_ms = 10.0f;
    sigStep(&st, &in, 0, &out);
    if (out.tick.has_event) {
      if (!out.tick.is_tick) {
        tocks++;
        if (!seen_tock) {
          seen_tock = 1;
          first_tock_ms = in.now_ms;
        }
      } else {
        ticks++;
        if (!seen_tick2) {
          seen_tick2 = 1;
          second_tick_ms = in.now_ms;
        }
      }
    }
  }
  assert(seen_tock && seen_tick2);
  /* Half period ~ 333 ms, full period ~ 667 ms. */
  assert(first_tock_ms >= 1330 && first_tock_ms <= 1350);
  assert(second_tick_ms >= 1660 && second_tick_ms <= 1680);
  assert(ticks == 7);
  assert(tocks == 6);
  assert(out.blink_cycle_count == 6);
  assert((out.packed_bits & 3u) == SIG_TURN_LEFT);
  g_pass++;
  printf("PASS test_blink_cadence_1_5hz (tock=%u tick2=%u ticks=%u tocks=%u)\n",
         first_tock_ms, second_tick_ms, ticks, tocks);
}

static void test_onetouch_3_flash_and_hold_latch(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInit(&st);
  in.speed_ms = 20.0f;
  in.gear = 4;
  in.rpm = 2600.0f;

  /* Short tap (100 ms < 280 ms) via turn_right_held -> 3 flashes then OFF. */
  in.turn_right_held = 1;
  U ticks = 0, tocks = 0, ev = 0;
  step_frames(&st, &in, 0, &out, 100.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_RIGHT);
  assert(out.turn_mode == SIG_TMODE_LANE);
  in.turn_right_held = 0;
  /* Advance 1950 ms (< 3*666.7 = 2000 ms): should still be on 3rd cycle. */
  step_frames(&st, &in, 0, &out, 1850.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_RIGHT);
  assert(out.lane_flashes_left == 1);
  /* Advance another 120 ms (total 2070 ms): must auto-cancel after 3 flashes. */
  step_frames(&st, &in, 0, &out, 120.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_OFF);
  assert(out.turn_mode == SIG_TMODE_NONE);
  assert(out.lamp_turn_right == 0);
  assert(ticks == 3 && tocks == 3);

  /* Hold >= 280 ms promotes lane-change to full LATCH and stays on past 3 flashes. */
  in.turn_left_held = 1;
  step_frames(&st, &in, 0, &out, 350.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_LEFT);
  assert(out.turn_mode == SIG_TMODE_LATCH);
  in.turn_left_held = 0;
  step_frames(&st, &in, 0, &out, 2500.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_LEFT);
  assert(out.turn_mode == SIG_TMODE_LATCH);

  /* Pressing same direction again cancels immediately. */
  in.turn_left_held = 1;
  step_frames(&st, &in, 0, &out, 20.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_OFF);
  assert(ev & SIG_EVT_CANCEL_CLICK);

  g_pass++;
  printf("PASS test_onetouch_3_flash_and_hold_latch\n");
}

static void test_autocancel_turn_and_stationary_guard(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInit(&st);
  in.gear = 2;
  in.rpm = 1800.0f;

  /* 1. Stationary at intersection with wheel turned -> MUST NOT cancel. */
  in.speed_ms = 0.0f;
  in.cmd_latch_left = 1;
  in.steer_left = 0.5f;
  in.now_ms = 10;
  in.dt_ms = 10.0f;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  U ticks = 0, tocks = 0, ev = 0;
  step_frames(&st, &in, 0, &out, 1500.0f, 10.0f, &ticks, &tocks, &ev);
  in.steer_left = 0.0f;
  step_frames(&st, &in, 0, &out, 1000.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_LEFT);

  /* 2. Now drive into a left turn (steer + yaw positive = left). */
  in.speed_ms = 8.0f;
  in.steer_left = 0.45f;
  in.yaw_rate_left = 0.45f;
  step_frames(&st, &in, 0, &out, 600.0f, 10.0f, &ticks, &tocks, &ev);
  assert(st.turn_armed == 1);
  assert(out.turn_state == SIG_TURN_LEFT);

  /* 3. Straighten out -> should auto-cancel after cancel hold (~220 ms). */
  in.steer_left = 0.0f;
  in.yaw_rate_left = 0.0f;
  ev = 0;
  step_frames(&st, &in, 0, &out, 500.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_OFF);
  assert(ev & SIG_EVT_CANCEL_CLICK);

  /* 4. Right turn mechanical counter-steer cancel. */
  in.cmd_latch_right = 1;
  in.dt_ms = 10.0f;
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  in.steer_left = -0.35f;
  in.yaw_rate_left = -0.35f;
  step_frames(&st, &in, 0, &out, 650.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_RIGHT);
  /* Brief counter-steer past center (+0.30 left). */
  in.steer_left = 0.30f;
  in.yaw_rate_left = 0.10f;
  ev = 0;
  step_frames(&st, &in, 0, &out, 200.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.turn_state == SIG_TURN_OFF);
  assert(ev & SIG_EVT_CANCEL_CLICK);

  g_pass++;
  printf("PASS test_autocancel_turn_and_stationary_guard\n");
}

static void test_hazards_override_and_ign_off(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInit(&st);
  in.gear = 1;
  in.speed_ms = 0.0f;

  /* Engage latched left blinker first. */
  in.cmd_latch_left = 1;
  in.now_ms = 100;
  in.dt_ms = 10.0f;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.turn_state == SIG_TURN_LEFT);

  /* Engage hazards -> BOTH lamps blink, overrides left signal. */
  in.cmd_hazard_toggle = 1;
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.lamp_hazard == 1);
  assert(out.turn_mode == SIG_TMODE_HAZARD);
  assert(out.lamp_turn_left == 1 && out.lamp_turn_right == 1);

  /* Turn ignition OFF -> hazards MUST keep blinking! */
  in.cmd_ign_cycle = 1;
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.ignition == SIG_IGN_OFF);
  assert(out.engine_running == 0);
  U ticks = 0, tocks = 0, ev = 0;
  step_frames(&st, &in, 0, &out, 400.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.lamp_hazard == 1);
  assert(out.lamp_turn_left == 0 && out.lamp_turn_right == 0); /* OFF half */
  assert(tocks == 1);
  step_frames(&st, &in, 0, &out, 350.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.lamp_turn_left == 1 && out.lamp_turn_right == 1); /* ON half */
  assert(ticks == 1);

  /* Turn ignition back ON, then disengage hazards -> restores latched left! */
  in.cmd_ign_cycle = 1; /* -> ACC */
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  in.cmd_ign_cycle = 1; /* -> ON */
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  in.cmd_hazard_toggle = 1;
  in.now_ms += 10;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.lamp_hazard == 0);
  assert(out.turn_state == SIG_TURN_LEFT);
  assert(out.turn_mode == SIG_TMODE_LATCH);
  assert(out.lamp_turn_left == 1 && out.lamp_turn_right == 0);

  g_pass++;
  printf("PASS test_hazards_override_and_ign_off\n");
}

static void test_lights_brake_reverse_horn_wipers(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInit(&st);
  in.gear = 2;

  /* Headlights: OFF -> PARK -> LOW -> HIGH -> LOW -> OFF */
  in.cmd_lights_cycle = 1;
  in.dt_ms = 10.0f;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.light_switch == SIG_LIGHT_PARKING && out.lamp_parking == 1 &&
         out.lamp_low == 0);

  in.cmd_lights_cycle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.light_switch == SIG_LIGHT_LOW && out.lamp_low == 1 &&
         out.lamp_high == 0);

  in.cmd_highbeam_toggle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.light_switch == SIG_LIGHT_HIGH && out.lamp_high == 1);

  in.cmd_lights_cycle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.light_switch == SIG_LIGHT_OFF && out.lamp_low == 0 &&
         out.lamp_high == 0);

  /* Flash-to-pass works even when lights switch is OFF. */
  in.flash_to_pass_held = 1;
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_high == 1 && out.lamp_flash == 1);
  in.flash_to_pass_held = 0;
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_high == 0 && out.lamp_flash == 0);

  /* Brake & emergency stop lamps */
  in.brake = 0.25f;
  in.speed_ms = 15.0f;
  in.prev_speed_ms = 15.02f;
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_brake == 1 && out.lamp_emergency_stop == 0);

  in.brake = 0.95f;
  in.speed_ms = 14.9f;
  in.prev_speed_ms = 15.0f; /* 10 m/s^2 decel in 10 ms */
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_brake == 1 && out.lamp_emergency_stop == 1);

  /* Reverse lamp */
  in.brake = 0.0f;
  in.gear = 0;
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_reverse == 1 && out.lamp_brake == 0);
  in.gear = 1;
  sigStep(&st, &in, 0, &out);
  assert(out.lamp_reverse == 0);

  /* Horn */
  in.horn_held = 1;
  sigStep(&st, &in, 0, &out);
  assert(out.horn_active == 1 && (out.sound_events & SIG_EVT_HORN_ON));
  in.horn_held = 0;
  sigStep(&st, &in, 0, &out);
  assert(out.horn_active == 0 && (out.sound_events & SIG_EVT_HORN_OFF));

  /* Wipers & washer tail */
  in.cmd_wiper_cycle = 1; /* INT */
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.wiper_mode == SIG_WIPER_INT);
  in.cmd_wiper_cycle = 1; /* LOW */
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.wiper_mode == SIG_WIPER_LOW);
  U ticks = 0, tocks = 0, ev = out.sound_events;
  step_frames(&st, &in, 0, &out, 550.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.wiper_pos > 0.85f); /* near apex */
  assert(ev & SIG_EVT_WIPER_SWEEP);

  /* Washer overrides OFF wiper for tail period. */
  in.cmd_wiper_cycle = 1; /* HIGH */
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  in.cmd_wiper_cycle = 1; /* OFF */
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  in.washer_held = 1;
  sigStep(&st, &in, 0, &out);
  assert(out.washer_spray == 1 && (out.sound_events & SIG_EVT_WASHER_ON));
  in.washer_held = 0;
  step_frames(&st, &in, 0, &out, 500.0f, 10.0f, &ticks, &tocks, &ev);
  assert(out.washer_spray == 0);
  assert(out.wiper_pos > 0.0f); /* still wiping on tail */

  g_pass++;
  printf("PASS test_lights_brake_reverse_horn_wipers\n");
}

static void test_ignition_stall_handbrake_park(void) {
  SigState st;
  SigInput in;
  SigOutput out;
  memset(&in, 0, sizeof(in));
  sigInitCold(&st);
  in.gear = 1;
  in.speed_ms = 0.0f;
  in.dt_ms = 20.0f;

  sigStep(&st, &in, 0, &out);
  assert(out.ignition == SIG_IGN_OFF && out.engine_running == 0);
  assert(out.park_gear == 1 && out.handbrake_latched == 1);

  /* Crank in Park -> starts after ~450 ms. */
  in.ign_start_held = 1;
  U ticks = 0, tocks = 0, ev = 0;
  step_frames(&st, &in, 0, &out, 200.0f, 20.0f, &ticks, &tocks, &ev);
  assert(out.ignition == SIG_IGN_START && out.engine_running == 0);
  step_frames(&st, &in, 0, &out, 300.0f, 20.0f, &ticks, &tocks, &ev);
  assert(out.ignition == SIG_IGN_ON && out.engine_running == 1);
  assert(ev & SIG_EVT_ENGINE_START);
  in.ign_start_held = 0;

  /* Park release blocked without brake pedal. */
  in.cmd_park_toggle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.park_gear == 1 && (out.sound_events & SIG_EVT_PARK_BLOCKED));

  /* Park release succeeds with brake held. */
  in.brake = 0.4f;
  in.cmd_park_toggle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.park_gear == 0 && (out.sound_events & SIG_EVT_PARK_OFF));

  /* Handbrake warning when driving off with parking brake latched. */
  in.brake = 0.0f;
  in.speed_ms = 3.0f;
  sigStep(&st, &in, 0, &out);
  assert(out.warn_handbrake_driving == 1);
  assert(out.sound_events & SIG_EVT_CHIME_HANDBRAKE);

  /* Park engage blocked at speed. */
  in.cmd_park_toggle = 1;
  sigStep(&st, &in, 0, &out);
  clear_edges(&in);
  assert(out.park_gear == 0 && (out.sound_events & SIG_EVT_PARK_BLOCKED));

  /* Manual stall in 2nd gear, clutch out, low RPM, low speed. */
  in.speed_ms = 0.2f;
  in.gear = 2;
  in.auto_gear = 0;
  in.clutch = 0.0f;
  in.rpm = 300.0f;
  ev = 0;
  step_frames(&st, &in, 0, &out, 420.0f, 20.0f, &ticks, &tocks, &ev);
  assert(out.engine_running == 0 && out.stalled == 1);
  assert(ev & SIG_EVT_ENGINE_STALL);
  assert(out.dash_stall == 1 && out.dash_check_engine == 1);

  /* Restart blocked while in gear without clutch. */
  in.ign_start_held = 1;
  in.now_ms += 20;
  sigStep(&st, &in, 0, &out);
  assert(out.engine_running == 0 && (out.sound_events & SIG_EVT_START_BLOCKED));
  in.ign_start_held = 0;

  /* Pressing clutch allows restart and clears stall flag. */
  in.clutch = 1.0f;
  in.ign_start_held = 1;
  step_frames(&st, &in, 0, &out, 500.0f, 20.0f, &ticks, &tocks, &ev);
  assert(out.engine_running == 1 && out.stalled == 0);

  g_pass++;
  printf("PASS test_ignition_stall_handbrake_park\n");
}

static void test_gamepad_chord_decoder(void) {
  SigChordState ch;
  sigChordInit(&ch);
  SigInput in;
  U suppress = 0, synth = 0;

  /* Clean LB tap (< 300 ms) -> emits deferred Shift Down pulse. */
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, (1u << SIG_PAD_LB), 100, 0, &in, &suppress, &synth);
  assert(suppress & (1u << SIG_PAD_LB));
  assert(synth == 0);
  sigDecodeGamepad(&ch, 0u, 200, 0, &in, &suppress, &synth);
  assert(synth & (1u << SIG_PAD_LB));

  /* LB + D-pad Left -> Turn Left held, suppresses both LB and D-pad Left,
   * and NO synthetic shift tap on release! */
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, (1u << SIG_PAD_LB), 500, 0, &in, &suppress, &synth);
  sigDecodeGamepad(&ch, (1u << SIG_PAD_LB) | (1u << SIG_PAD_DPAD_LEFT), 550, 0,
                   &in, &suppress, &synth);
  assert(in.turn_left_held == 1);
  assert(suppress == ((1u << SIG_PAD_LB) | (1u << SIG_PAD_DPAD_LEFT)));
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, 0u, 620, 0, &in, &suppress, &synth);
  assert(synth == 0);

  /* Menu mode disables all chords and suppressions. */
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, (1u << SIG_PAD_LB) | (1u << SIG_PAD_DPAD_LEFT), 800, 1,
                   &in, &suppress, &synth);
  assert(in.turn_left_held == 0 && suppress == 0 && synth == 0);

  /* Plain X -> horn, then release before chord. */
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, (1u << SIG_PAD_X), 900, 0, &in, &suppress, &synth);
  assert(in.horn_held == 1 && suppress == 0);
  sigDecodeGamepad(&ch, 0u, 950, 0, &in, &suppress, &synth);

  /* LB + X -> check left (horn NOT triggered!). */
  memset(&in, 0, sizeof(in));
  sigDecodeGamepad(&ch, (1u << SIG_PAD_LB) | (1u << SIG_PAD_X), 1000, 0, &in,
                   &suppress, &synth);
  assert(in.cmd_check_left == 1 && in.horn_held == 0);
  assert(suppress == ((1u << SIG_PAD_LB) | (1u << SIG_PAD_X)));

  g_pass++;
  printf("PASS test_gamepad_chord_decoder\n");
}

int main(void) {
  test_blink_cadence_1_5hz();
  test_onetouch_3_flash_and_hold_latch();
  test_autocancel_turn_and_stationary_guard();
  test_hazards_override_and_ign_off();
  test_lights_brake_reverse_horn_wipers();
  test_ignition_stall_handbrake_park();
  test_gamepad_chord_decoder();
  printf("ALL %d signals tests passed.\n", g_pass);
  return 0;
}
