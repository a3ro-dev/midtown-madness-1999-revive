#ifndef SIGNALS_H
#define SIGNALS_H

/*
 * Vehicle control signals & electrical state machine for Midtown Madness Remix.
 *
 * Freestanding 32-bit-friendly C: no libc includes, no malloc, no math.h.
 * Uses `U` (32-bit unsigned) from renderer.c; define SIG_HOST_TEST when
 * compiling host tests standalone with gcc.
 *
 * All public names are prefixed with SIG_ / Sig / sig to avoid colliding with
 * driving.h (absolute, bounded, vSin, vCos, smooth, F, I, PTR) or vehicle.h.
 *
 * Sign conventions:
 *   - steer_left:    normalized [-1, +1], + = LEFT turn, - = RIGHT turn.
 *   - yaw_rate_left: rad/s about world up, + = yaw LEFT, - = yaw RIGHT.
 *
 * NOTE on live Open1560 telemetry (verified in /tmp/opencode/user-play-1.json):
 *   ICS.AngularVelocity.y is POSITIVE in a LEFT turn (CCW viewed from +Y),
 *   and mmCarSim::Steering is NEGATIVE in a LEFT turn. So when wiring from
 *   driving.h / agent.h:
 *     in.steer_left    = -F(s, 6156);   // confirm on live pad before shipping
 *     in.yaw_rate_left =  F(s, 300);    // ICS.AngularVelocity.y
 */

#ifdef SIG_HOST_TEST
#ifndef SIG_U_DEFINED
#define SIG_U_DEFINED
typedef unsigned int U;
#endif
#endif

/* --- Constants & timing defaults ---------------------------------------- */
#define SIG_BLINK_HZ            1.5f
#define SIG_BLINK_PERIOD_MS     (1000.0f / SIG_BLINK_HZ) /* 666.6667 ms */
#define SIG_BLINK_HALF_MS       (SIG_BLINK_PERIOD_MS * 0.5f)
#define SIG_ONETOUCH_MS         280u   /* release before this -> 3-flash */
#define SIG_LANE_FLASH_COUNT    3
#define SIG_HIST_LEN            16

#define SIG_ARM_STEER           0.18f  /* |steer| in signaled dir to arm cancel */
#define SIG_ARM_YAW_RATE        0.12f  /* rad/s in signaled dir to arm cancel */
#define SIG_ARM_HEADING_RAD     0.12f  /* ~6.9 deg cumulative yaw to arm cancel */
#define SIG_ARM_HOLD_MS         150.0f
#define SIG_CANCEL_STEER        0.08f  /* wheel returned near center */
#define SIG_CANCEL_YAW_RATE     0.08f  /* car straightened out (rad/s) */
#define SIG_CANCEL_HOLD_MS      220.0f
#define SIG_COUNTER_STEER       0.22f  /* hard counter-steer cam click-off */
#define SIG_COUNTER_HOLD_MS     120.0f
#define SIG_MIN_CANCEL_SPEED    1.5f   /* m/s; don't cancel stopped at lights */
#define SIG_MIN_TURN_MS         600.0f

#define SIG_BRAKE_ON            0.05f
#define SIG_BRAKE_OFF           0.02f
#define SIG_EMERG_BRAKE         0.85f
#define SIG_EMERG_DECEL         7.5f   /* m/s^2 */

#define SIG_WIPER_LOW_PERIOD_MS 1100.0f
#define SIG_WIPER_HI_PERIOD_MS  670.0f
#define SIG_WIPER_INT_WAIT_MS   2900.0f
#define SIG_WASHER_TAIL_MS      2000.0f

#define SIG_IGN_CRANK_MS        450.0f
#define SIG_IGN_OFF_HOLD_MS     1000.0f /* hold to shut off while moving */
#define SIG_STALL_RPM           450.0f
#define SIG_STALL_HOLD_MS       350.0f
#define SIG_PARK_MAX_SPEED      0.8f   /* m/s */
#define SIG_HB_WARN_SPEED       1.4f   /* m/s (~5 km/h) */

#define SIG_CHORD_TAP_MS        300u   /* LB/RB clean tap threshold for shift */
#define SIG_CHORD_PULSE_MS      70u    /* synthetic shift pulse duration */

/* --- SDL3 Gamepad button IDs (matches mcb.py BUTTONS / sdldinput.cpp) ---- */
#define SIG_PAD_A               0  /* South: stock Handbrake (IOID_HAND) */
#define SIG_PAD_B               1  /* East:  stock Look back (IOID_LOKB) */
#define SIG_PAD_X               2  /* West:  stock Horn (IOID_HORN) */
#define SIG_PAD_Y               3  /* North: stock Camera (IOID_CAM) */
#define SIG_PAD_BACK            4  /* View:  unmapped in player0.cfg */
#define SIG_PAD_GUIDE           5  /* Avoid: intercepted by OS/Steam */
#define SIG_PAD_START           6  /* Menu:  Pause/Escape */
#define SIG_PAD_L3              7  /* Left stick click */
#define SIG_PAD_R3              8  /* Right stick click */
#define SIG_PAD_LB              9  /* Left shoulder: stock Shift down */
#define SIG_PAD_RB              10 /* Right shoulder: stock Shift up */
#define SIG_PAD_DPAD_UP         11 /* POV up (IOID_PAN / menu nav) */
#define SIG_PAD_DPAD_DOWN       12 /* POV down */
#define SIG_PAD_DPAD_LEFT       13 /* POV left */
#define SIG_PAD_DPAD_RIGHT      14 /* POV right */

/* --- Suggested SDL3 Keyboard scancodes (conflict-free vs stock bindings) - */
#define SIG_SC_LEFTBRACKET      47 /* [  turn signal left */
#define SIG_SC_RIGHTBRACKET     48 /* ]  turn signal right */
#define SIG_SC_COMMA            54 /* ,  alt turn signal left */
#define SIG_SC_PERIOD           55 /* .  alt turn signal right */
#define SIG_SC_G                10 /* G  hazards toggle */
#define SIG_SC_BACKSLASH        49 /* \  alt hazards toggle */
#define SIG_SC_L                15 /* L  headlights cycle */
#define SIG_SC_K                14 /* K  high-beam toggle */
#define SIG_SC_F                9  /* F  flash-to-pass (hold) */
#define SIG_SC_U                24 /* U  wipers cycle */
#define SIG_SC_O                18 /* O  washer (hold) */
#define SIG_SC_J                13 /* J  ignition cycle */
#define SIG_SC_N                17 /* N  ignition start/crank (hold) */
#define SIG_SC_B                5  /* B  handbrake latch toggle */
#define SIG_SC_P                19 /* P  park gear toggle */
#define SIG_SC_RETURN           40 /* Enter  horn (native IOID_HORN) */
#define SIG_SC_8                37 /* 8  rear mirror check */
#define SIG_SC_9                38 /* 9  left mirror/shoulder check */
#define SIG_SC_0                39 /* 0  right mirror/shoulder check */

/* --- Audio tone suggestions (Hz / ms) for host mixer --------------------- */
#define SIG_TICK_FREQ_HZ        880.0f
#define SIG_TICK_DUR_MS         18.0f
#define SIG_TICK_GAIN           0.45f
#define SIG_TOCK_FREQ_HZ        660.0f
#define SIG_TOCK_DUR_MS         14.0f
#define SIG_TOCK_GAIN           0.32f
#define SIG_HORN_FREQ_LO_HZ     410.0f
#define SIG_HORN_FREQ_HI_HZ     510.0f

/* --- Enumerations -------------------------------------------------------- */
enum SigTurnState {
  SIG_TURN_OFF = 0,
  SIG_TURN_LEFT = 1,
  SIG_TURN_RIGHT = 2
};

enum SigTurnMode {
  SIG_TMODE_NONE = 0,
  SIG_TMODE_LANE = 1,   /* one-touch 3-flash lane change */
  SIG_TMODE_LATCH = 2,  /* firm latch until manual or auto-cancel */
  SIG_TMODE_HAZARD = 3  /* both sides flashing; overrides turn signal */
};

enum SigLightState {
  SIG_LIGHT_OFF = 0,
  SIG_LIGHT_PARKING = 1,
  SIG_LIGHT_LOW = 2,
  SIG_LIGHT_HIGH = 3
};

