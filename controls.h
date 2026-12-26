#ifndef CONTROLS_H
#define CONTROLS_H

/*
 * Canonical input, steering-wheel/pedal/shifter, force-feedback, and assists
 * layer for Midtown Madness Remix.
 *
 * Freestanding 32-bit-friendly C:
 *   - No libc includes, no malloc, no math.h.
 *   - All helpers use the ctrl/CTRL_ prefix to avoid clashing with driving.h
 *     (absolute, bounded, vSin, vCos, smooth, F, I, PTR).
 *   - Explicit zero/copy loops avoid implicit _memset/_memcpy calls under
 *     clang --target=i686-windows-msvc -ffreestanding /nodefaultlib.
 *   - Define CTRL_HOST_TEST before including to build standalone host tests
 *     with gcc -O2 -Wall -Wextra ... -lm.
 *
 * Sign conventions:
 *   - ControlsState.steer: -1.0 = full LEFT, +1.0 = full RIGHT (matches SDL
 *     LX axis -32768..+32767 and Open1560 user-play-1.json telemetry where
 *     Steering < 0 produces yaw_rate > 0 CCW/left; invert flag supported).
 *   - Pedals (throttle, brake, clutch, handbrake): 0.0 = released, 1.0 = full.
 *   - Gears: match mmTransmission::CurrentGear directly:
 *       CTRL_GEAR_NONE = -1, CTRL_GEAR_R = 0, CTRL_GEAR_N = 1,
 *       CTRL_GEAR_1 = 2 .. CTRL_GEAR_6 = 7.
 *   - CtrlFfbRequest.constantForce: -1.0..+1.0 torque along steering axis;
 *     positive pushes RIGHT (+steer), negative pushes LEFT (-steer), so
 *     self-aligning torque opposes steering deflection.
 */

/* --- Minimal freestanding scalar helpers --------------------------------- */

typedef unsigned char ctrlU8;
typedef signed short ctrlS16;
typedef unsigned short ctrlU16;
typedef unsigned int ctrlU32;

static float ctrlAbs(float v) { return v < 0.f ? -v : v; }