enum SigWiperState {
  SIG_WIPER_OFF = 0,
  SIG_WIPER_INT = 1,
  SIG_WIPER_LOW = 2,
  SIG_WIPER_HIGH = 3
};

enum SigIgnState {
  SIG_IGN_OFF = 0,
  SIG_IGN_ACC = 1,
  SIG_IGN_ON = 2,
  SIG_IGN_START = 3
};

/* --- Event / transition bitmasks ---------------------------------------- */
#define SIG_EVT_TICK            (1u << 0)  /* relay on (blink rising edge) */
#define SIG_EVT_TOCK            (1u << 1)  /* relay off (blink falling edge) */
#define SIG_EVT_STALK_CLICK     (1u << 2)  /* turn stalk engaged */
#define SIG_EVT_CANCEL_CLICK    (1u << 3)  /* manual or auto cancel */
#define SIG_EVT_HAZARD_ON       (1u << 4)
#define SIG_EVT_HAZARD_OFF      (1u << 5)
#define SIG_EVT_LIGHTS_CLICK    (1u << 6)  /* headlight switch changed */
#define SIG_EVT_FLASH_ON        (1u << 7)
#define SIG_EVT_FLASH_OFF       (1u << 8)
#define SIG_EVT_WIPER_CLICK     (1u << 9)
#define SIG_EVT_WIPER_SWEEP     (1u << 10) /* start of each blade sweep */
#define SIG_EVT_WASHER_ON       (1u << 11)
#define SIG_EVT_HORN_ON         (1u << 12)
#define SIG_EVT_HORN_OFF        (1u << 13)
#define SIG_EVT_HANDBRAKE_ON    (1u << 14)
#define SIG_EVT_HANDBRAKE_OFF   (1u << 15)
#define SIG_EVT_PARK_ON         (1u << 16)
#define SIG_EVT_PARK_OFF        (1u << 17)
#define SIG_EVT_PARK_BLOCKED    (1u << 18) /* speed too high or brake not held */
#define SIG_EVT_IGN_CHANGE      (1u << 19)
#define SIG_EVT_ENGINE_START    (1u << 20)
#define SIG_EVT_ENGINE_STALL    (1u << 21)
#define SIG_EVT_ENGINE_STOP     (1u << 22)
#define SIG_EVT_START_BLOCKED   (1u << 23) /* not in P/N and clutch not pressed */
#define SIG_EVT_CHIME_HANDBRAKE (1u << 24) /* driving with parking brake set */
#define SIG_EVT_CHIME_LIGHTS    (1u << 25) /* ign OFF with headlights left on */
#define SIG_EVT_CHECK_LEFT      (1u << 26) /* mirror/shoulder check left */
#define SIG_EVT_CHECK_RIGHT     (1u << 27) /* mirror/shoulder check right */
#define SIG_EVT_CHECK_REAR      (1u << 28) /* rear-view mirror check */
#define SIG_EVT_TURN_MODE       (1u << 29) /* turn mode changed (lane<->latch) */

/* --- Compact packed signal bits for agent.bin pad[] ---------------------- */
/* Bit layout (fits in one 32-bit U word):
 *   0..1  turn_state (0=off,1=L,2=R)
 *   2     lamp_turn_left
 *   3     lamp_turn_right
 *   4     lamp_hazard
 *   5..6  light_switch (0=off,1=park,2=low,3=high)
 *   7     lamp_low
 *   8     lamp_high (includes flash-to-pass)
 *   9     lamp_brake
 *   10    lamp_reverse
 *   11    horn_active
 *   12..13 wiper_mode (0=off,1=int,2=low,3=high)
 *   14    washer_spray
 *   15..16 ignition (0=off,1=acc,2=on,3=start)
 *   17    engine_running
 *   18    stalled
 *   19    handbrake_latched
 *   20    park_gear
 *   21    check_left (momentary)
 *   22    check_right (momentary)
 *   23    check_rear (momentary)
 *   24    blink_on
 *   25..26 turn_mode (0=none,1=lane,2=latch,3=hazard)
 *   27    lamp_emergency_stop
 *   28    warn_handbrake_driving
 *   29    warn_lights_left_on
 *   30    flash_to_pass active
 *   31    reserved (0)
 */

/* --- Configuration ------------------------------------------------------- */
typedef struct {
  float blink_hz;
  float onetouch_ms;
  int lane_flashes;
  float arm_steer;
  float arm_yaw_rate;
  float arm_heading_rad;
  float arm_hold_ms;
  float cancel_steer;
  float cancel_yaw_rate;
  float cancel_hold_ms;
  float counter_steer;
  float counter_hold_ms;
  float min_cancel_speed;
  float min_turn_ms;
  int require_brake_for_park_release;
  int stall_enable;
  float stall_rpm;
  float stall_hold_ms;
  float crank_ms;
  int auto_cancel_enable;
} SigConfig;

/* --- Per-frame inputs ---------------------------------------------------- */
typedef struct {
  U now_ms;            /* monotonic millisecond clock (SDL_GetTicks) */
  float dt_ms;         /* frame delta ms; clamped internally to [0, 100] */

  /* Vehicle telemetry */
  float speed_ms;      /* forward speed magnitude (m/s, >= 0) */
  float prev_speed_ms; /* optional previous speed for decel estimate */
  float steer_left;    /* [-1, +1], + = LEFT turn, - = RIGHT turn */
  float yaw_rate_left; /* rad/s,    + = yaw LEFT,  - = yaw RIGHT */
  float brake;         /* [0, 1] foot brake pedal */
  float clutch;        /* [0, 1] clutch pedal (1 = disengaged/pressed) */
  float throttle;      /* [0, 1] accelerator pedal */
  float rpm;           /* engine RPM */
  int gear;            /* Open1560: 0=R, 1=N, 2+=forward */
  int auto_gear;       /* 1 = automatic, 0 = manual */
  int force_stall;     /* 1 = external physics stall trigger */

  /* Held stalk buttons (tap < onetouch_ms -> 3-flash; hold -> latch) */
  int turn_left_held;
  int turn_right_held;

  /* Direct edge commands (1 on the frame pressed) */
  int cmd_lane_left;      /* explicit 3-flash left */
  int cmd_lane_right;     /* explicit 3-flash right */
  int cmd_latch_left;     /* explicit latched left */
  int cmd_latch_right;    /* explicit latched right */
  int cmd_turn_cancel;    /* explicit cancel */
  int cmd_hazard_toggle;
  int cmd_lights_cycle;   /* OFF -> PARK -> LOW -> OFF (HIGH -> OFF) */
  int cmd_highbeam_toggle;/* LOW <-> HIGH */
  int cmd_wiper_cycle;    /* OFF -> INT -> LOW -> HIGH -> OFF */
  int cmd_handbrake_toggle;
  int cmd_park_toggle;
  int cmd_ign_cycle;      /* OFF -> ACC -> ON -> OFF */
  int cmd_check_left;     /* mirror/shoulder check left */
  int cmd_check_right;    /* mirror/shoulder check right */
  int cmd_check_rear;     /* rear-view mirror check */

  /* Momentary held inputs */
  int flash_to_pass_held;
  int washer_held;
  int horn_held;
  int ign_start_held;
  int ign_cycle_held;     /* optional: enables hold-to-kill while moving */
} SigInput;

/* --- Sound tick event for host audio ------------------------------------ */
typedef struct {
  int has_event;      /* 1 on frames where tick or tock fired */
  int is_tick;        /* 1 = ON edge ("tick"), 0 = OFF edge ("tock") */
  U timestamp_ms;     /* now_ms at edge */
  float freq_hz;      /* suggested synth tone frequency */
  float duration_ms;  /* suggested tone burst duration */
  float gain;         /* suggested 0..1 volume */
} SigTickEvent;

/* --- Relay / control haptic event (maps directly to addPulse) ------------ */
typedef struct {
  int triggered;      /* 1 if a haptic click should be queued this frame */
  float low;          /* 0..1 low-frequency motor amplitude */
  float high;         /* 0..1 high-frequency motor amplitude */
  U hold_ms;          /* hold duration */
  U total_ms;         /* total envelope duration */
} SigHapticEvent;

/* --- Per-frame outputs --------------------------------------------------- */
typedef struct {
  /* Exterior lamps */
  int lamp_turn_left;
  int lamp_turn_right;
  int lamp_hazard;
  int lamp_parking;
  int lamp_low;
  int lamp_high;
  int lamp_flash;
  int lamp_brake;
  int lamp_emergency_stop;
  int lamp_reverse;

  /* Instrument cluster / HUD lamps */
  int dash_turn_left;
  int dash_turn_right;
  int dash_highbeam;
  int dash_handbrake;
  int dash_park;
  int dash_battery;
  int dash_check_engine;
  int dash_stall;

  /* Warnings */
  int warn_handbrake_driving;
  int warn_lights_left_on;

  /* Blink timing */
  float blink_phase;     /* [0, 1); < 0.5 = ON half-cycle */
  float blink_hz;
  int blink_on;          /* 1 during ON half-cycle of any active blinker */
  U blink_cycle_count;   /* completed full cycles in current signal run */

  /* Logical states */
  int turn_state;        /* SIG_TURN_* */
  int turn_mode;         /* SIG_TMODE_* */
  int lane_flashes_left; /* remaining full cycles for SIG_TMODE_LANE */
  int light_switch;      /* SIG_LIGHT_* */
  int wiper_mode;        /* SIG_WIPER_* */
  float wiper_pos;       /* 0 = parked, 1 = apex */
  int washer_spray;
  int horn_active;
  float horn_freq_lo_hz;
  float horn_freq_hi_hz;
  int ignition;          /* SIG_IGN_* */
  int engine_running;
  int stalled;
  int handbrake_latched;
  int park_gear;

  /* Mirror check pulses (echoed for telemetry/school.py) */
  int check_left;
  int check_right;
  int check_rear;

  /* Events */
  U sound_events;        /* SIG_EVT_* bitmask fired this frame */
  U transitions;         /* subset mask matching state changes this frame */
  SigTickEvent tick;
  SigHapticEvent haptic;
  U packed_bits;         /* compact 32-bit snapshot for agent.bin pad[] */
} SigOutput;

/* --- Persistent signal state --------------------------------------------- */
typedef struct {
  int turn_state;
  int turn_mode;
  int hazard_active;
  int saved_turn_state;  /* restored when hazards turn off if latched */
  int saved_turn_mode;
  int lane_flashes_left;
  float blink_phase;     /* [0, 1) */
  int blink_on;
  int blink_fresh;
  U blink_cycle_count;

  /* Auto-cancel & history */
  float steer_hist[SIG_HIST_LEN];
  float yaw_hist[SIG_HIST_LEN];
  int hist_idx;
  int hist_count;
  int turn_armed;
  float turn_elapsed_ms;
  float arm_timer_ms;
  float arm_heading_rad;
  float cancel_timer_ms;
  float counter_timer_ms;

  /* Stalk tap-vs-hold tracking */
  int prev_left_held;
  int prev_right_held;
  int stalk_press_dir;   /* 0=none, 1=left, 2=right */
  float stalk_hold_ms;
  int stalk_latched_sent;

  /* Lighting */
  int light_switch;
  int prev_flash_held;
  int brake_lamp_on;
  int emerg_stop_on;

  /* Wipers */
  int wiper_mode;
  float wiper_clock_ms;
  float wiper_pos;
  int wiper_active_sweep;
  float washer_tail_ms;
  int prev_washer_held;

  /* Horn */
  int horn_active;

  /* Ignition & engine */
  int ignition;
  int ign_before_start;
  int engine_running;
  int stalled;
  float crank_ms;
  float stall_timer_ms;
  float ign_off_hold_ms;
  int ign_off_consumed;
  int prev_ign_start_held;
  int start_blocked_sent;

  /* Handbrake & Park */
  int handbrake_latched;
  int park_gear;
  U next_hb_chime_ms;
  U next_light_chime_ms;
  int initialized;
} SigState;

/* --- Gamepad LB/RB chord decoder state ----------------------------------- */
typedef struct {
  U prev_raw;
  U lb_down_ms;
  U rb_down_ms;
  int lb_down;
  int rb_down;
  int lb_used_chord;
  int rb_used_chord;
  U synth_lb_until_ms; /* clean LB tap emits brief shift-down pulse */
  U synth_rb_until_ms; /* clean RB tap emits brief shift-up pulse */
} SigChordState;

/* --- Freestanding math helpers ------------------------------------------ */
static float sigAbs(float x) { return x < 0.0f ? -x : x; }

static float sigClamp(float x, float lo, float hi) {
  return x < lo ? lo : (x > hi ? hi : x);
}