static float ctrlClamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static int ctrlClampI(int v, int lo, int hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static float ctrlSmooth(float a, float b, float x) {
  float span = b - a;
  if (span == 0.f)
    return x >= b ? 1.f : 0.f;
  float t = ctrlClamp((x - a) / span, 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}

static void ctrlZero(void *dst, unsigned bytes) {
  ctrlU8 *p = (ctrlU8 *)dst;
  for (unsigned i = 0; i < bytes; i++)
    p[i] = 0;
}

static void ctrlCopyStr(char *dst, const char *src, unsigned cap) {
  if (!cap)
    return;
  unsigned i = 0;
  if (src) {
    while (i + 1u < cap && src[i]) {
      dst[i] = src[i];
      i++;
    }
  }
  dst[i] = '\0';
}

static char ctrlLower(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static int ctrlStrHasCI(const char *hay, const char *needle) {
  if (!hay || !needle || !needle[0])
    return 0;
  for (unsigned i = 0; hay[i]; i++) {
    unsigned j = 0;
    while (needle[j] && hay[i + j] &&
           ctrlLower(hay[i + j]) == ctrlLower(needle[j]))
      j++;
    if (!needle[j])
      return 1;
  }
  return 0;
}

/* Range-reduced natural log for x > 0 (relative error < 1e-6). */
static float ctrlLn(float x) {
  int k = 0;
  float m = x;
  while (m > 1.41421356f) {
    m *= 0.5f;
    k++;
  }
  while (m < 0.70710678f) {
    m *= 2.0f;
    k--;
  }
  float t = (m - 1.f) / (m + 1.f);
  float t2 = t * t;
  float poly = 1.f + t2 * (0.33333333f + t2 * (0.2f + t2 * 0.14285714f));
  return (float)k * 0.69314718f + 2.f * t * poly;
}

/* Range-reduced exp(x) without libc/math.h or bit-punning UB. */
static float ctrlExp(float x) {
  x = ctrlClamp(x, -20.f, 20.f);
  float kf = x * 1.44269504f;
  int k = (int)(kf >= 0.f ? kf + 0.5f : kf - 0.5f);
  float r = x - (float)k * 0.69314718f;
  float p = 1.f + r * (1.f + r * (0.5f + r * (0.16666667f +
                  r * (0.04166667f + r * 0.00833333f))));
  if (k > 0) {
    for (int i = 0; i < k; i++)
      p *= 2.f;
  } else if (k < 0) {
    for (int i = 0; i < -k; i++)
      p *= 0.5f;
  }
  return p;
}

/* Monotonic unit curve: x in [0,1] -> x^exponent in [0,1]. */
static float ctrlPowUnit(float x, float exponent) {
  if (x <= 0.f)
    return 0.f;
  if (x >= 1.f)
    return 1.f;
  if (exponent == 1.f)
    return x;
  if (exponent == 2.f)
    return x * x;
  if (exponent < 0.05f)
    exponent = 0.05f;
  return ctrlClamp(ctrlExp(exponent * ctrlLn(x)), 0.f, 1.f);
}

/* Smooth odd saturation matching tanh(x) up to |x| = 3, clamped to [-1, 1]. */
static float ctrlSoftClip(float x) {
  if (x >= 3.f)
    return 1.f;
  if (x <= -3.f)
    return -1.f;
  float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

/* --- Constants matching SDL3 values (verified in notes/controls.md) ---- */

#define CTRL_SDL_JOY_UNKNOWN 0
#define CTRL_SDL_JOY_GAMEPAD 1
#define CTRL_SDL_JOY_WHEEL 2

#define CTRL_MAX_DEVICES 8
#define CTRL_MAX_AXES 16
#define CTRL_MAX_BUTTONS 64
#define CTRL_MAX_SCANCODES 512

#define CTRL_GEAR_NONE (-1)
#define CTRL_GEAR_R 0
#define CTRL_GEAR_N 1
#define CTRL_GEAR_1 2
#define CTRL_GEAR_2 3
#define CTRL_GEAR_3 4
#define CTRL_GEAR_4 5
#define CTRL_GEAR_5 6
#define CTRL_GEAR_6 7

#define CTRL_HAPTIC_CONSTANT 0x00000001u
#define CTRL_HAPTIC_SINE 0x00000002u
#define CTRL_HAPTIC_SPRING 0x00000080u
#define CTRL_HAPTIC_DAMPER 0x00000100u
#define CTRL_HAPTIC_INERTIA 0x00000200u
#define CTRL_HAPTIC_FRICTION 0x00000400u
#define CTRL_HAPTIC_LEFTRIGHT 0x00000800u
#define CTRL_HAPTIC_INFINITY 0xFFFFFFFFu
#define CTRL_HAPTIC_POLAR 0u
#define CTRL_HAPTIC_CARTESIAN 1u
#define CTRL_HAPTIC_STEERING_AXIS 3u

#define CTRL_INIT_JOYSTICK 0x00000200u
#define CTRL_INIT_HAPTIC 0x00001000u
#define CTRL_INIT_GAMEPAD 0x00002000u

/* SDL3 scancodes (USB HID Keyboard Usage Page). */
#define CTRL_SC_A 4
#define CTRL_SC_C 6
#define CTRL_SC_D 7
#define CTRL_SC_E 8
#define CTRL_SC_H 11
#define CTRL_SC_K 14
#define CTRL_SC_L 15
#define CTRL_SC_N 17
#define CTRL_SC_Q 20
#define CTRL_SC_R 21
#define CTRL_SC_S 22
#define CTRL_SC_V 25
#define CTRL_SC_W 26
#define CTRL_SC_X 27
#define CTRL_SC_Z 29
#define CTRL_SC_1 30
#define CTRL_SC_2 31
#define CTRL_SC_3 32
#define CTRL_SC_4 33
#define CTRL_SC_5 34
#define CTRL_SC_6 35
#define CTRL_SC_0 39
#define CTRL_SC_RETURN 40
#define CTRL_SC_SPACE 44
#define CTRL_SC_MINUS 45
#define CTRL_SC_EQUALS 46
#define CTRL_SC_LEFTBRACKET 47
#define CTRL_SC_RIGHTBRACKET 48
#define CTRL_SC_F1 58
#define CTRL_SC_F2 59
#define CTRL_SC_F3 60
#define CTRL_SC_F4 61
#define CTRL_SC_F5 62
#define CTRL_SC_F6 63
#define CTRL_SC_F7 64
#define CTRL_SC_F8 65
#define CTRL_SC_F9 66
#define CTRL_SC_F10 67
#define CTRL_SC_F11 68
#define CTRL_SC_F12 69
#define CTRL_SC_RIGHT 79
#define CTRL_SC_LEFT 80
#define CTRL_SC_DOWN 81
#define CTRL_SC_UP 82
#define CTRL_SC_LSHIFT 225

/* Standard SDL_Gamepad button indices used by driving.h / mcb.py. */
#define CTRL_PAD_A 0
#define CTRL_PAD_B 1
#define CTRL_PAD_X 2
#define CTRL_PAD_Y 3
#define CTRL_PAD_BACK 4
#define CTRL_PAD_GUIDE 5
#define CTRL_PAD_START 6
#define CTRL_PAD_L3 7
#define CTRL_PAD_R3 8
#define CTRL_PAD_LB 9
#define CTRL_PAD_RB 10
#define CTRL_PAD_DPAD_UP 11
#define CTRL_PAD_DPAD_DOWN 12
#define CTRL_PAD_DPAD_LEFT 13
#define CTRL_PAD_DPAD_RIGHT 14

/* Standard SDL_Gamepad axis indices. */
#define CTRL_PAD_AXIS_LX 0
#define CTRL_PAD_AXIS_LY 1
#define CTRL_PAD_AXIS_RX 2
#define CTRL_PAD_AXIS_RY 3
#define CTRL_PAD_AXIS_LT 4
#define CTRL_PAD_AXIS_RT 5

/* Assist-toggle notification bits returned in ControlsState.assistEvent. */
#define CTRL_EVT_ABS (1u << 0)
#define CTRL_EVT_TC (1u << 1)
#define CTRL_EVT_STAB (1u << 2)
#define CTRL_EVT_BLIP (1u << 3)
#define CTRL_EVT_AUTOCLUTCH (1u << 4)
#define CTRL_EVT_AUTOGEAR (1u << 5)
#define CTRL_EVT_STEER_ASSIST (1u << 6)
#define CTRL_EVT_PRESET (1u << 7)
#define CTRL_EVT_FFB (1u << 8)
#define CTRL_EVT_LINEARITY (1u << 9)
#define CTRL_EVT_WHEEL_RANGE (1u << 10)
#define CTRL_EVT_SHIFTER_MODE (1u << 11)
#define CTRL_EVT_DEVICE_MODE (1u << 12)
#define CTRL_EVT_CAL_LEARN (1u << 13)

/* --- Device abstraction and hotplug manager ---------------------------- */

typedef enum {
  CTRL_DEV_NONE = 0,
  CTRL_DEV_KEYBOARD = 1,
  CTRL_DEV_GAMEPAD = 2,
  CTRL_DEV_WHEEL = 3
} CtrlDeviceKind;

typedef struct {
  int id;             /* SDL_JoystickID (0 = invalid) */
  int isGamepad;      /* SDL_IsGamepad(id) */
  int joystickType;   /* SDL_JoystickType */
  ctrlU16 vendorId;   /* USB VID */
  ctrlU16 productId;  /* USB PID */
  int numAxes;
  int numButtons;
  int numHats;
  int connected;
  int hasHaptic;
  char name[64];
  char path[64];
} CtrlDeviceInfo;

typedef struct {
  CtrlDeviceKind activeKind;
  CtrlDeviceKind forceKind; /* CTRL_DEV_NONE = auto-selection */
  int wheelId;
  int padId;
  int pedalId;   /* optional standalone USB pedals */
  int shifterId; /* optional standalone USB shifter */
  int wheelConnected;
  int padConnected;
  int pedalConnected;
  int shifterConnected;
  int probeIntervalMs;
  ctrlU32 nextProbeMs;
  ctrlU32 lastActivityMs[4];
} CtrlDeviceManager;

static int ctrlIsWheelName(const char *name) {
  if (!name || !name[0])
    return 0;
  /* Guard against generic gamepad names containing words like "driving". */
  if (ctrlStrHasCI(name, "xbox") || ctrlStrHasCI(name, "dualsense") ||
      ctrlStrHasCI(name, "dualshock") || ctrlStrHasCI(name, "switch pro"))
    return 0;
  return ctrlStrHasCI(name, "wheel") || ctrlStrHasCI(name, "g29") ||
         ctrlStrHasCI(name, "g920") || ctrlStrHasCI(name, "g923") ||
         ctrlStrHasCI(name, "g27") || ctrlStrHasCI(name, "g25") ||
         ctrlStrHasCI(name, "dfgt") || ctrlStrHasCI(name, "driving force") ||
         ctrlStrHasCI(name, "thrustmaster") || ctrlStrHasCI(name, "t300") ||
         ctrlStrHasCI(name, "t248") || ctrlStrHasCI(name, "t150") ||
         ctrlStrHasCI(name, "tmx") || ctrlStrHasCI(name, "tx racing") ||
         ctrlStrHasCI(name, "fanatec") || ctrlStrHasCI(name, "moza") ||
         ctrlStrHasCI(name, "simucube") || ctrlStrHasCI(name, "simagic") ||
         ctrlStrHasCI(name, "cammus") || ctrlStrHasCI(name, "pxn") ||
         ctrlStrHasCI(name, "hori") || ctrlStrHasCI(name, "racing") ||
         ctrlStrHasCI(name, "steering");
}

static int ctrlIsShifterName(const char *name) {
  return ctrlStrHasCI(name, "shifter") || ctrlStrHasCI(name, "th8a") ||
         ctrlStrHasCI(name, "th8s") || ctrlStrHasCI(name, "shh") ||
         ctrlStrHasCI(name, "gearbox");
}

static int ctrlIsPedalName(const char *name) {
  return ctrlStrHasCI(name, "pedal") || ctrlStrHasCI(name, "tlcm") ||
         ctrlStrHasCI(name, "t-lcm") || ctrlStrHasCI(name, "heusinkveld") ||
         ctrlStrHasCI(name, "clubsport pedals");
}

static int ctrlIsWheelDevice(const CtrlDeviceInfo *d) {
  if (!d || !d->connected || d->id == 0)
    return 0;
  if (d->joystickType == CTRL_SDL_JOY_WHEEL)
    return 1;
  if (ctrlIsWheelName(d->name))
    return 1;
  /* Vendor IDs known for racing wheels (only if not classified as gamepad). */
  if (!d->isGamepad) {
    if (d->vendorId == 0x0eb7u || /* Fanatec */
        d->vendorId == 0x346eu || /* Moza */
        d->vendorId == 0x16d0u)   /* Simucube / MCS */
      return 1;
    if (d->vendorId == 0x046du && /* Logitech driving wheels */
        (d->productId == 0xc24fu || d->productId == 0xc262u ||
         d->productId == 0xc266u || d->productId == 0xc267u ||
         d->productId == 0xc26eu || d->productId == 0xc298u ||
         d->productId == 0xc299u || d->productId == 0xc29bu ||
         d->productId == 0xc294u))
      return 1;
    if (d->vendorId == 0x044fu && /* Thrustmaster */
        (d->productId == 0xb66eu || d->productId == 0xb66fu ||
         d->productId == 0xb677u || d->productId == 0xb696u ||
         d->productId == 0xb65eu || d->productId == 0xb664u))
      return 1;
  }
  return 0;
}

static void ctrlDevManagerInit(CtrlDeviceManager *m) {
  ctrlZero(m, (unsigned)sizeof(*m));
  m->activeKind = CTRL_DEV_KEYBOARD;
  m->forceKind = CTRL_DEV_NONE;
  m->probeIntervalMs = 350;
}

static int ctrlDevKindAvailable(const CtrlDeviceManager *m, CtrlDeviceKind k) {
  if (k == CTRL_DEV_WHEEL)
    return m->wheelConnected && m->wheelId != 0;
  if (k == CTRL_DEV_GAMEPAD)
    return m->padConnected && m->padId != 0;
  if (k == CTRL_DEV_KEYBOARD)
    return 1;
  return 0;
}

/* Re-scan connected device list (respects probe interval unless force!=0). */
static void ctrlDevManagerRefresh(CtrlDeviceManager *m,
                                  const CtrlDeviceInfo *devs, int count,
                                  ctrlU32 nowMs, int force) {
  if (!force && (int)(nowMs - m->nextProbeMs) < 0)
    return;
  m->nextProbeMs = nowMs + (ctrlU32)m->probeIntervalMs;

  int wheelId = 0, padId = 0, pedalId = 0, shifterId = 0;
  int wheelOk = 0, padOk = 0, pedalOk = 0, shifterOk = 0;

  for (int i = 0; i < count; i++) {
    const CtrlDeviceInfo *d = &devs[i];
    if (!d->connected || d->id == 0)
      continue;
    if (ctrlIsWheelDevice(d)) {
      if (!wheelOk || d->id == m->wheelId) {
        wheelId = d->id;
        wheelOk = 1;
      }
      continue;
    }
    if (!d->isGamepad && ctrlIsShifterName(d->name)) {
      if (!shifterOk || d->id == m->shifterId) {
        shifterId = d->id;
        shifterOk = 1;
      }
      continue;
    }
    if (!d->isGamepad && ctrlIsPedalName(d->name)) {
      if (!pedalOk || d->id == m->pedalId) {
        pedalId = d->id;
        pedalOk = 1;
      }
      continue;
    }
    if (d->isGamepad || d->joystickType == CTRL_SDL_JOY_GAMEPAD) {
      if (!padOk || d->id == m->padId) {
        padId = d->id;
        padOk = 1;
      }
    }
  }

  m->wheelId = wheelId;
  m->wheelConnected = wheelOk;
  m->padId = padId;
  m->padConnected = padOk;
  m->pedalId = pedalId;
  m->pedalConnected = pedalOk;
  m->shifterId = shifterId;
  m->shifterConnected = shifterOk;

  if (m->forceKind != CTRL_DEV_NONE && ctrlDevKindAvailable(m, m->forceKind)) {
    m->activeKind = m->forceKind;
  } else if (!ctrlDevKindAvailable(m, m->activeKind)) {
    if (m->wheelConnected)
      m->activeKind = CTRL_DEV_WHEEL;
    else if (m->padConnected)
      m->activeKind = CTRL_DEV_GAMEPAD;
    else
      m->activeKind = CTRL_DEV_KEYBOARD;
  } else if (m->activeKind == CTRL_DEV_KEYBOARD) {
    /* Promote automatically from keyboard when hardware appears. */
    if (m->wheelConnected)
      m->activeKind = CTRL_DEV_WHEEL;
    else if (m->padConnected)
      m->activeKind = CTRL_DEV_GAMEPAD;
  } else if (m->activeKind == CTRL_DEV_GAMEPAD && m->wheelConnected &&
             m->forceKind == CTRL_DEV_NONE) {
    /* Wheel takes priority on hotplug unless user just touched the pad. */
    if ((int)(nowMs - m->lastActivityMs[CTRL_DEV_GAMEPAD]) > 1500)
      m->activeKind = CTRL_DEV_WHEEL;
  }
}

static void ctrlDevNotifyActivity(CtrlDeviceManager *m, CtrlDeviceKind k,
                                  ctrlU32 nowMs) {
  if (k < CTRL_DEV_KEYBOARD || k > CTRL_DEV_WHEEL)
    return;
  m->lastActivityMs[k] = nowMs;
  if (m->forceKind != CTRL_DEV_NONE)
    return;
  if (ctrlDevKindAvailable(m, k))
    m->activeKind = k;
}

static void ctrlDevHandleDisconnect(CtrlDeviceManager *m, CtrlDeviceKind k) {
  if (k == CTRL_DEV_WHEEL) {
    m->wheelConnected = 0;
    m->wheelId = 0;
  } else if (k == CTRL_DEV_GAMEPAD) {
    m->padConnected = 0;
    m->padId = 0;
  }
  if (!ctrlDevKindAvailable(m, m->activeKind)) {
    if (m->wheelConnected)
      m->activeKind = CTRL_DEV_WHEEL;
    else if (m->padConnected)
      m->activeKind = CTRL_DEV_GAMEPAD;
    else
      m->activeKind = CTRL_DEV_KEYBOARD;
  }
}

/* --- Canonical control state ------------------------------------------- */

typedef struct {
  float steer;         /* -1..+1 (-1 = full LEFT, +1 = full RIGHT) */
  float throttle;      /* 0..1 */
  float brake;         /* 0..1 */
  float clutch;        /* 0..1 (1 = fully pressed / disengaged) */
  float handbrake;     /* 0..1 */
  int shiftUp;         /* 1-frame rising-edge pulse */
  int shiftDown;       /* 1-frame rising-edge pulse */
  int gearRequest;     /* CTRL_GEAR_NONE (-1), R=0, N=1, 1st=2 .. 6th=7 */
  int horn;            /* held 0/1 */
  int camera;          /* pulse 0/1 */
  int lookBack;        /* held 0/1 */
  int lights;          /* pulse 0/1 (toggle/cycle headlights) */
  int indicator;       /* -1 = left pulse, 0 = none, +1 = right pulse */
  int hazard;          /* pulse 0/1 (toggle hazard flashers) */
  int wiper;           /* pulse 0/1 (cycle wiper speed) */
  int start;           /* held 0/1 (pause/menu) */
  int reset;           /* pulse 0/1 (recover/reset car) */
  float wheelAngleDeg; /* virtual/physical wheel angle for HUD/debug */
  float softLockOver;  /* signed overshoot past car lock (-1..+1) */
  int clutchGrind;     /* 1 if shift attempted below clutch threshold */
  ctrlU32 assistEvent; /* CTRL_EVT_* bits triggered this frame */
  CtrlDeviceKind source;
} ControlsState;

static void ctrlStateReset(ControlsState *s) {
  ctrlZero(s, (unsigned)sizeof(*s));
  s->gearRequest = CTRL_GEAR_NONE;
}

/* --- Assists, presets, and toggle keys --------------------------------- */

typedef enum {
  CTRL_PRESET_SIMULATION = 0,
  CTRL_PRESET_REALISTIC = 1,
  CTRL_PRESET_CASUAL = 2,
  CTRL_PRESET_COUNT = 3
} CtrlPreset;

typedef struct {
  int abs;               /* 0=off, 1=on */
  int tractionControl;   /* 0=off, 1=sport, 2=full */
  int stability;         /* 0=off, 1=sport, 2=full */
  int autoBlip;          /* 0=off, 1=rev-match blip on downshift */
  int autoClutch;        /* 0=manual clutch, 1=auto clutch */
  int antiGrind;         /* 0=allow grind (flag only), 1=block un-clutched shift */
  int autoGearbox;       /* 0=manual, 1=automatic */
  float steerAssist;     /* 0..1 speed-sensitive damping/assist */
  float steerLinearity;  /* 0.5..2.5 (1.0 = linear) */
  float ffbStrength;     /* 0..1 overall FFB gain request */
  float ffbDamping;      /* 0..1 damper strength */
  float ffbSpring;       /* 0..1 centering spring strength */
  float ffbFriction;     /* 0..1 static/scrub tyre friction */
  float ffbGainMax;      /* 0.1..1.0 hard safety gain ceiling */
  CtrlPreset preset;
} CtrlAssists;

static void ctrlAssistsApplyPreset(CtrlAssists *a, CtrlPreset preset) {
  a->preset = preset;
  a->ffbGainMax = 1.0f;
  if (preset == CTRL_PRESET_SIMULATION) {
    a->abs = 0;
    a->tractionControl = 0;
    a->stability = 0;
    a->autoBlip = 0;
    a->autoClutch = 0;
    a->antiGrind = 1;
    a->autoGearbox = 0;
    a->steerAssist = 0.0f;
    a->steerLinearity = 1.0f;
    a->ffbStrength = 0.90f;
    a->ffbDamping = 0.18f;
    a->ffbSpring = 0.15f;
    a->ffbFriction = 0.12f;
  } else if (preset == CTRL_PRESET_CASUAL) {
    a->abs = 1;
    a->tractionControl = 2;
    a->stability = 2;
    a->autoBlip = 1;
    a->autoClutch = 1;
    a->antiGrind = 1;
    a->autoGearbox = 1;
    a->steerAssist = 0.70f;
    a->steerLinearity = 1.45f;
    a->ffbStrength = 0.50f;
    a->ffbDamping = 0.30f;
    a->ffbSpring = 0.35f;
    a->ffbFriction = 0.08f;
  } else {
    /* CTRL_PRESET_REALISTIC (default: modern street car feel) */
    a->preset = CTRL_PRESET_REALISTIC;
    a->abs = 1;
    a->tractionControl = 1;
    a->stability = 1;
    a->autoBlip = 0;
    a->autoClutch = 1;
    a->antiGrind = 1;
    a->autoGearbox = 0;
    a->steerAssist = 0.25f;
    a->steerLinearity = 1.0f;
    a->ffbStrength = 0.75f;
    a->ffbDamping = 0.22f;
    a->ffbSpring = 0.25f;
    a->ffbFriction = 0.10f;
  }
}

static void ctrlAssistsInit(CtrlAssists *a) {
  ctrlAssistsApplyPreset(a, CTRL_PRESET_REALISTIC);
}

static void ctrlAssistsClamp(CtrlAssists *a) {
  a->abs = a->abs ? 1 : 0;
  a->tractionControl = ctrlClampI(a->tractionControl, 0, 2);
  a->stability = ctrlClampI(a->stability, 0, 2);
  a->autoBlip = a->autoBlip ? 1 : 0;
  a->autoClutch = a->autoClutch ? 1 : 0;
  a->antiGrind = a->antiGrind ? 1 : 0;
  a->autoGearbox = a->autoGearbox ? 1 : 0;
  a->steerAssist = ctrlClamp(a->steerAssist, 0.f, 1.f);
  a->steerLinearity = ctrlClamp(a->steerLinearity, 0.5f, 2.5f);
  a->ffbGainMax = ctrlClamp(a->ffbGainMax, 0.1f, 1.0f);
  a->ffbStrength = ctrlClamp(a->ffbStrength, 0.f, 1.f);
  a->ffbDamping = ctrlClamp(a->ffbDamping, 0.f, 1.f);
  a->ffbSpring = ctrlClamp(a->ffbSpring, 0.f, 1.f);
  a->ffbFriction = ctrlClamp(a->ffbFriction, 0.f, 1.f);
}

/* --- Wheel axis calibration, combined-pedal detection & lock scaling --- */

typedef struct {
  int axisIndex;       /* -1 = unbound */
  int rawMin;          /* rest (pedal) or full-left (steer) */
  int rawCenter;       /* center (steer or combined pedal) */
  int rawMax;          /* full (pedal) or full-right (steer) */
  int invert;          /* 1 = flip direction */
  int isCentered;      /* 1 = bipolar (-1..1), 0 = unipolar (0..1) */
  float deadzoneLow;   /* inner/rest deadzone (0..0.35) */
  float deadzoneHigh;  /* outer/full deadzone margin (0..0.20) */
  float linearity;     /* <= 0 means inherit CtrlAssists.steerLinearity */
} CtrlAxisCal;

typedef struct {
  int active;
  int hasRestSnapshot;
  int restRaw[CTRL_MAX_AXES];
  int seenMin[CTRL_MAX_AXES];
  int seenMax[CTRL_MAX_AXES];
  int numAxes;
} CtrlAxisLearner;

typedef struct {
  CtrlAxisCal steer;
  CtrlAxisCal throttle;
  CtrlAxisCal brake;
  CtrlAxisCal clutch;
  CtrlAxisCal combinedPedals;
  int useCombinedPedals; /* 1 if throttle/brake share one bipolar axis */
  float wheelRangeDeg;   /* hardware range: 900.f default or 180.f mode */
  float carLockDeg;      /* target car lock-to-lock angle (default 900.f) */
  int matchCarLock;      /* 1 = 1:1 angle scaling when wheelRange >= carLock */
  CtrlAxisLearner learner;
} CtrlWheelCal;

static void ctrlAxisCalInitDefaults(CtrlWheelCal *c) {
  ctrlZero(c, (unsigned)sizeof(*c));
  /* Common DirectInput / Linux hid-lg4ff defaults; learning overrides these. */
  c->steer.axisIndex = 0;
  c->steer.rawMin = -32768;
  c->steer.rawCenter = 0;
  c->steer.rawMax = 32767;
  c->steer.isCentered = 1;
  c->steer.deadzoneLow = 0.01f;
  c->steer.deadzoneHigh = 0.0f;
  c->steer.linearity = 0.f; /* inherit assists.steerLinearity */

  c->throttle.axisIndex = 1;
  c->throttle.rawMin = 32767; /* Logitech/Thrustmaster default: inverted */
  c->throttle.rawCenter = 0;
  c->throttle.rawMax = -32768;
  c->throttle.isCentered = 0;
  c->throttle.deadzoneLow = 0.02f;
  c->throttle.deadzoneHigh = 0.02f;
  c->throttle.linearity = 1.0f;

  c->brake.axisIndex = 2;
  c->brake.rawMin = 32767;
  c->brake.rawCenter = 0;
  c->brake.rawMax = -32768;
  c->brake.isCentered = 0;
  c->brake.deadzoneLow = 0.02f;
  c->brake.deadzoneHigh = 0.02f;
  c->brake.linearity = 1.0f;

  c->clutch.axisIndex = 3;
  c->clutch.rawMin = 32767;
  c->clutch.rawCenter = 0;
  c->clutch.rawMax = -32768;
  c->clutch.isCentered = 0;
  c->clutch.deadzoneLow = 0.04f;
  c->clutch.deadzoneHigh = 0.04f;
  c->clutch.linearity = 1.0f;

  c->combinedPedals.axisIndex = -1;
  c->combinedPedals.rawMin = -32768;
  c->combinedPedals.rawCenter = 0;
  c->combinedPedals.rawMax = 32767;
  c->combinedPedals.isCentered = 1;
  c->combinedPedals.deadzoneLow = 0.03f;
  c->combinedPedals.deadzoneHigh = 0.02f;
  c->combinedPedals.linearity = 1.0f;

  c->useCombinedPedals = 0;
  c->wheelRangeDeg = 900.f;
  c->carLockDeg = 900.f;
  c->matchCarLock = 1;
}

static void ctrlWheelSetMode900(CtrlWheelCal *c) {
  c->wheelRangeDeg = 900.f;
}

static void ctrlWheelSetMode180(CtrlWheelCal *c) {
  c->wheelRangeDeg = 180.f;
}

static void ctrlWheelToggleRangeMode(CtrlWheelCal *c) {
  c->wheelRangeDeg = (c->wheelRangeDeg > 360.f) ? 180.f : 900.f;
}

/* Map raw bipolar axis (e.g. steering wheel) to [-1, +1] with deadzone/curve. */
static float ctrlAxisMapCentered(const CtrlAxisCal *cal, int raw,
                                 float fallbackLinearity) {
  if (!cal || cal->axisIndex < 0)
    return 0.f;
  float c = (float)cal->rawCenter;
  float out;
  if ((float)raw >= c) {
    float span = (float)cal->rawMax - c;
    if (span < 1.f)
      return 0.f;
    out = ((float)raw - c) / span;
  } else {
    float span = c - (float)cal->rawMin;
    if (span < 1.f)
      return 0.f;
    out = ((float)raw - c) / span;
  }
  out = ctrlClamp(out, -1.f, 1.f);
  if (cal->invert)
    out = -out;
  float mag = ctrlAbs(out);
  float dzLo = ctrlClamp(cal->deadzoneLow, 0.f, 0.35f);
  float dzHi = ctrlClamp(cal->deadzoneHigh, 0.f, 0.20f);
  float activeSpan = 1.f - dzLo - dzHi;
  if (activeSpan < 0.05f)
    activeSpan = 0.05f;
  if (mag <= dzLo)
    return 0.f;
  mag = ctrlClamp((mag - dzLo) / activeSpan, 0.f, 1.f);
  float lin = cal->linearity > 0.f ? cal->linearity : fallbackLinearity;
  mag = ctrlPowUnit(mag, lin);
  return out < 0.f ? -mag : mag;
}

/* Map raw unipolar pedal axis (normal OR inverted endpoints) to [0, 1]. */
static float ctrlAxisMapPedal(const CtrlAxisCal *cal, int raw) {
  if (!cal || cal->axisIndex < 0)
    return 0.f;
  float span = (float)(cal->rawMax - cal->rawMin);
  if (ctrlAbs(span) < 1.f)
    return 0.f;
  float t = ((float)raw - (float)cal->rawMin) / span;
  t = ctrlClamp(t, 0.f, 1.f);
  if (cal->invert)
    t = 1.f - t;
  float dzLo = ctrlClamp(cal->deadzoneLow, 0.f, 0.35f);
  float dzHi = ctrlClamp(cal->deadzoneHigh, 0.f, 0.20f);
  float activeSpan = 1.f - dzLo - dzHi;
  if (activeSpan < 0.05f)
    activeSpan = 0.05f;
  if (t <= dzLo)
    return 0.f;
  t = ctrlClamp((t - dzLo) / activeSpan, 0.f, 1.f);
  return ctrlPowUnit(t, cal->linearity > 0.f ? cal->linearity : 1.f);
}

/* Split combined bipolar pedal axis (-1..+1) into throttle/brake (0..1). */
static void ctrlSplitCombinedPedals(float combined, float *outThrottle,
                                    float *outBrake) {
  /* Convention after ctrlAxisMapCentered(invert):
   *   positive -> throttle, negative -> brake. */
  float v = ctrlClamp(combined, -1.f, 1.f);
  *outThrottle = v > 0.f ? v : 0.f;
  *outBrake = v < 0.f ? -v : 0.f;
}

/* Scale normalized wheel deflection against wheel hardware range & car lock. */
static float ctrlWheelScaleSteer(float normWheel, float wheelRangeDeg,
                                 float carLockDeg, int matchCarLock,
                                 float *outAngleDeg, float *outSoftLockOver) {
  normWheel = ctrlClamp(normWheel, -1.f, 1.f);
  if (wheelRangeDeg < 30.f)
    wheelRangeDeg = 180.f;
  if (carLockDeg < 30.f)
    carLockDeg = 180.f;
  float halfWheel = wheelRangeDeg * 0.5f;
  float halfCar = carLockDeg * 0.5f;
  float angleDeg = normWheel * halfWheel;
  if (outAngleDeg)
    *outAngleDeg = angleDeg;
  if (matchCarLock && wheelRangeDeg >= carLockDeg) {
    float raw = angleDeg / halfCar;
    if (outSoftLockOver) {
      if (raw > 1.f)
        *outSoftLockOver = ctrlClamp(raw - 1.f, 0.f, 1.f);
      else if (raw < -1.f)
        *outSoftLockOver = ctrlClamp(raw + 1.f, -1.f, 0.f);
      else
        *outSoftLockOver = 0.f;
    }
    return ctrlClamp(raw, -1.f, 1.f);
  }
  if (outSoftLockOver)
    *outSoftLockOver = 0.f;
  return normWheel;
}

static void ctrlCalBeginLearn(CtrlWheelCal *c, const int *restRaw,
                              int numAxes) {
  if (numAxes > CTRL_MAX_AXES)
    numAxes = CTRL_MAX_AXES;
  if (numAxes < 0)
    numAxes = 0;
  ctrlZero(&c->learner, (unsigned)sizeof(c->learner));
  c->learner.active = 1;
  c->learner.numAxes = numAxes;
  if (restRaw) {
    c->learner.hasRestSnapshot = 1;
    for (int i = 0; i < numAxes; i++) {
      c->learner.restRaw[i] = restRaw[i];
      c->learner.seenMin[i] = restRaw[i];
      c->learner.seenMax[i] = restRaw[i];
    }
  }
}

static void ctrlCalObserve(CtrlWheelCal *c, const int *rawAxes, int numAxes) {
  CtrlAxisLearner *l = &c->learner;
  if (!l->active || !rawAxes)
    return;
  if (numAxes > CTRL_MAX_AXES)
    numAxes = CTRL_MAX_AXES;
  if (!l->hasRestSnapshot) {
    l->hasRestSnapshot = 1;
    l->numAxes = numAxes;
    for (int i = 0; i < numAxes; i++) {
      l->restRaw[i] = rawAxes[i];
      l->seenMin[i] = rawAxes[i];
      l->seenMax[i] = rawAxes[i];
    }
    return;
  }
  if (numAxes > l->numAxes)
    numAxes = l->numAxes;
  for (int i = 0; i < numAxes; i++) {
    if (rawAxes[i] < l->seenMin[i])
      l->seenMin[i] = rawAxes[i];
    if (rawAxes[i] > l->seenMax[i])
      l->seenMax[i] = rawAxes[i];
  }
}

/*
 * Commit observed min/center/max ranges into steer + pedals.
 * Detects combined vs separate pedal axes automatically:
 *   - Candidate steering axis: rests near center (|rest| < 8000) and moves
 *     significantly both sides; picks axis 0 on tie or widest bipolar span.
 *   - Combined pedals: a second non-steering axis that rests near center
 *     (|rest| < 8000) and moves both negative and positive (> 10000 each way),
 *     when fewer than two unipolar pedal axes moved.
 *   - Separate pedals: unipolar axes resting near an extreme (|rest| > 16000)
 *     ordered throttle, brake, clutch (by lowest axis index if unassigned).
 * Returns 1 if at least a steering axis was discovered, 0 otherwise.
 */
static int ctrlCalCommitLearn(CtrlWheelCal *c) {
  CtrlAxisLearner *l = &c->learner;
  if (!l->active || !l->hasRestSnapshot)
    return 0;
  l->active = 0;

  int bipolarAxes[CTRL_MAX_AXES], bipolarCount = 0;
  int unipolarAxes[CTRL_MAX_AXES], unipolarCount = 0;
  int bestSteer = -1, bestSteerSpan = 0;

  for (int i = 0; i < l->numAxes; i++) {
    int rest = l->restRaw[i];
    int mn = l->seenMin[i];
    int mx = l->seenMax[i];
    int span = mx - mn;
    if (span < 12000)
      continue;
    int negSwing = rest - mn;
    int posSwing = mx - rest;
    if (rest > -8000 && rest < 8000 && negSwing > 10000 && posSwing > 10000) {
      bipolarAxes[bipolarCount++] = i;
      if (span > bestSteerSpan ||
          (span == bestSteerSpan && bestSteer != 0 && i == 0)) {
        bestSteer = i;
        bestSteerSpan = span;
      }
    } else if (rest <= -16000 || rest >= 16000) {
      unipolarAxes[unipolarCount++] = i;
    }
  }

  if (bestSteer < 0)
    return 0;

  c->steer.axisIndex = bestSteer;
  c->steer.rawMin = l->seenMin[bestSteer];
  c->steer.rawCenter = l->restRaw[bestSteer];
  c->steer.rawMax = l->seenMax[bestSteer];
  c->steer.isCentered = 1;

  int extraBipolar = -1;
  for (int i = 0; i < bipolarCount; i++) {
    if (bipolarAxes[i] != bestSteer) {
      extraBipolar = bipolarAxes[i];
      break;
    }
  }

  if (unipolarCount < 2 && extraBipolar >= 0) {
    c->useCombinedPedals = 1;
    c->combinedPedals.axisIndex = extraBipolar;
    c->combinedPedals.rawMin = l->seenMin[extraBipolar];
    c->combinedPedals.rawCenter = l->restRaw[extraBipolar];
    c->combinedPedals.rawMax = l->seenMax[extraBipolar];
    c->combinedPedals.isCentered = 1;
    c->throttle.axisIndex = -1;
    c->brake.axisIndex = -1;
  } else {
    c->useCombinedPedals = 0;
    c->combinedPedals.axisIndex = -1;
    CtrlAxisCal *targets[3] = {&c->throttle, &c->brake, &c->clutch};
    for (int t = 0; t < 3; t++) {
      if (t < unipolarCount) {
        int ax = unipolarAxes[t];
        int rest = l->restRaw[ax];
        int mn = l->seenMin[ax];
        int mx = l->seenMax[ax];
        targets[t]->axisIndex = ax;
        targets[t]->isCentered = 0;
        if (rest >= 16000) {
          /* Inverted pedal: rests high, pressing pulls toward seenMin. */
          targets[t]->rawMin = rest;
          targets[t]->rawMax = mn;
        } else {
          /* Normal pedal: rests low, pressing pulls toward seenMax. */
          targets[t]->rawMin = rest;
          targets[t]->rawMax = mx;
        }
        targets[t]->invert = 0;
      } else {
        targets[t]->axisIndex = -1;
      }
    }
  }
  return 1;
}

/* --- Shifter (H-pattern + sequential + auto-clutch + anti-grind) ------- */

typedef enum {
  CTRL_SHIFTER_AUTO = 0,
  CTRL_SHIFTER_SEQUENTIAL = 1,
  CTRL_SHIFTER_H_PATTERN = 2,
  CTRL_SHIFTER_MODE_COUNT = 3
} CtrlShifterMode;

typedef struct {
  int useAnalogGate;     /* 0 = button-per-gate, 1 = 2-axis XY analog gate */
  int gateButtons[7];    /* index 0=R, 1=1st .. 6=6th; -1 = unbound */
  int reverseModButton;  /* optional push-down switch (e.g. Logitech G29/G920) */
  int xAxis;             /* analog H-shifter X axis (-1 = unbound) */
  int yAxis;             /* analog H-shifter Y axis (-1 = unbound) */
  int xLeftThr;          /* < xLeftThr = left column (1/2) */
  int xRightThr;         /* > xRightThr = right column (5/6/R) */
  int yUpThr;            /* < yUpThr = top row (1/3/5) */
  int yDownThr;          /* > yDownThr = bottom row (2/4/6/R) */
  int debounceMs;        /* neutral/gate settle time (default 30 ms) */
  int rawCandidate;      /* last sampled gear before debounce */
  ctrlU32 candidateAtMs;
  int latchedGear;       /* debounced physical gate position (R=0,N=1,1..6=2..7) */
} CtrlHShifter;

typedef struct {
  CtrlShifterMode mode;
  CtrlHShifter hgate;
  int btnShiftUp;
  int btnShiftDown;
  int prevUp;
  int prevDown;
  int prevGear;
  float clutchThreshold; /* required clutch press (0..1) for manual shift */
  float autoClutchPos;   /* virtual clutch position (0=engaged, 1=pressed) */
  int autoClutchTimerMs;
} CtrlShifterState;

static void ctrlShifterInit(CtrlShifterState *sh) {
  ctrlZero(sh, (unsigned)sizeof(*sh));
  sh->mode = CTRL_SHIFTER_SEQUENTIAL;
  for (int i = 0; i < 7; i++)
    sh->hgate.gateButtons[i] = -1;
  sh->hgate.reverseModButton = -1;
  sh->hgate.xAxis = -1;
  sh->hgate.yAxis = -1;
  sh->hgate.xLeftThr = -12000;
  sh->hgate.xRightThr = 12000;
  sh->hgate.yUpThr = -12000;
  sh->hgate.yDownThr = 12000;
  sh->hgate.debounceMs = 30;
  sh->hgate.rawCandidate = CTRL_GEAR_N;
  sh->hgate.latchedGear = CTRL_GEAR_N;
  sh->btnShiftUp = 4;   /* typical right paddle index */
  sh->btnShiftDown = 5; /* typical left paddle index */
  sh->prevGear = CTRL_GEAR_N;
  sh->clutchThreshold = 0.70f;
}

/* Sample raw H-pattern gate without debounce (returns CTRL_GEAR_R..CTRL_GEAR_6). */
static int ctrlHShifterSampleRaw(const CtrlHShifter *h, const int *rawAxes,
                                 int numAxes, const ctrlU8 *buttons,
                                 int numButtons) {
  if (h->useAnalogGate) {
    if (!rawAxes || h->xAxis < 0 || h->yAxis < 0 || h->xAxis >= numAxes ||
        h->yAxis >= numAxes)
      return CTRL_GEAR_N;
    int x = rawAxes[h->xAxis];
    int y = rawAxes[h->yAxis];
    int revMod = (h->reverseModButton >= 0 && h->reverseModButton < numButtons &&
                  buttons && buttons[h->reverseModButton]);
    if (y < h->yUpThr) {
      if (x < h->xLeftThr)
        return CTRL_GEAR_1;
      if (x > h->xRightThr)
        return CTRL_GEAR_5;
      return CTRL_GEAR_3;
    }
    if (y > h->yDownThr) {
      if (x < h->xLeftThr)
        return CTRL_GEAR_2;
      if (x > h->xRightThr)
        return revMod ? CTRL_GEAR_R : CTRL_GEAR_6;
      return CTRL_GEAR_4;
    }
    return CTRL_GEAR_N;
  }

  if (!buttons)
    return CTRL_GEAR_N;
  int revMod = (h->reverseModButton >= 0 && h->reverseModButton < numButtons &&
                buttons[h->reverseModButton]);
  /* Logitech-style: pressing down on 6th engages Reverse if shared. */
  if (revMod && h->gateButtons[6] >= 0 && h->gateButtons[6] < numButtons &&
      buttons[h->gateButtons[6]] && h->gateButtons[0] == h->gateButtons[6])
    return CTRL_GEAR_R;
  /* Check explicit Reverse then 1..6. */
  if (h->gateButtons[0] >= 0 && h->gateButtons[0] < numButtons &&
      buttons[h->gateButtons[0]] &&
      (h->reverseModButton < 0 || revMod ||
       h->gateButtons[0] != h->gateButtons[6]))
    return CTRL_GEAR_R;
  for (int g = 1; g <= 6; g++) {
    int bi = h->gateButtons[g];
    if (bi >= 0 && bi < numButtons && buttons[bi])
      return CTRL_GEAR_N + g; /* 1st=2 .. 6th=7 */
  }
  return CTRL_GEAR_N;
}

static int ctrlHShifterUpdate(CtrlHShifter *h, const int *rawAxes, int numAxes,
                              const ctrlU8 *buttons, int numButtons,
                              ctrlU32 nowMs) {
  int raw = ctrlHShifterSampleRaw(h, rawAxes, numAxes, buttons, numButtons);
  if (raw != h->rawCandidate) {
    h->rawCandidate = raw;
    h->candidateAtMs = nowMs;
  } else if (raw != h->latchedGear &&
             (int)(nowMs - h->candidateAtMs) >= h->debounceMs) {
    h->latchedGear = raw;
  }
  return h->latchedGear;
}

/*
 * Apply shifter + clutch + anti-grind policy to produce final gear/clutch.
 * currentGear uses CTRL_GEAR_R=0, CTRL_GEAR_N=1, CTRL_GEAR_1=2..CTRL_GEAR_6=7.
 * Neutral (pulling out of gear) never requires clutch.
 */
static void ctrlApplyClutchAndGear(CtrlShifterState *sh,
                                   const CtrlAssists *assists,
                                   int currentGear, int requestedGear,
                                   int wantUp, int wantDown, float speedMs,
                                   float rpm, float redline, float dtSec,
                                   ControlsState *out) {
  if (assists->autoClutch) {
    int targetLaunch = (speedMs < 2.0f && rpm < redline * 0.28f &&
                        out->throttle < 0.08f && currentGear != CTRL_GEAR_N);
    if (wantUp || wantDown ||
        (requestedGear != CTRL_GEAR_NONE && requestedGear != currentGear)) {
      sh->autoClutchTimerMs = 140;
    }
    if (sh->autoClutchTimerMs > 0) {
      int stepMs = (int)(dtSec * 1000.f + 0.5f);
      if (stepMs < 1)
        stepMs = 1;
      sh->autoClutchTimerMs -= stepMs;
      if (sh->autoClutchTimerMs < 0)
        sh->autoClutchTimerMs = 0;
    }
    float target = (sh->autoClutchTimerMs > 0 || targetLaunch) ? 1.0f : 0.0f;
    float rate = target > sh->autoClutchPos ? 16.f : 8.f;
    float delta = ctrlClamp(rate * dtSec, 0.f, 1.f);
    sh->autoClutchPos += (target - sh->autoClutchPos) * delta;
    if (sh->autoClutchPos > out->clutch)
      out->clutch = sh->autoClutchPos;
    out->shiftUp = wantUp;
    out->shiftDown = wantDown;
    out->gearRequest = requestedGear;
    out->clutchGrind = 0;
    return;
  }

  /* Manual clutch mode. */
  int shiftAttempt = 0;
  int targetGear = requestedGear;
  if (requestedGear != CTRL_GEAR_NONE && requestedGear != currentGear &&
      requestedGear != CTRL_GEAR_N) {
    shiftAttempt = 1;
  } else if (wantUp && currentGear < CTRL_GEAR_6) {
    targetGear = currentGear + 1;
    if (targetGear != CTRL_GEAR_N)
      shiftAttempt = 1;
  } else if (wantDown && currentGear > CTRL_GEAR_R) {
    targetGear = currentGear - 1;
    if (targetGear != CTRL_GEAR_N)
      shiftAttempt = 1;
  }

  if (shiftAttempt && out->clutch < sh->clutchThreshold) {
    out->clutchGrind = 1;
    if (assists->antiGrind) {
      /* Protect gearbox: block gear engagement until clutch is depressed. */
      out->shiftUp = 0;
      out->shiftDown = 0;
      out->gearRequest = CTRL_GEAR_NONE;
      return;
    }
    /* antiGrind == 0: pass shift request through while flagging grind. */
  } else {
    out->clutchGrind = 0;
  }

  out->shiftUp = wantUp;
  out->shiftDown = wantDown;
  out->gearRequest = requestedGear;
  (void)targetGear;
}

/* --- Wheel button mapping & sampling ----------------------------------- */

typedef struct {
  int horn;
  int camera;
  int lookBack;
  int handbrake;
  int lights;
  int indicatorLeft;
  int indicatorRight;
  int hazard;
  int wiper;
  int start;
  int reset;
} CtrlWheelButtons;

static void ctrlWheelButtonsInit(CtrlWheelButtons *b) {
  ctrlZero(b, (unsigned)sizeof(*b));
  b->handbrake = 0;
  b->lookBack = 1;
  b->horn = 2;
  b->camera = 3;
  b->start = 6;
  b->lights = 7;
  b->indicatorLeft = 8;
  b->indicatorRight = 9;
  b->wiper = 10;
  b->hazard = 11;
  b->reset = 12;
}

typedef struct {
  CtrlWheelButtons btn;
  ctrlU8 prevBtn[CTRL_MAX_BUTTONS];
  int prevCam;
  int prevLights;
  int prevIndL;
  int prevIndR;
  int prevHazard;
  int prevWiper;
  int prevReset;
  int prevStart;
} CtrlWheelInputState;

static int ctrlReadBtn(const ctrlU8 *btns, int count, int idx) {
  return (btns && idx >= 0 && idx < count && btns[idx]) ? 1 : 0;
}

static void ctrlSampleWheel(const CtrlWheelCal *cal, const CtrlAssists *assists,
                            CtrlShifterState *sh, CtrlWheelInputState *ws,
                            const int *rawAxes, int numAxes,
                            const ctrlU8 *buttons, int numButtons,
                            int currentGear, float speedMs, float rpm,
                            float redline, ctrlU32 nowMs, float dtSec,
                            ControlsState *out) {
  ctrlStateReset(out);
  out->source = CTRL_DEV_WHEEL;
  if (dtSec < 0.001f)
    dtSec = 0.016f;
  if (dtSec > 0.1f)
    dtSec = 0.1f;
  if (!rawAxes || numAxes <= 0)
    return;

  float rawSteer = 0.f;
  if (cal->steer.axisIndex >= 0 && cal->steer.axisIndex < numAxes) {
    rawSteer = ctrlAxisMapCentered(&cal->steer, rawAxes[cal->steer.axisIndex],
                                   assists->steerLinearity);
  }
  out->steer = ctrlWheelScaleSteer(rawSteer, cal->wheelRangeDeg,
                                   cal->carLockDeg, cal->matchCarLock,
                                   &out->wheelAngleDeg, &out->softLockOver);

  if (cal->useCombinedPedals && cal->combinedPedals.axisIndex >= 0 &&
      cal->combinedPedals.axisIndex < numAxes) {
    float comb = ctrlAxisMapCentered(
        &cal->combinedPedals, rawAxes[cal->combinedPedals.axisIndex], 1.0f);
    ctrlSplitCombinedPedals(comb, &out->throttle, &out->brake);
  } else {
    if (cal->throttle.axisIndex >= 0 && cal->throttle.axisIndex < numAxes)
      out->throttle =
          ctrlAxisMapPedal(&cal->throttle, rawAxes[cal->throttle.axisIndex]);
    if (cal->brake.axisIndex >= 0 && cal->brake.axisIndex < numAxes)
      out->brake = ctrlAxisMapPedal(&cal->brake, rawAxes[cal->brake.axisIndex]);
  }
  if (cal->clutch.axisIndex >= 0 && cal->clutch.axisIndex < numAxes)
    out->clutch =
        ctrlAxisMapPedal(&cal->clutch, rawAxes[cal->clutch.axisIndex]);

  out->handbrake =
      (float)ctrlReadBtn(buttons, numButtons, ws->btn.handbrake);
  out->lookBack = ctrlReadBtn(buttons, numButtons, ws->btn.lookBack);
  out->horn = ctrlReadBtn(buttons, numButtons, ws->btn.horn);
  out->start = ctrlReadBtn(buttons, numButtons, ws->btn.start);

  int cam = ctrlReadBtn(buttons, numButtons, ws->btn.camera);
  int lgt = ctrlReadBtn(buttons, numButtons, ws->btn.lights);
  int il = ctrlReadBtn(buttons, numButtons, ws->btn.indicatorLeft);
  int ir = ctrlReadBtn(buttons, numButtons, ws->btn.indicatorRight);
  int hz = ctrlReadBtn(buttons, numButtons, ws->btn.hazard);
  int wp = ctrlReadBtn(buttons, numButtons, ws->btn.wiper);
  int rst = ctrlReadBtn(buttons, numButtons, ws->btn.reset);

  out->camera = cam && !ws->prevCam;
  out->lights = lgt && !ws->prevLights;
  out->indicator = (il && !ws->prevIndL) ? -1 : ((ir && !ws->prevIndR) ? 1 : 0);
  out->hazard = hz && !ws->prevHazard;
  out->wiper = wp && !ws->prevWiper;
  out->reset = rst && !ws->prevReset;

  ws->prevCam = cam;
  ws->prevLights = lgt;
  ws->prevIndL = il;
  ws->prevIndR = ir;
  ws->prevHazard = hz;
  ws->prevWiper = wp;
  ws->prevReset = rst;

  int upRaw = ctrlReadBtn(buttons, numButtons, sh->btnShiftUp);
  int dnRaw = ctrlReadBtn(buttons, numButtons, sh->btnShiftDown);
  int wantUp = upRaw && !sh->prevUp;
  int wantDown = dnRaw && !sh->prevDown;
  sh->prevUp = upRaw;
  sh->prevDown = dnRaw;

  int gearReq = CTRL_GEAR_NONE;
  if (sh->mode == CTRL_SHIFTER_H_PATTERN) {
    int gate = ctrlHShifterUpdate(&sh->hgate, rawAxes, numAxes, buttons,
                                  numButtons, nowMs);
    if (gate != sh->prevGear) {
      gearReq = gate;
      sh->prevGear = gate;
    }
    /* Paddles ignored in pure H-pattern unless user toggles mode. */
    wantUp = 0;
    wantDown = 0;
  } else if (sh->mode == CTRL_SHIFTER_AUTO || assists->autoGearbox) {
    wantUp = 0;
    wantDown = 0;
    gearReq = CTRL_GEAR_NONE;
  }

  ctrlApplyClutchAndGear(sh, assists, currentGear, gearReq, wantUp, wantDown,
                         speedMs, rpm, redline, dtSec, out);
}

/* --- Gamepad sampling (preserves existing driving.h + sequential shift) - */

typedef struct {
  float steerDeadzone;
  float triggerDeadzone;
  int prevUp;
  int prevDown;
  int prevCam;
  int prevLights;
  int prevIndL;
  int prevIndR;
  int prevHazard;
  int prevWiper;
  int prevReset;
  int prevClutch;
} CtrlGamepadState;

static void ctrlGamepadInit(CtrlGamepadState *gp) {
  ctrlZero(gp, (unsigned)sizeof(*gp));
  gp->steerDeadzone = 0.06f;
  gp->triggerDeadzone = 0.02f;
}

static float ctrlMapStickAxis(int raw, float dz, float linearity) {
  float norm = ctrlClamp((float)raw / 32767.f, -1.f, 1.f);
  float mag = ctrlAbs(norm);
  if (mag <= dz)
    return 0.f;
  mag = ctrlClamp((mag - dz) / (1.f - dz), 0.f, 1.f);
  mag = ctrlPowUnit(mag, linearity);
  return norm < 0.f ? -mag : mag;
}

static float ctrlMapTrigger(int raw, float dz) {
  float t = ctrlClamp((float)raw / 32767.f, 0.f, 1.f);
  if (t <= dz)
    return 0.f;
  return ctrlClamp((t - dz) / (1.f - dz), 0.f, 1.f);
}

static void ctrlSampleGamepad(CtrlGamepadState *gp, const CtrlAssists *assists,
                              CtrlShifterState *sh, const int rawAxes[6],
                              ctrlU32 buttonsMask, int currentGear,
                              float speedMs, float rpm, float redline,
                              float dtSec, ControlsState *out) {
  ctrlStateReset(out);
  out->source = CTRL_DEV_GAMEPAD;
  if (dtSec < 0.001f)
    dtSec = 0.016f;
  if (dtSec > 0.1f)
    dtSec = 0.1f;

  float speedFactor = ctrlClamp(speedMs / 48.f, 0.f, 1.f);
  float steer = ctrlMapStickAxis(rawAxes[CTRL_PAD_AXIS_LX], gp->steerDeadzone,
                                 assists->steerLinearity);
  /* Optional speed-sensitive steering assist (0 = pure curve, 1 = damped). */
  if (assists->steerAssist > 0.f) {
    float scale = 1.f - assists->steerAssist * 0.42f * speedFactor;
    steer *= scale;
  }
  out->steer = ctrlClamp(steer, -1.f, 1.f);
  out->brake = ctrlMapTrigger(rawAxes[CTRL_PAD_AXIS_LT], gp->triggerDeadzone);
  out->throttle =
      ctrlMapTrigger(rawAxes[CTRL_PAD_AXIS_RT], gp->triggerDeadzone);

  out->handbrake = (float)((buttonsMask >> CTRL_PAD_A) & 1u);
  out->lookBack = (int)((buttonsMask >> CTRL_PAD_B) & 1u);
  out->horn = (int)((buttonsMask >> CTRL_PAD_X) & 1u);
  out->start = (int)((buttonsMask >> CTRL_PAD_START) & 1u);

  int cam = (int)((buttonsMask >> CTRL_PAD_Y) & 1u);
  int up = (int)((buttonsMask >> CTRL_PAD_RB) & 1u);
  int dn = (int)((buttonsMask >> CTRL_PAD_LB) & 1u);
  int il = (int)((buttonsMask >> CTRL_PAD_DPAD_LEFT) & 1u);
  int ir = (int)((buttonsMask >> CTRL_PAD_DPAD_RIGHT) & 1u);
  int lgt = (int)((buttonsMask >> CTRL_PAD_DPAD_UP) & 1u);
  int hz = (int)((buttonsMask >> CTRL_PAD_DPAD_DOWN) & 1u);
  int rst = (int)((buttonsMask >> CTRL_PAD_BACK) & 1u);
  int wp = (int)((buttonsMask >> CTRL_PAD_R3) & 1u);
  int clutchBtn = (int)((buttonsMask >> CTRL_PAD_L3) & 1u);

  out->clutch = (float)clutchBtn;
  out->camera = cam && !gp->prevCam;
  out->lights = lgt && !gp->prevLights;
  out->indicator = (il && !gp->prevIndL) ? -1 : ((ir && !gp->prevIndR) ? 1 : 0);
  out->hazard = hz && !gp->prevHazard;
  out->wiper = wp && !gp->prevWiper;
  out->reset = rst && !gp->prevReset;

  int wantUp = up && !gp->prevUp;
  int wantDown = dn && !gp->prevDown;

  gp->prevCam = cam;
  gp->prevLights = lgt;
  gp->prevIndL = il;
  gp->prevIndR = ir;
  gp->prevHazard = hz;
  gp->prevWiper = wp;
  gp->prevReset = rst;
  gp->prevUp = up;
  gp->prevDown = dn;
  gp->prevClutch = clutchBtn;

  if (assists->autoGearbox) {
    wantUp = 0;
    wantDown = 0;
  }
  ctrlApplyClutchAndGear(sh, assists, currentGear, CTRL_GEAR_NONE, wantUp,
                         wantDown, speedMs, rpm, redline, dtSec, out);
}

/* --- Keyboard fallback + assist toggle key polling --------------------- */

typedef struct {
  float steerPos;
  float throttlePos;
  float brakePos;
  float clutchPos;
  int prevUp;
  int prevDown;
  int prevCam;
  int prevLights;
  int prevIndL;
  int prevIndR;
  int prevHazard;
  int prevWiper;
  int prevReset;
  int prevGears[8];
  ctrlU8 prevAssistKey[16];
} CtrlKeyboardState;

static void ctrlKeyboardInit(CtrlKeyboardState *kb) {
  ctrlZero(kb, (unsigned)sizeof(*kb));
}

static int ctrlKeyDown(const ctrlU8 *keys, int numKeys, int sc) {
  return (keys && sc >= 0 && sc < numKeys && keys[sc]) ? 1 : 0;
}

static float ctrlRampToward(float cur, float target, float upRate,
                            float downRate, float dtSec) {
  float rate = (ctrlAbs(target) > ctrlAbs(cur) ||
                (target * cur < 0.f))
                   ? upRate
                   : downRate;
  float step = rate * dtSec;
  if (cur < target)
    return cur + step > target ? target : cur + step;
  if (cur > target)
    return cur - step < target ? target : cur - step;
  return cur;
}

/*
 * Poll assist/calibration toggle hotkeys (rising edge).
 * Works alongside ANY active device (wheel, gamepad, or keyboard).
 * Returns bitmask of CTRL_EVT_* flags that fired this frame.
 */
static ctrlU32 ctrlPollAssistKeys(CtrlAssists *a, CtrlWheelCal *cal,
                                  CtrlShifterState *sh, CtrlDeviceManager *dm,
                                  CtrlKeyboardState *kb, const ctrlU8 *keys,
                                  int numKeys) {
  ctrlU32 evt = 0;
  const int scs[16] = {CTRL_SC_F5,          CTRL_SC_F6,
                       CTRL_SC_F7,          CTRL_SC_F8,
                       CTRL_SC_F9,          CTRL_SC_F10,
                       CTRL_SC_F11,         CTRL_SC_F12,
                       CTRL_SC_MINUS,       CTRL_SC_EQUALS,
                       CTRL_SC_LEFTBRACKET, CTRL_SC_RIGHTBRACKET,
                       CTRL_SC_F2,          CTRL_SC_F3,
                       CTRL_SC_F4,          CTRL_SC_F1};
  int edge[16];
  for (int i = 0; i < 16; i++) {
    int now = ctrlKeyDown(keys, numKeys, scs[i]);
    edge[i] = now && !kb->prevAssistKey[i];
    kb->prevAssistKey[i] = (ctrlU8)now;
  }
  if (edge[0]) {
    a->abs = !a->abs;
    evt |= CTRL_EVT_ABS;
  }
  if (edge[1]) {
    a->tractionControl = (a->tractionControl + 1) % 3;
    evt |= CTRL_EVT_TC;
  }
  if (edge[2]) {
    a->stability = (a->stability + 1) % 3;
    evt |= CTRL_EVT_STAB;
  }
  if (edge[3]) {
    a->autoBlip = !a->autoBlip;
    evt |= CTRL_EVT_BLIP;
  }
  if (edge[4]) {
    a->autoClutch = !a->autoClutch;
    evt |= CTRL_EVT_AUTOCLUTCH;
  }
  if (edge[5]) {
    a->autoGearbox = !a->autoGearbox;
    evt |= CTRL_EVT_AUTOGEAR;
  }
  if (edge[6]) {
    if (a->steerAssist < 0.2f)
      a->steerAssist = 0.35f;
    else if (a->steerAssist < 0.55f)
      a->steerAssist = 0.70f;
    else
      a->steerAssist = 0.0f;
    evt |= CTRL_EVT_STEER_ASSIST;
  }
  if (edge[7]) {
    ctrlAssistsApplyPreset(
        a, (CtrlPreset)(((int)a->preset + 1) % CTRL_PRESET_COUNT));
    evt |= CTRL_EVT_PRESET;
  }
  if (edge[8]) {
    a->ffbStrength -= 0.05f;
    evt |= CTRL_EVT_FFB;
  }
  if (edge[9]) {
    a->ffbStrength += 0.05f;
    evt |= CTRL_EVT_FFB;
  }
  if (edge[10]) {
    a->steerLinearity -= 0.10f;
    evt |= CTRL_EVT_LINEARITY;
  }
  if (edge[11]) {
    a->steerLinearity += 0.10f;
    evt |= CTRL_EVT_LINEARITY;
  }
  if (edge[12] && cal) {
    ctrlWheelToggleRangeMode(cal);
    evt |= CTRL_EVT_WHEEL_RANGE;
  }
  if (edge[13] && sh) {
    sh->mode =
        (CtrlShifterMode)(((int)sh->mode + 1) % CTRL_SHIFTER_MODE_COUNT);
    evt |= CTRL_EVT_SHIFTER_MODE;
  }
  if (edge[14] && dm) {
    dm->forceKind = (CtrlDeviceKind)(((int)dm->forceKind + 1) % 4);
    evt |= CTRL_EVT_DEVICE_MODE;
  }
  if (edge[15] && cal) {
    if (cal->learner.active)
      ctrlCalCommitLearn(cal);
    else
      ctrlCalBeginLearn(cal, 0, 0);
    evt |= CTRL_EVT_CAL_LEARN;
  }
  ctrlAssistsClamp(a);
  return evt;
}

static void ctrlSampleKeyboard(CtrlKeyboardState *kb, const CtrlAssists *assists,
                               CtrlShifterState *sh, const ctrlU8 *keys,
                               int numKeys, int currentGear, float speedMs,
                               float rpm, float redline, float dtSec,
                               ControlsState *out) {
  ctrlStateReset(out);
  out->source = CTRL_DEV_KEYBOARD;
  if (dtSec < 0.001f)
    dtSec = 0.016f;
  if (dtSec > 0.1f)
    dtSec = 0.1f;

  int left = ctrlKeyDown(keys, numKeys, CTRL_SC_A) ||
             ctrlKeyDown(keys, numKeys, CTRL_SC_LEFT);
  int right = ctrlKeyDown(keys, numKeys, CTRL_SC_D) ||
              ctrlKeyDown(keys, numKeys, CTRL_SC_RIGHT);
  float steerTarget = (float)(right - left);
  float speedScale = 1.f - assists->steerAssist * 0.45f *
                               ctrlClamp(speedMs / 48.f, 0.f, 1.f);
  steerTarget *= speedScale;
  kb->steerPos = ctrlRampToward(kb->steerPos, steerTarget, 3.6f, 5.2f, dtSec);
  float mag = ctrlPowUnit(ctrlAbs(kb->steerPos), assists->steerLinearity);
  out->steer = kb->steerPos < 0.f ? -mag : mag;

  float thrTarget = (ctrlKeyDown(keys, numKeys, CTRL_SC_W) ||
                     ctrlKeyDown(keys, numKeys, CTRL_SC_UP))
                        ? 1.f
                        : 0.f;
  float brkTarget = (ctrlKeyDown(keys, numKeys, CTRL_SC_S) ||
                     ctrlKeyDown(keys, numKeys, CTRL_SC_DOWN))
                        ? 1.f
                        : 0.f;
  float cluTarget = ctrlKeyDown(keys, numKeys, CTRL_SC_LSHIFT) ? 1.f : 0.f;
  kb->throttlePos = ctrlRampToward(kb->throttlePos, thrTarget, 5.5f, 8.0f, dtSec);
  kb->brakePos = ctrlRampToward(kb->brakePos, brkTarget, 6.0f, 8.5f, dtSec);
  kb->clutchPos = ctrlRampToward(kb->clutchPos, cluTarget, 8.0f, 6.0f, dtSec);

  out->throttle = kb->throttlePos;
  out->brake = kb->brakePos;
  out->clutch = kb->clutchPos;
  out->handbrake = ctrlKeyDown(keys, numKeys, CTRL_SC_SPACE) ? 1.f : 0.f;
  out->horn = ctrlKeyDown(keys, numKeys, CTRL_SC_H);
  out->lookBack = ctrlKeyDown(keys, numKeys, CTRL_SC_V);
  out->start = ctrlKeyDown(keys, numKeys, CTRL_SC_RETURN);

  int cam = ctrlKeyDown(keys, numKeys, CTRL_SC_C);
  int lgt = ctrlKeyDown(keys, numKeys, CTRL_SC_L);
  int il = ctrlKeyDown(keys, numKeys, CTRL_SC_Z);
  int ir = ctrlKeyDown(keys, numKeys, CTRL_SC_X);
  int hz = ctrlKeyDown(keys, numKeys, CTRL_SC_N);
  int wp = ctrlKeyDown(keys, numKeys, CTRL_SC_K);
  int rst = ctrlKeyDown(keys, numKeys, CTRL_SC_R);
  int up = ctrlKeyDown(keys, numKeys, CTRL_SC_E);
  int dn = ctrlKeyDown(keys, numKeys, CTRL_SC_Q);

  out->camera = cam && !kb->prevCam;
  out->lights = lgt && !kb->prevLights;
  out->indicator = (il && !kb->prevIndL) ? -1 : ((ir && !kb->prevIndR) ? 1 : 0);
  out->hazard = hz && !kb->prevHazard;
  out->wiper = wp && !kb->prevWiper;
  out->reset = rst && !kb->prevReset;

  int wantUp = up && !kb->prevUp;
  int wantDown = dn && !kb->prevDown;

  kb->prevCam = cam;
  kb->prevLights = lgt;
  kb->prevIndL = il;
  kb->prevIndR = ir;
  kb->prevHazard = hz;
  kb->prevWiper = wp;
  kb->prevReset = rst;
  kb->prevUp = up;
  kb->prevDown = dn;

  /* Direct gear keys: 0 = Neutral, 1..6 = 1st..6th (Reverse via Q downshift). */
  int gearReq = CTRL_GEAR_NONE;
  const int gKeys[7] = {CTRL_SC_0, CTRL_SC_1, CTRL_SC_2, CTRL_SC_3,
                        CTRL_SC_4, CTRL_SC_5, CTRL_SC_6};
  for (int i = 0; i < 7; i++) {
    int down = ctrlKeyDown(keys, numKeys, gKeys[i]);
    if (down && !kb->prevGears[i])
      gearReq = CTRL_GEAR_N + i;
    kb->prevGears[i] = down;
  }

  if (assists->autoGearbox) {
    wantUp = 0;
    wantDown = 0;
    gearReq = CTRL_GEAR_NONE;
  }
  ctrlApplyClutchAndGear(sh, assists, currentGear, gearReq, wantUp, wantDown,
                         speedMs, rpm, redline, dtSec, out);
}

/* --- Force-feedback request stream & rumble fallback ------------------- */

typedef struct {
  float speedMs;
  float steerNorm;       /* -1..+1 (-1 left, +1 right) */
  float steerVelPerSec;  /* d(steerNorm)/dt */
  float satTorqueNorm;   /* optional tyre self-aligning torque (-1..+1, +right) */
  float frontSlipLat;    /* signed lateral slip (-1..+1, +right slide) */
  float frontSlipMag;    /* 0..1+ combined front wheel slip magnitude */
  float rearSlipMag;     /* 0..1+ combined rear wheel slip magnitude */
  float latAccelG;       /* signed lateral accel in g (+rightward) */
  float brake;           /* 0..1 */
  float throttle;        /* 0..1 */
  float handbrake;       /* 0..1 */
  int absActive;         /* 0/1 */
  float kerbImpulse;     /* 0..1 peak suspension spike */
  float impactImpulse;   /* 0..1 crash impulse */
  float impactDir;       /* -1..+1 side bias (0 = symmetric jolt) */
  float shiftJolt;       /* 0..1 gear engagement spike */
  int shiftDir;          /* +1 upshift, -1 downshift, 0 none */
  float softLockOver;    /* signed overshoot past car lock (-1..+1) */
  int onGround;          /* 0..4 wheels contacting road */
  float dtSec;
  ctrlU32 nowMs;
} CtrlFfbInput;

typedef struct {
  float constantForce;  /* -1..+1 signed steering axis torque */
  float springCoeff;    /* 0..1 centering spring gain */
  float springCenter;   /* -1..+1 dynamic center offset */
  float damperCoeff;    /* 0..1 wheel angular velocity damping */
  float frictionCoeff;  /* 0..1 standstill/low-speed dry scrub */
  float periodicMag;    /* 0..1 periodic buzz amplitude (ABS/kerb) */
  float periodicFreqHz; /* 0..40 Hz */
  float rumbleLow;      /* 0..1 fallback low-frequency motor */
  float rumbleHigh;     /* 0..1 fallback high-frequency motor */
  int clamped;          /* 1 if gain clamp or ceiling truncated torque */
} CtrlFfbRequest;

typedef struct {
  float prevConstant;
  float maxSlewPerSec; /* safety rate limit on constant force changes */
  float joltTimer;
  float joltAmp;
  float joltSign;
} CtrlFfbState;

static void ctrlFfbStateInit(CtrlFfbState *st) {
  ctrlZero(st, (unsigned)sizeof(*st));
  st->maxSlewPerSec = 14.0f;
}

static void ctrlFfbCompute(CtrlFfbState *st, const CtrlAssists *assists,
                           const CtrlFfbInput *in, CtrlFfbRequest *out) {
  ctrlZero(out, (unsigned)sizeof(*out));
  float dt = in->dtSec > 0.001f ? (in->dtSec > 0.1f ? 0.1f : in->dtSec) : 0.016f;
  float maxGain = ctrlClamp(assists->ffbGainMax, 0.1f, 1.0f);
  float gain = ctrlClamp(assists->ffbStrength, 0.f, maxGain);
  if (assists->ffbStrength > maxGain)
    out->clamped = 1;

  if (gain <= 0.001f) {
    st->prevConstant = 0.f;
    return;
  }

  float kmh = ctrlAbs(in->speedMs) * 3.6f;
  float groundScale = ctrlClamp((float)in->onGround * 0.35f, 0.f, 1.f);
  if (in->onGround >= 2)
    groundScale = 1.f;
  float speedBuild = ctrlSmooth(4.f, 90.f, kmh);

  /* 1. Self-aligning torque (SAT): opposes steering angle and fades on
   *    excessive front slip (understeer lightness cue!). */
  float sat = 0.f;
  if (ctrlAbs(in->satTorqueNorm) > 0.001f) {
    sat = in->satTorqueNorm;
  } else {
    float gripDrop = 1.f - 0.55f * ctrlSmooth(0.28f, 1.1f, in->frontSlipMag);
    sat = -(in->steerNorm * 0.55f + in->latAccelG * 0.30f -
            in->frontSlipLat * 0.25f) *
          speedBuild * gripDrop;
  }
  sat *= groundScale;

  /* 2. Soft-lock end stop when wheel turns past vehicle lock angle. */
  float endStop = -in->softLockOver * 1.15f;

  /* 3. Short impulse jolts (kerbs, crashes, gear shifts). */
  if (in->impactImpulse > 0.04f) {
    float amp = ctrlClamp(in->impactImpulse, 0.f, 1.f);
    if (amp > st->joltAmp) {
      st->joltAmp = amp;
      st->joltTimer = 0.14f;
      st->joltSign = in->impactDir != 0.f
                         ? (in->impactDir > 0.f ? 1.f : -1.f)
                         : (in->steerNorm >= 0.f ? -1.f : 1.f);
    }
  } else if (in->kerbImpulse > 0.04f && in->kerbImpulse > st->joltAmp) {
    st->joltAmp = ctrlClamp(in->kerbImpulse * 0.55f, 0.f, 0.7f);
    st->joltTimer = 0.06f;
    st->joltSign = (in->nowMs & 1u) ? 1.f : -1.f;
  } else if (in->shiftJolt > 0.04f && in->shiftJolt * 0.35f > st->joltAmp) {
    st->joltAmp = ctrlClamp(in->shiftJolt * 0.35f, 0.f, 0.45f);
    st->joltTimer = 0.045f;
    st->joltSign = in->shiftDir < 0 ? -1.f : 1.f;
  }
  float joltForce = 0.f;
  if (st->joltTimer > 0.f) {
    joltForce = st->joltAmp * st->joltSign;
    st->joltTimer -= dt;
    if (st->joltTimer <= 0.f) {
      st->joltTimer = 0.f;
      st->joltAmp = 0.f;
    }
  }

  float rawConst = (sat + endStop + joltForce) * gain;
  if (ctrlAbs(rawConst) > maxGain)
    out->clamped = 1;
  float targetConst = ctrlSoftClip(rawConst / maxGain) * maxGain;
  float maxStep = st->maxSlewPerSec * dt;
  float delta = targetConst - st->prevConstant;
  if (delta > maxStep)
    targetConst = st->prevConstant + maxStep;
  else if (delta < -maxStep)
    targetConst = st->prevConstant - maxStep;
  st->prevConstant = targetConst;
  out->constantForce = ctrlClamp(targetConst, -1.f, 1.f);

  /* 4. Condition effects (centering spring, velocity damper, dry friction). */
  out->springCoeff =
      ctrlClamp(assists->ffbSpring * (0.20f + 0.80f * speedBuild) *
                    groundScale * gain * 1.25f,
                0.f, maxGain);
  out->springCenter = ctrlClamp(-in->frontSlipLat * 0.35f, -0.5f, 0.5f);
  out->damperCoeff = ctrlClamp(
      assists->ffbDamping * (0.65f + 0.35f * speedBuild) * gain * 1.25f, 0.f,
      maxGain);
  float standStill = 1.f - ctrlSmooth(2.f, 22.f, kmh);
  out->frictionCoeff =
      ctrlClamp(assists->ffbFriction * (0.35f + 0.65f * standStill) *
                    groundScale * gain * 1.25f,
                0.f, maxGain);

  /* 5. Periodic ripple for ABS lockup modulation or kerb chatter. */
  if (in->absActive && in->brake > 0.25f && kmh > 10.f) {
    out->periodicMag = ctrlClamp(0.28f * in->brake * gain, 0.f, maxGain);
    out->periodicFreqHz = 8.5f;
  } else if (in->kerbImpulse > 0.08f && kmh > 8.f) {
    out->periodicMag = ctrlClamp(0.45f * in->kerbImpulse * gain, 0.f, maxGain);
    out->periodicFreqHz = ctrlClamp(14.f + kmh * 0.16f, 14.f, 34.f);
  }

  /* 6. Graceful fallback to dual-motor rumble (SDL_RumbleJoystick/Gamepad). */
  float slipMag = in->frontSlipMag > in->rearSlipMag ? in->frontSlipMag
                                                     : in->rearSlipMag;
  float rLow = ctrlAbs(sat) * 0.32f + in->kerbImpulse * 0.55f +
               in->impactImpulse * 0.95f + in->shiftJolt * 0.50f +
               in->brake * speedBuild * 0.28f;
  float rHigh = ctrlSmooth(0.20f, 0.95f, slipMag) * 0.55f +
                in->impactImpulse * 0.70f + in->shiftJolt * 0.25f +
                (in->absActive ? in->brake * 0.30f : 0.f) +
                in->handbrake * speedBuild * 0.18f;
  out->rumbleLow = ctrlClamp(rLow * gain, 0.f, maxGain);
  out->rumbleHigh = ctrlClamp(rHigh * gain, 0.f, maxGain);
}

/* --- Encoders back into driving.h's SDL_GetGamepadAxis/Button ABI ------ */

static ctrlS16 ctrlEncodeGamepadAxis(const ControlsState *s, int axisId) {
  if (axisId == CTRL_PAD_AXIS_LX)
    return (ctrlS16)ctrlClampI((int)(s->steer * 32767.f), -32768, 32767);
  if (axisId == CTRL_PAD_AXIS_LT)
    return (ctrlS16)ctrlClampI((int)(s->brake * 32767.f), 0, 32767);
  if (axisId == CTRL_PAD_AXIS_RT)
    return (ctrlS16)ctrlClampI((int)(s->throttle * 32767.f), 0, 32767);
  return 0;
}

static int ctrlEncodeGamepadButton(const ControlsState *s, int buttonId) {
  if (buttonId == CTRL_PAD_A)
    return s->handbrake > 0.5f;
  if (buttonId == CTRL_PAD_B)
    return s->lookBack;
  if (buttonId == CTRL_PAD_X)
    return s->horn;
  if (buttonId == CTRL_PAD_Y)
    return s->camera;
  if (buttonId == CTRL_PAD_START)
    return s->start;
  if (buttonId == CTRL_PAD_RB)
    return s->shiftUp;
  if (buttonId == CTRL_PAD_LB)
    return s->shiftDown;
  return 0;
}

#endif /* CONTROLS_H */