static float sigSmooth01(float t) {
  t = sigClamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

static void sigZeroBytes(void *ptr, int n) {
  unsigned char *b = (unsigned char *)ptr;
  for (int i = 0; i < n; i++)
    b[i] = 0;
}

static void sigDefaultConfig(SigConfig *cfg) {
  cfg->blink_hz = SIG_BLINK_HZ;
  cfg->onetouch_ms = (float)SIG_ONETOUCH_MS;
  cfg->lane_flashes = SIG_LANE_FLASH_COUNT;
  cfg->arm_steer = SIG_ARM_STEER;
  cfg->arm_yaw_rate = SIG_ARM_YAW_RATE;
  cfg->arm_heading_rad = SIG_ARM_HEADING_RAD;
  cfg->arm_hold_ms = SIG_ARM_HOLD_MS;
  cfg->cancel_steer = SIG_CANCEL_STEER;
  cfg->cancel_yaw_rate = SIG_CANCEL_YAW_RATE;
  cfg->cancel_hold_ms = SIG_CANCEL_HOLD_MS;
  cfg->counter_steer = SIG_COUNTER_STEER;
  cfg->counter_hold_ms = SIG_COUNTER_HOLD_MS;
  cfg->min_cancel_speed = SIG_MIN_CANCEL_SPEED;
  cfg->min_turn_ms = SIG_MIN_TURN_MS;
  cfg->require_brake_for_park_release = 1;
  cfg->stall_enable = 1;
  cfg->stall_rpm = SIG_STALL_RPM;
  cfg->stall_hold_ms = SIG_STALL_HOLD_MS;
  cfg->crank_ms = SIG_IGN_CRANK_MS;
  cfg->auto_cancel_enable = 1;
}

/* Warm start: ignition ON, engine running (immediate driving compatibility). */
static void sigInit(SigState *st) {
  sigZeroBytes(st, (int)sizeof(*st));
  st->ignition = SIG_IGN_ON;
  st->ign_before_start = SIG_IGN_ON;
  st->engine_running = 1;
  st->initialized = 1;
}

/* Cold start: ignition OFF, engine stopped, Park + handbrake latched. */
static void sigInitCold(SigState *st) {
  sigZeroBytes(st, (int)sizeof(*st));
  st->ignition = SIG_IGN_OFF;
  st->ign_before_start = SIG_IGN_OFF;
  st->engine_running = 0;
  st->handbrake_latched = 1;
  st->park_gear = 1;
  st->initialized = 1;
}

static void sigResetTurnTracking(SigState *st) {
  st->turn_armed = 0;
  st->turn_elapsed_ms = 0.0f;
  st->arm_timer_ms = 0.0f;
  st->arm_heading_rad = 0.0f;
  st->cancel_timer_ms = 0.0f;
  st->counter_timer_ms = 0.0f;
}

static void sigPushHistory(SigState *st, float steer_left, float yaw_rate_left) {
  st->steer_hist[st->hist_idx] = steer_left;
  st->yaw_hist[st->hist_idx] = yaw_rate_left;
  st->hist_idx = (st->hist_idx + 1) % SIG_HIST_LEN;
  if (st->hist_count < SIG_HIST_LEN)
    st->hist_count++;
}

static void sigHistoryAvg(const SigState *st, int samples, float *out_steer,
                          float *out_yaw) {
  int n = st->hist_count;
  if (n <= 0) {
    *out_steer = 0.0f;
    *out_yaw = 0.0f;
    return;
  }
  if (samples > 0 && samples < n)
    n = samples;
  float ss = 0.0f, sy = 0.0f;
  for (int i = 0; i < n; i++) {
    int idx = st->hist_idx - 1 - i;
    if (idx < 0)
      idx += SIG_HIST_LEN;
    ss += st->steer_hist[idx];
    sy += st->yaw_hist[idx];
  }
  *out_steer = ss / (float)n;
  *out_yaw = sy / (float)n;
}

static void sigQueueHaptic(SigOutput *out, float low, float high, U hold_ms,
                           U total_ms) {
  if (!out->haptic.triggered || high > out->haptic.high ||
      low > out->haptic.low) {
    out->haptic.triggered = 1;
    if (low > out->haptic.low)
      out->haptic.low = sigClamp(low, 0.0f, 1.0f);
    if (high > out->haptic.high)
      out->haptic.high = sigClamp(high, 0.0f, 1.0f);
    if (hold_ms > out->haptic.hold_ms)
      out->haptic.hold_ms = hold_ms;
    if (total_ms > out->haptic.total_ms)
      out->haptic.total_ms = total_ms;
  }
}

static void sigEmitTick(SigOutput *out, int is_tick, U now_ms) {
  out->tick.has_event = 1;
  out->tick.is_tick = is_tick ? 1 : 0;
  out->tick.timestamp_ms = now_ms;
  out->tick.freq_hz = is_tick ? SIG_TICK_FREQ_HZ : SIG_TOCK_FREQ_HZ;
  out->tick.duration_ms = is_tick ? SIG_TICK_DUR_MS : SIG_TOCK_DUR_MS;
  out->tick.gain = is_tick ? SIG_TICK_GAIN : SIG_TOCK_GAIN;
  out->sound_events |= is_tick ? SIG_EVT_TICK : SIG_EVT_TOCK;
  if (is_tick)
    sigQueueHaptic(out, 0.05f, 0.14f, 10u, 22u);
  else
    sigQueueHaptic(out, 0.03f, 0.09f, 8u, 18u);
}

static void sigEngageTurn(SigState *st, SigOutput *out, int dir, int mode,
                          const SigConfig *cfg, U now_ms) {
  int was_active = (st->turn_state != SIG_TURN_OFF);
  st->turn_state = dir;
  st->turn_mode = mode;
  st->lane_flashes_left = (mode == SIG_TMODE_LANE) ? cfg->lane_flashes : 0;
  sigResetTurnTracking(st);
  out->sound_events |= SIG_EVT_STALK_CLICK;
  out->transitions |= SIG_EVT_STALK_CLICK;
  sigQueueHaptic(out, 0.08f, 0.20f, 12u, 26u);
  if (!st->hazard_active) {
    /* Start ON immediately so driver gets instant visual + audible cue. */
    if (!was_active || !st->blink_on) {
      st->blink_phase = 0.0f;
      st->blink_on = 1;
      st->blink_fresh = 1;
      st->blink_cycle_count = 0;
      sigEmitTick(out, 1, now_ms);
    }
  }
}

static void sigCancelTurn(SigState *st, SigOutput *out, int audible) {
  if (st->turn_state == SIG_TURN_OFF && st->turn_mode == SIG_TMODE_NONE)
    return;
  st->turn_state = SIG_TURN_OFF;
  st->turn_mode = SIG_TMODE_NONE;
  st->lane_flashes_left = 0;
  sigResetTurnTracking(st);
  if (!st->hazard_active) {
    st->blink_on = 0;
    st->blink_phase = 0.0f;
    st->blink_cycle_count = 0;
  }
  if (audible) {
    out->sound_events |= SIG_EVT_CANCEL_CLICK;
    out->transitions |= SIG_EVT_CANCEL_CLICK;
    sigQueueHaptic(out, 0.09f, 0.22f, 12u, 28u);
  }
}

static U sigPackBits(const SigOutput *o) {
  U b = 0u;
  b |= (U)(o->turn_state & 3);
  b |= (U)(o->lamp_turn_left ? 1 : 0) << 2;
  b |= (U)(o->lamp_turn_right ? 1 : 0) << 3;
  b |= (U)(o->lamp_hazard ? 1 : 0) << 4;
  b |= (U)(o->light_switch & 3) << 5;
  b |= (U)(o->lamp_low ? 1 : 0) << 7;
  b |= (U)(o->lamp_high ? 1 : 0) << 8;
  b |= (U)(o->lamp_brake ? 1 : 0) << 9;
  b |= (U)(o->lamp_reverse ? 1 : 0) << 10;
  b |= (U)(o->horn_active ? 1 : 0) << 11;
  b |= (U)(o->wiper_mode & 3) << 12;
  b |= (U)(o->washer_spray ? 1 : 0) << 14;
  b |= (U)(o->ignition & 3) << 15;
  b |= (U)(o->engine_running ? 1 : 0) << 17;
  b |= (U)(o->stalled ? 1 : 0) << 18;
  b |= (U)(o->handbrake_latched ? 1 : 0) << 19;
  b |= (U)(o->park_gear ? 1 : 0) << 20;
  b |= (U)(o->check_left ? 1 : 0) << 21;
  b |= (U)(o->check_right ? 1 : 0) << 22;
  b |= (U)(o->check_rear ? 1 : 0) << 23;
  b |= (U)(o->blink_on ? 1 : 0) << 24;
  b |= (U)(o->turn_mode & 3) << 25;
  b |= (U)(o->lamp_emergency_stop ? 1 : 0) << 27;
  b |= (U)(o->warn_handbrake_driving ? 1 : 0) << 28;
  b |= (U)(o->warn_lights_left_on ? 1 : 0) << 29;
  b |= (U)(o->lamp_flash ? 1 : 0) << 30;
  return b;
}

/* --- Main state-machine update (call once per presented frame) ----------- */
static void sigStep(SigState *st, const SigInput *in, const SigConfig *cfg_in,
                    SigOutput *out) {
  SigConfig cfg_def;
  const SigConfig *cfg = cfg_in;
  if (!cfg) {
    sigDefaultConfig(&cfg_def);
    cfg = &cfg_def;
  }
  if (!st->initialized)
    sigInit(st);

  sigZeroBytes(out, (int)sizeof(*out));

  float dt = sigClamp(in->dt_ms, 0.0f, 100.0f);
  float blink_hz = cfg->blink_hz > 0.1f ? cfg->blink_hz : SIG_BLINK_HZ;
  float speed = in->speed_ms < 0.0f ? -in->speed_ms : in->speed_ms;
  float brake = sigClamp(in->brake, 0.0f, 1.0f);
  float clutch = sigClamp(in->clutch, 0.0f, 1.0f);
  int prev_ign = st->ignition;
  int prev_park = st->park_gear;

  sigPushHistory(st, in->steer_left, in->yaw_rate_left);

  /* --- 1. Mirror / shoulder check events -------------------------------- */
  if (in->cmd_check_left) {
    out->check_left = 1;
    out->sound_events |= SIG_EVT_CHECK_LEFT;
  }
  if (in->cmd_check_right) {
    out->check_right = 1;
    out->sound_events |= SIG_EVT_CHECK_RIGHT;
  }
  if (in->cmd_check_rear) {
    out->check_rear = 1;
    out->sound_events |= SIG_EVT_CHECK_REAR;
  }

  /* --- 2. Park gear latch ----------------------------------------------- */
  if (in->cmd_park_toggle) {
    if (!st->park_gear) {
      if (speed < SIG_PARK_MAX_SPEED) {
        st->park_gear = 1;
        out->sound_events |= SIG_EVT_PARK_ON;
        out->transitions |= SIG_EVT_PARK_ON;
        sigQueueHaptic(out, 0.14f, 0.20f, 16u, 38u);
      } else {
        out->sound_events |= SIG_EVT_PARK_BLOCKED;
        sigQueueHaptic(out, 0.18f, 0.30f, 25u, 60u);
      }
    } else {
      if (!cfg->require_brake_for_park_release || brake > 0.10f) {
        st->park_gear = 0;
        out->sound_events |= SIG_EVT_PARK_OFF;
        out->transitions |= SIG_EVT_PARK_OFF;
        sigQueueHaptic(out, 0.10f, 0.18f, 14u, 30u);
      } else {
        out->sound_events |= SIG_EVT_PARK_BLOCKED;
        sigQueueHaptic(out, 0.18f, 0.30f, 25u, 60u);
      }
    }
  }
  (void)prev_park;

  /* --- 3. Handbrake / parking brake latch ------------------------------- */
  if (in->cmd_handbrake_toggle) {
    st->handbrake_latched = !st->handbrake_latched;
    if (st->handbrake_latched) {
      out->sound_events |= SIG_EVT_HANDBRAKE_ON;
      out->transitions |= SIG_EVT_HANDBRAKE_ON;
      sigQueueHaptic(out, 0.16f, 0.24f, 18u, 44u);
    } else {
      out->sound_events |= SIG_EVT_HANDBRAKE_OFF;
      out->transitions |= SIG_EVT_HANDBRAKE_OFF;
      sigQueueHaptic(out, 0.12f, 0.16f, 14u, 32u);
    }
  }

  /* --- 4. Ignition & starter / stall logic ------------------------------ */
  if (in->cmd_ign_cycle) {
    if (st->ignition == SIG_IGN_OFF) {
      st->ignition = SIG_IGN_ACC;
    } else if (st->ignition == SIG_IGN_ACC) {
      st->ignition = SIG_IGN_ON;
    } else if (st->ignition == SIG_IGN_ON) {
      if (speed < 1.5f) {
        if (st->engine_running) {
          st->engine_running = 0;
          out->sound_events |= SIG_EVT_ENGINE_STOP;
          out->transitions |= SIG_EVT_ENGINE_STOP;
        }
        st->stalled = 0;
        st->ignition = SIG_IGN_OFF;
      }
    }
    st->ign_off_consumed = 1;
  }
  if (in->ign_cycle_held && st->ignition == SIG_IGN_ON && speed >= 1.5f) {
    st->ign_off_hold_ms += dt;
    if (!st->ign_off_consumed && st->ign_off_hold_ms >= SIG_IGN_OFF_HOLD_MS) {
      st->engine_running = 0;
      st->stalled = 0;
      st->ignition = SIG_IGN_OFF;
      st->ign_off_consumed = 1;
      out->sound_events |= SIG_EVT_ENGINE_STOP;
      out->transitions |= SIG_EVT_ENGINE_STOP;
    }
  } else if (!in->ign_cycle_held) {
    st->ign_off_hold_ms = 0.0f;
    st->ign_off_consumed = 0;
  }

  if (in->ign_start_held) {
    int can_crank = st->park_gear || in->gear == 1 || clutch >= 0.5f;
    if (!st->engine_running) {
      if (can_crank) {
        if (st->ignition != SIG_IGN_START) {
          st->ign_before_start =
              (st->ignition == SIG_IGN_OFF) ? SIG_IGN_ON : st->ignition;
          st->ignition = SIG_IGN_START;
          st->crank_ms = 0.0f;
          st->start_blocked_sent = 0;
        }
        st->crank_ms += dt;
        if (st->crank_ms >= cfg->crank_ms) {
          st->engine_running = 1;
          st->stalled = 0;
          st->stall_timer_ms = 0.0f;
          st->ignition = SIG_IGN_ON;
          out->sound_events |= SIG_EVT_ENGINE_START;
          out->transitions |= SIG_EVT_ENGINE_START;
          sigQueueHaptic(out, 0.32f, 0.16f, 40u, 120u);
        }
      } else if (!st->start_blocked_sent && !st->prev_ign_start_held) {
        out->sound_events |= SIG_EVT_START_BLOCKED;
        sigQueueHaptic(out, 0.15f, 0.25f, 20u, 55u);
        st->start_blocked_sent = 1;
      }
    }
  } else {
    if (st->ignition == SIG_IGN_START) {
      st->ignition = st->engine_running ? SIG_IGN_ON : st->ign_before_start;
    }
    st->crank_ms = 0.0f;
    st->start_blocked_sent = 0;
  }
  st->prev_ign_start_held = in->ign_start_held;

  /* Stall check (manual gear in-gear, clutch out, low RPM or forced). */
  if (st->engine_running && st->ignition == SIG_IGN_ON) {
    if (in->force_stall) {
      st->engine_running = 0;
      st->stalled = 1;
      st->stall_timer_ms = 0.0f;
      out->sound_events |= SIG_EVT_ENGINE_STALL;
      out->transitions |= SIG_EVT_ENGINE_STALL;
      sigQueueHaptic(out, 0.42f, 0.18f, 60u, 160u);
    } else if (cfg->stall_enable && !in->auto_gear && !st->park_gear &&
               in->gear != 1 && clutch < 0.35f && speed < 0.8f &&
               in->rpm < cfg->stall_rpm) {
      st->stall_timer_ms += dt;
      if (st->stall_timer_ms >= cfg->stall_hold_ms) {
        st->engine_running = 0;
        st->stalled = 1;
        st->stall_timer_ms = 0.0f;
        out->sound_events |= SIG_EVT_ENGINE_STALL;
        out->transitions |= SIG_EVT_ENGINE_STALL;
        sigQueueHaptic(out, 0.42f, 0.18f, 60u, 160u);
      }
    } else {
      st->stall_timer_ms = 0.0f;
    }
  } else {
    st->stall_timer_ms = 0.0f;
  }

  if (st->ignition != prev_ign) {
    out->sound_events |= SIG_EVT_IGN_CHANGE;
    out->transitions |= SIG_EVT_IGN_CHANGE;
    sigQueueHaptic(out, 0.10f, 0.16f, 12u, 28u);
  }

  int powered_acc = (st->ignition != SIG_IGN_OFF);
  int powered_on = (st->ignition == SIG_IGN_ON || st->ignition == SIG_IGN_START);

  /* --- 5. Hazard lights (independent of ignition) ----------------------- */
  if (in->cmd_hazard_toggle) {
    st->hazard_active = !st->hazard_active;
    if (st->hazard_active) {
      if (st->turn_mode == SIG_TMODE_LATCH && st->turn_state != SIG_TURN_OFF) {
        st->saved_turn_state = st->turn_state;
        st->saved_turn_mode = st->turn_mode;
      } else {
        st->saved_turn_state = SIG_TURN_OFF;
        st->saved_turn_mode = SIG_TMODE_NONE;
      }
      st->turn_state = SIG_TURN_OFF;
      st->turn_mode = SIG_TMODE_HAZARD;
      st->lane_flashes_left = 0;
      sigResetTurnTracking(st);
      st->blink_phase = 0.0f;
      st->blink_on = 1;
      st->blink_fresh = 1;
      st->blink_cycle_count = 0;
      out->sound_events |= SIG_EVT_HAZARD_ON;
      out->transitions |= SIG_EVT_HAZARD_ON;
      sigEmitTick(out, 1, in->now_ms);
    } else {
      out->sound_events |= SIG_EVT_HAZARD_OFF;
      out->transitions |= SIG_EVT_HAZARD_OFF;
      if (powered_acc && st->saved_turn_state != SIG_TURN_OFF) {
        st->turn_state = st->saved_turn_state;
        st->turn_mode = st->saved_turn_mode;
        st->blink_phase = 0.0f;
        st->blink_on = 1;
        st->blink_fresh = 1;
        st->blink_cycle_count = 0;
        sigEmitTick(out, 1, in->now_ms);
      } else {
        st->turn_state = SIG_TURN_OFF;
        st->turn_mode = SIG_TMODE_NONE;
        st->blink_phase = 0.0f;
        st->blink_on = 0;
        st->blink_cycle_count = 0;
      }
      st->saved_turn_state = SIG_TURN_OFF;
      st->saved_turn_mode = SIG_TMODE_NONE;
      sigQueueHaptic(out, 0.08f, 0.16f, 12u, 26u);
    }
  }

  /* --- 6. Turn indicator commands (only energized with IGN ACC/ON) ------ */
  if (!powered_acc) {
    if (!st->hazard_active && st->turn_state != SIG_TURN_OFF)
      sigCancelTurn(st, out, 0);
    st->stalk_press_dir = 0;
    st->stalk_hold_ms = 0.0f;
    st->stalk_latched_sent = 0;
  } else {
    if (in->cmd_turn_cancel && !st->hazard_active)
      sigCancelTurn(st, out, 1);

    /* Direct lane-change (3-flash) commands */
    if (in->cmd_lane_left) {
      if (st->turn_state == SIG_TURN_LEFT && st->turn_mode == SIG_TMODE_LANE)
        sigCancelTurn(st, out, 1);
      else if (!st->hazard_active)
        sigEngageTurn(st, out, SIG_TURN_LEFT, SIG_TMODE_LANE, cfg, in->now_ms);
    } else if (in->cmd_lane_right) {
      if (st->turn_state == SIG_TURN_RIGHT && st->turn_mode == SIG_TMODE_LANE)
        sigCancelTurn(st, out, 1);
      else if (!st->hazard_active)
        sigEngageTurn(st, out, SIG_TURN_RIGHT, SIG_TMODE_LANE, cfg, in->now_ms);
    }

    /* Direct latched commands */
    if (in->cmd_latch_left) {
      if (st->turn_state == SIG_TURN_LEFT && st->turn_mode == SIG_TMODE_LATCH)
        sigCancelTurn(st, out, 1);
      else if (!st->hazard_active)
        sigEngageTurn(st, out, SIG_TURN_LEFT, SIG_TMODE_LATCH, cfg, in->now_ms);
    } else if (in->cmd_latch_right) {
      if (st->turn_state == SIG_TURN_RIGHT && st->turn_mode == SIG_TMODE_LATCH)
        sigCancelTurn(st, out, 1);
      else if (!st->hazard_active)
        sigEngageTurn(st, out, SIG_TURN_RIGHT, SIG_TMODE_LATCH, cfg, in->now_ms);
    }

    /* Tap-vs-hold stalk logic:
     *   press edge while same dir active -> cancel immediately
     *   press edge while off/opposite    -> engage LANE (3-flash) immediately
     *   hold >= onetouch_ms              -> promote to LATCH
     *   release before onetouch_ms       -> stays LANE (finishes 3 flashes)
     */
    int left_rise = in->turn_left_held && !st->prev_left_held;
    int right_rise = in->turn_right_held && !st->prev_right_held;
    if (!st->hazard_active) {
      if (left_rise || right_rise) {
        int dir = left_rise ? SIG_TURN_LEFT : SIG_TURN_RIGHT;
        if (st->turn_state == dir) {
          sigCancelTurn(st, out, 1);
          st->stalk_press_dir = 0;
          st->stalk_hold_ms = 0.0f;
          st->stalk_latched_sent = 0;
        } else {
          sigEngageTurn(st, out, dir, SIG_TMODE_LANE, cfg, in->now_ms);
          st->stalk_press_dir = dir;
          st->stalk_hold_ms = 0.0f;
          st->stalk_latched_sent = 0;
        }
      } else if (st->stalk_press_dir != 0) {
        int still = (st->stalk_press_dir == SIG_TURN_LEFT) ? in->turn_left_held
                                                           : in->turn_right_held;
        if (still) {
          st->stalk_hold_ms += dt;
          if (!st->stalk_latched_sent && st->stalk_hold_ms >= cfg->onetouch_ms &&
              st->turn_state == st->stalk_press_dir) {
            st->turn_mode = SIG_TMODE_LATCH;
            st->lane_flashes_left = 0;
            st->stalk_latched_sent = 1;
            out->sound_events |= SIG_EVT_TURN_MODE;
            out->transitions |= SIG_EVT_TURN_MODE;
            sigQueueHaptic(out, 0.07f, 0.14f, 10u, 22u);
          }
        } else {
          st->stalk_press_dir = 0;
          st->stalk_hold_ms = 0.0f;
          st->stalk_latched_sent = 0;
        }
      }
    }
  }
  st->prev_left_held = in->turn_left_held;
  st->prev_right_held = in->turn_right_held;

  /* --- 7. Blink oscillator (1.5 Hz tick-tock) --------------------------- */
  int blinker_running =
      st->hazard_active || (powered_acc && st->turn_state != SIG_TURN_OFF);
  if (blinker_running && st->blink_fresh) {
    /* First frame keeps phase at 0.0 so the initial ON half-cycle is full. */
    st->blink_fresh = 0;
  } else if (blinker_running && dt > 0.0f) {
    int prev_on = st->blink_on;
    st->blink_phase += dt * blink_hz * 0.001f;
    while (st->blink_phase >= 1.0f) {
      st->blink_phase -= 1.0f;
      st->blink_cycle_count++;
      if (!st->hazard_active && st->turn_mode == SIG_TMODE_LANE) {
        if (st->lane_flashes_left > 0)
          st->lane_flashes_left--;
        if (st->lane_flashes_left <= 0) {
          /* Completed 3 full ON+OFF flashes; cancel cleanly without extra tick. */
          sigCancelTurn(st, out, 0);
          blinker_running = 0;
          break;
        }
      }
      if (blinker_running) {
        st->blink_on = 1;
        prev_on = 1;
        sigEmitTick(out, 1, in->now_ms);
      }
    }
    if (blinker_running) {
      int now_on = (st->blink_phase < 0.5f) ? 1 : 0;
      if (prev_on && !now_on) {
        sigEmitTick(out, 0, in->now_ms);
      } else if (!prev_on && now_on && !(out->tick.has_event && out->tick.is_tick)) {
        sigEmitTick(out, 1, in->now_ms);
      }
      st->blink_on = now_on;
    }
  }

  /* --- 8. Turn auto-cancel from steer / yaw-rate history ---------------- */
  if (cfg->auto_cancel_enable && !st->hazard_active && powered_acc &&
      st->turn_mode == SIG_TMODE_LATCH && st->turn_state != SIG_TURN_OFF) {
    float dir_s = (st->turn_state == SIG_TURN_LEFT) ? 1.0f : -1.0f;
    float steer_avg = 0.0f, yaw_avg = 0.0f;
    sigHistoryAvg(st, 8, &steer_avg, &yaw_avg);
    st->turn_elapsed_ms += dt;

    if (speed >= cfg->min_cancel_speed) {
      float steer_in_dir = dir_s * steer_avg;
      float yaw_in_dir = dir_s * yaw_avg;

      /* Accumulate heading change in signaled direction. */
      if (yaw_in_dir > 0.0f)
        st->arm_heading_rad += yaw_in_dir * (dt * 0.001f);

      if (!st->turn_armed) {
        if (steer_in_dir >= cfg->arm_steer || yaw_in_dir >= cfg->arm_yaw_rate)
          st->arm_timer_ms += dt;
        else
          st->arm_timer_ms = 0.0f;

        if (st->arm_timer_ms >= cfg->arm_hold_ms ||
            st->arm_heading_rad >= cfg->arm_heading_rad) {
          st->turn_armed = 1;
          st->cancel_timer_ms = 0.0f;
          st->counter_timer_ms = 0.0f;
        }
      } else if (st->turn_elapsed_ms >= cfg->min_turn_ms) {
        /* Straightened out after turn/lane change? */
        if (sigAbs(steer_avg) <= cfg->cancel_steer &&
            sigAbs(yaw_avg) <= cfg->cancel_yaw_rate) {
          st->cancel_timer_ms += dt;
        } else {
          st->cancel_timer_ms = 0.0f;
        }
        /* Mechanical counter-steer cam click-off? */
        if (steer_in_dir <= -cfg->counter_steer) {
          st->counter_timer_ms += dt;
        } else {
          st->counter_timer_ms = 0.0f;
        }
        if (st->cancel_timer_ms >= cfg->cancel_hold_ms ||
            st->counter_timer_ms >= cfg->counter_hold_ms) {
          sigCancelTurn(st, out, 1);
        }
      }
    } else {
      /* Reset timers while stationary at an intersection so signal stays on. */
      st->cancel_timer_ms = 0.0f;
      st->counter_timer_ms = 0.0f;
    }
  }

  /* --- 9. Headlights & flash-to-pass ------------------------------------ */
  if (in->cmd_lights_cycle) {
    if (st->light_switch == SIG_LIGHT_OFF)
      st->light_switch = SIG_LIGHT_PARKING;
    else if (st->light_switch == SIG_LIGHT_PARKING)
      st->light_switch = SIG_LIGHT_LOW;
    else
      st->light_switch = SIG_LIGHT_OFF;
    out->sound_events |= SIG_EVT_LIGHTS_CLICK;
    out->transitions |= SIG_EVT_LIGHTS_CLICK;
    sigQueueHaptic(out, 0.07f, 0.14f, 10u, 22u);
  }
  if (in->cmd_highbeam_toggle) {
    if (st->light_switch == SIG_LIGHT_LOW) {
      st->light_switch = SIG_LIGHT_HIGH;
      out->sound_events |= SIG_EVT_LIGHTS_CLICK;
      out->transitions |= SIG_EVT_LIGHTS_CLICK;
      sigQueueHaptic(out, 0.08f, 0.16f, 10u, 22u);
    } else if (st->light_switch == SIG_LIGHT_HIGH) {
      st->light_switch = SIG_LIGHT_LOW;
      out->sound_events |= SIG_EVT_LIGHTS_CLICK;
      out->transitions |= SIG_EVT_LIGHTS_CLICK;
      sigQueueHaptic(out, 0.08f, 0.16f, 10u, 22u);
    }
  }
  if (in->flash_to_pass_held && !st->prev_flash_held)
    out->sound_events |= SIG_EVT_FLASH_ON;
  else if (!in->flash_to_pass_held && st->prev_flash_held)
    out->sound_events |= SIG_EVT_FLASH_OFF;
  st->prev_flash_held = in->flash_to_pass_held;

  int lamp_parking = (st->light_switch != SIG_LIGHT_OFF);
  int lamp_low = powered_on && (st->light_switch == SIG_LIGHT_LOW ||
                                st->light_switch == SIG_LIGHT_HIGH);
  int lamp_high =
      (powered_on && st->light_switch == SIG_LIGHT_HIGH) || in->flash_to_pass_held;

  /* Warn if ignition is OFF and lights switch was left ON. */
  int warn_lights = (!powered_acc && st->light_switch != SIG_LIGHT_OFF);
  if (warn_lights && (int)(in->now_ms - st->next_light_chime_ms) >= 0) {
    out->sound_events |= SIG_EVT_CHIME_LIGHTS;
    st->next_light_chime_ms = in->now_ms + 1200u;
  }

  /* --- 10. Brake & emergency-stop lamps --------------------------------- */
  if (!st->brake_lamp_on && brake > SIG_BRAKE_ON)
    st->brake_lamp_on = 1;
  else if (st->brake_lamp_on && brake < SIG_BRAKE_OFF)
    st->brake_lamp_on = 0;

  if (dt > 1.0f && in->prev_speed_ms > 0.0f) {
    float decel = (in->prev_speed_ms - speed) / (dt * 0.001f);
    if (brake >= SIG_EMERG_BRAKE && decel >= SIG_EMERG_DECEL && speed > 5.0f)
      st->emerg_stop_on = 1;
    else if (brake < 0.35f || speed < 2.0f)
      st->emerg_stop_on = 0;
  } else if (brake < 0.35f || speed < 2.0f) {
    st->emerg_stop_on = 0;
  }

  /* --- 11. Reverse lamp ------------------------------------------------- */
  int lamp_reverse = powered_on && !st->park_gear && (in->gear == 0);

  /* --- 12. Horn --------------------------------------------------------- */
  if (in->horn_held && !st->horn_active) {
    st->horn_active = 1;
    out->sound_events |= SIG_EVT_HORN_ON;
    out->transitions |= SIG_EVT_HORN_ON;
  } else if (!in->horn_held && st->horn_active) {
    st->horn_active = 0;
    out->sound_events |= SIG_EVT_HORN_OFF;
    out->transitions |= SIG_EVT_HORN_OFF;
  }

  /* --- 13. Wipers & washer ---------------------------------------------- */
  if (in->cmd_wiper_cycle) {
    st->wiper_mode = (st->wiper_mode + 1) & 3;
    out->sound_events |= SIG_EVT_WIPER_CLICK;
    out->transitions |= SIG_EVT_WIPER_CLICK;
    sigQueueHaptic(out, 0.06f, 0.12f, 10u, 20u);
  }
  int washer_spray = powered_acc && in->washer_held;
  if (in->washer_held && !st->prev_washer_held && powered_acc)
    out->sound_events |= SIG_EVT_WASHER_ON;
  if (washer_spray)
    st->washer_tail_ms = SIG_WASHER_TAIL_MS;
  else if (st->washer_tail_ms > 0.0f)
    st->washer_tail_ms =
        (st->washer_tail_ms > dt) ? (st->washer_tail_ms - dt) : 0.0f;
  st->prev_washer_held = in->washer_held;

  int eff_wiper = st->wiper_mode;
  if (st->washer_tail_ms > 0.0f && eff_wiper < SIG_WIPER_LOW)
    eff_wiper = SIG_WIPER_LOW;

  if (!powered_acc) {
    /* Park blades gently when ignition turns OFF. */
    st->wiper_active_sweep = 0;
    st->wiper_clock_ms = 0.0f;
    st->wiper_pos = 0.0f;
    st->washer_tail_ms = 0.0f;
    washer_spray = 0;
  } else if (eff_wiper == SIG_WIPER_OFF && !st->wiper_active_sweep) {
    st->wiper_clock_ms = 0.0f;
    st->wiper_pos = 0.0f;
  } else {
    float sweep_ms = (eff_wiper == SIG_WIPER_HIGH) ? SIG_WIPER_HI_PERIOD_MS
                                                   : SIG_WIPER_LOW_PERIOD_MS;
    float wait_ms = (eff_wiper == SIG_WIPER_INT) ? SIG_WIPER_INT_WAIT_MS : 0.0f;
    if (!st->wiper_active_sweep) {
      if (eff_wiper != SIG_WIPER_OFF) {
        st->wiper_clock_ms += dt;
        if (st->wiper_clock_ms >= wait_ms) {
          st->wiper_clock_ms = 0.0f;
          st->wiper_active_sweep = 1;
          out->sound_events |= SIG_EVT_WIPER_SWEEP;
        }
      }
      st->wiper_pos = 0.0f;
    } else {
      st->wiper_clock_ms += dt;
      if (st->wiper_clock_ms >= sweep_ms) {
        st->wiper_clock_ms -= sweep_ms;
        if (eff_wiper == SIG_WIPER_LOW || eff_wiper == SIG_WIPER_HIGH) {
          st->wiper_active_sweep = 1;
          out->sound_events |= SIG_EVT_WIPER_SWEEP;
        } else {
          st->wiper_active_sweep = 0;
          st->wiper_clock_ms = 0.0f;
          st->wiper_pos = 0.0f;
        }
      }
      if (st->wiper_active_sweep) {
        float u = sigClamp(st->wiper_clock_ms / sweep_ms, 0.0f, 1.0f);
        float tri = u < 0.5f ? (u * 2.0f) : ((1.0f - u) * 2.0f);
        st->wiper_pos = sigSmooth01(tri);
      }
    }
  }

  /* --- 14. Driving-with-handbrake warning ------------------------------- */
  int warn_hb = st->handbrake_latched && speed > SIG_HB_WARN_SPEED;
  if (warn_hb && (int)(in->now_ms - st->next_hb_chime_ms) >= 0) {
    out->sound_events |= SIG_EVT_CHIME_HANDBRAKE;
    st->next_hb_chime_ms = in->now_ms + 900u;
  }

  /* --- 15. Populate outputs --------------------------------------------- */
  int left_on =
      st->blink_on && (st->hazard_active || st->turn_state == SIG_TURN_LEFT);
  int right_on =
      st->blink_on && (st->hazard_active || st->turn_state == SIG_TURN_RIGHT);

  out->lamp_turn_left = left_on;
  out->lamp_turn_right = right_on;
  out->lamp_hazard = st->hazard_active;
  out->lamp_parking = lamp_parking;
  out->lamp_low = lamp_low;
  out->lamp_high = lamp_high;
  out->lamp_flash = in->flash_to_pass_held ? 1 : 0;
  out->lamp_brake = st->brake_lamp_on;
  out->lamp_emergency_stop = st->emerg_stop_on;
  out->lamp_reverse = lamp_reverse;

  out->dash_turn_left = left_on;
  out->dash_turn_right = right_on;
  out->dash_highbeam = lamp_high;
  out->dash_handbrake = st->handbrake_latched && powered_acc;
  out->dash_park = st->park_gear && powered_acc;
  out->dash_battery = powered_on && !st->engine_running;
  out->dash_check_engine = powered_on && (!st->engine_running || st->stalled);
  out->dash_stall = st->stalled;

  out->warn_handbrake_driving = warn_hb;
  out->warn_lights_left_on = warn_lights;

  out->blink_phase = st->blink_phase;
  out->blink_hz = blink_hz;
  out->blink_on = st->blink_on;
  out->blink_cycle_count = st->blink_cycle_count;

  out->turn_state = st->turn_state;
  out->turn_mode = st->turn_mode;
  out->lane_flashes_left = st->lane_flashes_left;
  out->light_switch = st->light_switch;
  out->wiper_mode = st->wiper_mode;
  out->wiper_pos = st->wiper_pos;
  out->washer_spray = washer_spray;
  out->horn_active = st->horn_active;
  out->horn_freq_lo_hz = SIG_HORN_FREQ_LO_HZ;
  out->horn_freq_hi_hz = SIG_HORN_FREQ_HI_HZ;
  out->ignition = st->ignition;
  out->engine_running = st->engine_running;
  out->stalled = st->stalled;
  out->handbrake_latched = st->handbrake_latched;
  out->park_gear = st->park_gear;

  out->packed_bits = sigPackBits(out);
}

/* --- Gamepad chord decoder (LB/RB modifier combos, conflict-free) --------
 *
 * Modifiers: LB (9) = shift-down on clean tap; RB (10) = shift-up on clean tap.
 * While LB or RB is held and any chord button is pressed, both the modifier
 * and chord button are placed in *out_suppress_mask so driving.h button()
 * hides them from Open1560 (no accidental Reverse/Shift/Camera/Handbrake).
 * On a clean release (< SIG_CHORD_TAP_MS with no chord pressed), a brief
 * synthetic pulse is returned in *out_synthetic_mask for the stock shifter.
 *
 * When in_menu != 0, no combos fire and both masks are 0.
 */
static void sigChordInit(SigChordState *ch) {
  sigZeroBytes(ch, (int)sizeof(*ch));
}

static void sigDecodeGamepad(SigChordState *ch, U raw_buttons, U now_ms,
                             int in_menu, SigInput *out,
                             U *out_suppress_mask, U *out_synthetic_mask) {
  U suppress = 0u, synth = 0u;
  U rise = raw_buttons & ~ch->prev_raw;
  int lb = (int)((raw_buttons >> SIG_PAD_LB) & 1u);
  int rb = (int)((raw_buttons >> SIG_PAD_RB) & 1u);

  if (in_menu) {
    ch->prev_raw = raw_buttons;
    ch->lb_down = ch->rb_down = 0;
    ch->lb_used_chord = ch->rb_used_chord = 0;
    if (out_suppress_mask)
      *out_suppress_mask = 0u;
    if (out_synthetic_mask)
      *out_synthetic_mask = 0u;
    return;
  }

  /* Native Horn on plain X (only when neither modifier is held). */
  if (!lb && !rb && ((raw_buttons >> SIG_PAD_X) & 1u))
    out->horn_held = 1;

  if (lb && !ch->lb_down) {
    ch->lb_down = 1;
    ch->lb_down_ms = now_ms;
    ch->lb_used_chord = 0;
  }
  if (rb && !ch->rb_down) {
    ch->rb_down = 1;
    ch->rb_down_ms = now_ms;
    ch->rb_used_chord = 0;
  }

  /* LB chords (prefer LB if both held to keep behavior deterministic). */
  if (lb) {
    suppress |= (1u << SIG_PAD_LB);
    if ((raw_buttons >> SIG_PAD_DPAD_LEFT) & 1u) {
      out->turn_left_held = 1;
      suppress |= (1u << SIG_PAD_DPAD_LEFT);
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_DPAD_RIGHT) & 1u) {
      out->turn_right_held = 1;
      suppress |= (1u << SIG_PAD_DPAD_RIGHT);
      ch->lb_used_chord = 1;
    }
    if ((rise >> SIG_PAD_DPAD_UP) & 1u) {
      out->cmd_lights_cycle = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_DPAD_UP) & 1u)
      suppress |= (1u << SIG_PAD_DPAD_UP);

    if ((rise >> SIG_PAD_DPAD_DOWN) & 1u) {
      out->cmd_hazard_toggle = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_DPAD_DOWN) & 1u)
      suppress |= (1u << SIG_PAD_DPAD_DOWN);

    if ((rise >> SIG_PAD_A) & 1u) {
      out->cmd_handbrake_toggle = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_A) & 1u)
      suppress |= (1u << SIG_PAD_A);

    if ((rise >> SIG_PAD_B) & 1u) {
      out->cmd_ign_cycle = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_B) & 1u) {
      out->ign_cycle_held = 1;
      suppress |= (1u << SIG_PAD_B);
    }

    if ((rise >> SIG_PAD_X) & 1u) {
      out->cmd_check_left = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_X) & 1u)
      suppress |= (1u << SIG_PAD_X);

    if ((rise >> SIG_PAD_Y) & 1u) {
      out->cmd_check_rear = 1;
      ch->lb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_Y) & 1u)
      suppress |= (1u << SIG_PAD_Y);
  } else if (rb) {
    suppress |= (1u << SIG_PAD_RB);
    if ((rise >> SIG_PAD_DPAD_UP) & 1u) {
      out->cmd_highbeam_toggle = 1;
      ch->rb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_DPAD_UP) & 1u)
      suppress |= (1u << SIG_PAD_DPAD_UP);

    if ((raw_buttons >> SIG_PAD_DPAD_DOWN) & 1u) {
      out->flash_to_pass_held = 1;
      suppress |= (1u << SIG_PAD_DPAD_DOWN);
      ch->rb_used_chord = 1;
    }
    if ((rise >> SIG_PAD_DPAD_RIGHT) & 1u) {
      out->cmd_wiper_cycle = 1;
      ch->rb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_DPAD_RIGHT) & 1u)
      suppress |= (1u << SIG_PAD_DPAD_RIGHT);

    if ((raw_buttons >> SIG_PAD_DPAD_LEFT) & 1u) {
      out->washer_held = 1;
      suppress |= (1u << SIG_PAD_DPAD_LEFT);
      ch->rb_used_chord = 1;
    }
    if ((rise >> SIG_PAD_A) & 1u) {
      out->cmd_park_toggle = 1;
      ch->rb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_A) & 1u)
      suppress |= (1u << SIG_PAD_A);

    if ((raw_buttons >> SIG_PAD_B) & 1u) {
      out->ign_start_held = 1;
      suppress |= (1u << SIG_PAD_B);
      ch->rb_used_chord = 1;
    }
    if ((rise >> SIG_PAD_X) & 1u) {
      out->cmd_check_right = 1;
      ch->rb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_X) & 1u)
      suppress |= (1u << SIG_PAD_X);

    if ((rise >> SIG_PAD_Y) & 1u) {
      out->cmd_turn_cancel = 1;
      ch->rb_used_chord = 1;
    }
    if ((raw_buttons >> SIG_PAD_Y) & 1u)
      suppress |= (1u << SIG_PAD_Y);
  }

  /* Release edge: emit deferred shift tap if no chord button was pressed. */
  if (!lb && ch->lb_down) {
    if (!ch->lb_used_chord && (U)(now_ms - ch->lb_down_ms) < SIG_CHORD_TAP_MS)
      ch->synth_lb_until_ms = now_ms + SIG_CHORD_PULSE_MS;
    ch->lb_down = 0;
    ch->lb_used_chord = 0;
  }
  if (!rb && ch->rb_down) {
    if (!ch->rb_used_chord && (U)(now_ms - ch->rb_down_ms) < SIG_CHORD_TAP_MS)
      ch->synth_rb_until_ms = now_ms + SIG_CHORD_PULSE_MS;
    ch->rb_down = 0;
    ch->rb_used_chord = 0;
  }

  if (ch->synth_lb_until_ms && (int)(ch->synth_lb_until_ms - now_ms) > 0)
    synth |= (1u << SIG_PAD_LB);
  else
    ch->synth_lb_until_ms = 0u;

  if (ch->synth_rb_until_ms && (int)(ch->synth_rb_until_ms - now_ms) > 0)
    synth |= (1u << SIG_PAD_RB);
  else
    ch->synth_rb_until_ms = 0u;

  ch->prev_raw = raw_buttons;
  if (out_suppress_mask)
    *out_suppress_mask = suppress;
  if (out_synthetic_mask)
    *out_synthetic_mask = synth;
}

#endif /* SIGNALS_H */
