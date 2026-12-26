#include <math.h>
#include <stdio.h>
#include <string.h>

#define CTRL_HOST_TEST 1
#include "controls.h"

static int g_fails = 0;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, (msg));                  \
      g_fails++;                                                               \
    }                                                                          \
  } while (0)

#define CHECK_NEAR(a, b, tol, msg)                                             \
  do {                                                                         \
    float _a = (a), _b = (b), _t = (tol);                                      \
    if (fabsf(_a - _b) > _t) {                                                 \
      fprintf(stderr, "FAIL line %d: %s (got %.6f, want %.6f, tol %.6f)\n",    \
              __LINE__, (msg), (double)_a, (double)_b, (double)_t);            \
      g_fails++;                                                               \
    }                                                                          \
  } while (0)

static void test_pow_curve(void) {
  CHECK_NEAR(ctrlPowUnit(0.f, 1.8f), 0.f, 1e-6f, "pow(0) == 0");
  CHECK_NEAR(ctrlPowUnit(1.f, 1.8f), 1.f, 1e-6f, "pow(1) == 1");
  CHECK_NEAR(ctrlPowUnit(0.5f, 1.0f), 0.5f, 1e-6f, "pow linear");
  CHECK_NEAR(ctrlPowUnit(0.5f, 2.0f), 0.25f, 1e-6f, "pow square");
  for (int i = 1; i < 20; i++) {
    float x = (float)i / 20.f;
    CHECK_NEAR(ctrlPowUnit(x, 1.5f), powf(x, 1.5f), 5e-4f, "pow 1.5 accuracy");
    CHECK_NEAR(ctrlPowUnit(x, 0.7f), powf(x, 0.7f), 5e-4f, "pow 0.7 accuracy");
  }
}

static void test_device_selection_and_hotplug(void) {
  CtrlDeviceManager dm;
  ctrlDevManagerInit(&dm);

  CtrlDeviceInfo devs[3];
  ctrlZero(devs, (unsigned)sizeof(devs));
  /* Device 0: Xbox gamepad */
  devs[0].id = 1;
  devs[0].isGamepad = 1;
  devs[0].joystickType = CTRL_SDL_JOY_GAMEPAD;
  devs[0].vendorId = 0x045eu;
  devs[0].productId = 0x02eau;
  devs[0].connected = 1;
  ctrlCopyStr(devs[0].name, "Xbox One Controller", sizeof(devs[0].name));
  CHECK(!ctrlIsWheelDevice(&devs[0]), "Xbox pad must not classify as wheel");

  /* Device 1: Logitech G29 wheel */
  devs[1].id = 2;
  devs[1].isGamepad = 0;
  devs[1].joystickType = CTRL_SDL_JOY_WHEEL;
  devs[1].vendorId = 0x046du;
  devs[1].productId = 0xc24fu;
  devs[1].connected = 1;
  devs[1].hasHaptic = 1;
  ctrlCopyStr(devs[1].name, "Logitech G29 Driving Force Racing Wheel",
              sizeof(devs[1].name));
  CHECK(ctrlIsWheelDevice(&devs[1]), "G29 must classify as wheel");

  /* Device 2: Standalone USB shifter */
  devs[2].id = 3;
  devs[2].isGamepad = 0;
  devs[2].joystickType = CTRL_SDL_JOY_UNKNOWN;
  devs[2].connected = 1;
  ctrlCopyStr(devs[2].name, "SHH Newt Shifter", sizeof(devs[2].name));
  CHECK(!ctrlIsWheelDevice(&devs[2]), "Shifter must not classify as wheel");

  /* Start with only gamepad attached. */
  ctrlDevManagerRefresh(&dm, devs, 1, 100, 1);
  CHECK(dm.activeKind == CTRL_DEV_GAMEPAD, "pad selected when alone");
  CHECK(dm.padId == 1, "padId == 1");

  /* Hotplug wheel after pad went idle. */
  ctrlDevNotifyActivity(&dm, CTRL_DEV_GAMEPAD, 200);
  ctrlDevManagerRefresh(&dm, devs, 3, 2500, 1);
  CHECK(dm.activeKind == CTRL_DEV_WHEEL, "wheel overrides idle pad");
  CHECK(dm.wheelId == 2 && dm.shifterId == 3, "wheel and shifter detected");

  /* Disconnect wheel -> immediate fallback to gamepad. */
  ctrlDevHandleDisconnect(&dm, CTRL_DEV_WHEEL);
  CHECK(dm.activeKind == CTRL_DEV_GAMEPAD, "fallback to pad on wheel unplug");

  /* Disconnect pad -> fallback to keyboard. */
  ctrlDevHandleDisconnect(&dm, CTRL_DEV_GAMEPAD);
  CHECK(dm.activeKind == CTRL_DEV_KEYBOARD, "fallback to keyboard when none");

  /* Re-check VID/PID fallback even when SDL joystickType is UNKNOWN. */
  devs[1].joystickType = CTRL_SDL_JOY_UNKNOWN;
  ctrlCopyStr(devs[1].name, "HID Device", sizeof(devs[1].name));
  CHECK(ctrlIsWheelDevice(&devs[1]), "G29 VID/PID fallback detects wheel");
}

static void test_axis_calibration_separate_and_combined(void) {
  CtrlWheelCal cal;
  ctrlAxisCalInitDefaults(&cal);

  /* 1. Separate pedals (inverted Logitech-style rest=+32767, full=-32768). */
  int restSep[4] = {120, 32700, 32600, 32500};
  ctrlCalBeginLearn(&cal, restSep, 4);
  int sweepL[4] = {-32700, -32600, 32600, 32500};
  int sweepR[4] = {32650, 32700, -32400, -32200};
  ctrlCalObserve(&cal, sweepL, 4);
  ctrlCalObserve(&cal, sweepR, 4);
  CHECK(ctrlCalCommitLearn(&cal) == 1, "separate calibration succeeds");
  CHECK(!cal.useCombinedPedals, "separate pedals not flagged combined");
  CHECK(cal.steer.axisIndex == 0, "steer axis == 0");
  CHECK(cal.throttle.axisIndex == 1 && cal.brake.axisIndex == 2 &&
            cal.clutch.axisIndex == 3,
        "throttle/brake/clutch discovered in order");
  CHECK_NEAR(ctrlAxisMapCentered(&cal.steer, 120, 1.0f), 0.f, 1e-5f,
             "learned center maps to 0");
  CHECK_NEAR(ctrlAxisMapCentered(&cal.steer, -32700, 1.0f), -1.f, 1e-4f,
             "full left maps to -1");
  CHECK_NEAR(ctrlAxisMapCentered(&cal.steer, 32650, 1.0f), 1.f, 1e-4f,
             "full right maps to +1");
  CHECK_NEAR(ctrlAxisMapPedal(&cal.throttle, 32700), 0.f, 1e-5f,
             "inverted throttle rest -> 0");
  CHECK_NEAR(ctrlAxisMapPedal(&cal.throttle, -32600), 1.f, 1e-4f,
             "inverted throttle full -> 1");
  CHECK_NEAR(ctrlAxisMapPedal(&cal.brake, 0), 0.5f, 0.03f,
             "inverted brake mid -> ~0.5");

  /* 2. Combined pedal axis (axis 1 rests near 0, swings both ways). */
  ctrlAxisCalInitDefaults(&cal);
  int restComb[2] = {0, -200};
  ctrlCalBeginLearn(&cal, restComb, 2);
  int combA[2] = {-32768, 32000};
  int combB[2] = {32767, -32000};
  ctrlCalObserve(&cal, combA, 2);
  ctrlCalObserve(&cal, combB, 2);
  CHECK(ctrlCalCommitLearn(&cal) == 1, "combined calibration succeeds");
  CHECK(cal.useCombinedPedals == 1, "combined pedals detected");
  CHECK(cal.combinedPedals.axisIndex == 1, "combined axis == 1");

  float combVal = ctrlAxisMapCentered(&cal.combinedPedals, 16000, 1.0f);
  float thr = 0.f, brk = 0.f;
  ctrlSplitCombinedPedals(combVal, &thr, &brk);
  CHECK(thr > 0.4f && brk == 0.f, "positive combined -> throttle only");
  combVal = ctrlAxisMapCentered(&cal.combinedPedals, -16000, 1.0f);
  ctrlSplitCombinedPedals(combVal, &thr, &brk);
  CHECK(brk > 0.4f && thr == 0.f, "negative combined -> brake only");
}

static void test_deadzone_linearity_and_lock_scaling(void) {
  CtrlAxisCal ax;
  ctrlZero(&ax, (unsigned)sizeof(ax));
  ax.axisIndex = 0;
  ax.rawMin = -32768;
  ax.rawCenter = 0;
  ax.rawMax = 32767;
  ax.deadzoneLow = 0.10f;
  ax.deadzoneHigh = 0.10f;
  ax.linearity = 2.0f;

  CHECK_NEAR(ctrlAxisMapCentered(&ax, 3000, 1.0f), 0.f, 1e-6f,
             "inside inner deadzone -> 0");
  CHECK_NEAR(ctrlAxisMapCentered(&ax, -3000, 1.0f), 0.f, 1e-6f,
             "inside negative deadzone -> 0");
  /* Midpoint of [0.10, 0.90] is 0.50 -> normalized 0.50 -> ^2 = 0.25. */
  CHECK_NEAR(ctrlAxisMapCentered(&ax, 16384, 1.0f), 0.25f, 0.01f,
             "midpoint after deadzone with linearity=2.0 -> 0.25");
  /* Past outer deadzone saturation (0.92 * 32767) -> exact 1.0. */
  CHECK_NEAR(ctrlAxisMapCentered(&ax, 30200, 1.0f), 1.0f, 1e-6f,
             "outer deadzone saturates to 1.0");

  /* 900 deg wheel with 540 deg car lock -> 1:1 scaling + soft-lock cue. */
  float ang = 0.f, over = 0.f;
  float st = ctrlWheelScaleSteer(0.6f, 900.f, 540.f, 1, &ang, &over);
  CHECK_NEAR(ang, 270.f, 1e-3f, "0.6 of 900 deg -> +270 deg");
  CHECK_NEAR(st, 1.0f, 1e-4f, "270 deg hits full lock on 540 deg car");
  CHECK_NEAR(over, 0.f, 1e-4f, "right at lock has 0 overshoot");

  st = ctrlWheelScaleSteer(0.9f, 900.f, 540.f, 1, &ang, &over);
  CHECK_NEAR(st, 1.0f, 1e-6f, "clamped at +1 past car lock");
  CHECK(over > 0.45f, "soft-lock overshoot reported");

  /* 180 deg wheel mode on 900 deg car stretches full lock edge-to-edge. */
  st = ctrlWheelScaleSteer(-0.5f, 180.f, 900.f, 1, &ang, &over);
  CHECK_NEAR(ang, -45.f, 1e-3f, "180 mode -0.5 -> -45 deg");
  CHECK_NEAR(st, -0.5f, 1e-4f, "180 wheel reaches full lock range");
  CHECK_NEAR(over, 0.f, 1e-6f, "no soft-lock overshoot on smaller wheel");

  /* Mode helpers toggle 900 vs 180 cleanly. */
  CtrlWheelCal cal;
  ctrlAxisCalInitDefaults(&cal);
  ctrlWheelSetMode180(&cal);
  CHECK_NEAR(cal.wheelRangeDeg, 180.f, 1e-4f, "setMode180 sets 180 deg");
  ctrlWheelSetMode900(&cal);
  CHECK_NEAR(cal.wheelRangeDeg, 900.f, 1e-4f, "setMode900 sets 900 deg");
}

static void test_sample_wheel_end_to_end(void) {
  CtrlWheelCal cal;
  CtrlAssists a;
  CtrlShifterState sh;
  CtrlWheelInputState ws;
  ControlsState out;
  ctrlAxisCalInitDefaults(&cal);
  ctrlAssistsInit(&a);
  ctrlShifterInit(&sh);
  ctrlZero(&ws, (unsigned)sizeof(ws));
  ctrlWheelButtonsInit(&ws.btn);

  /* Combined pedals + sequential paddles + button pulses. */
  cal.useCombinedPedals = 1;
  cal.combinedPedals.axisIndex = 1;
  cal.combinedPedals.rawMin = -32768;
  cal.combinedPedals.rawCenter = 0;
  cal.combinedPedals.rawMax = 32767;
  cal.combinedPedals.isCentered = 1;
  cal.combinedPedals.deadzoneLow = 0.02f;
  cal.combinedPedals.deadzoneHigh = 0.0f;
  cal.combinedPedals.linearity = 1.0f;
  cal.wheelRangeDeg = 900.f;
  cal.carLockDeg = 540.f;
  cal.matchCarLock = 1;

  int axes[4] = {19660, 24000, 0, 32767}; /* right turn ~0.6, throttle ~0.73 */
  ctrlU8 btns[20];
  ctrlZero(btns, (unsigned)sizeof(btns));
  btns[sh.btnShiftUp] = 1;
  btns[ws.btn.lights] = 1;
  btns[ws.btn.indicatorLeft] = 1;
  btns[ws.btn.wiper] = 1;
  btns[ws.btn.hazard] = 1;
  btns[ws.btn.reset] = 1;
  btns[ws.btn.camera] = 1;

  ctrlSampleWheel(&cal, &a, &sh, &ws, axes, 4, btns, 20, CTRL_GEAR_2, 20.f,
                  5500.f, 6500.f, 1000, 0.016f, &out);
  CHECK(out.source == CTRL_DEV_WHEEL, "wheel source set");
  CHECK_NEAR(out.steer, 1.0f, 0.03f, "900->540 scales 0.6 to full lock");
  CHECK(out.throttle > 0.68f && out.brake == 0.f, "combined throttle active");
  CHECK(out.shiftUp == 1 && out.lights == 1 && out.indicator == -1 &&
            out.wiper == 1 && out.hazard == 1 && out.reset == 1 &&
            out.camera == 1,
        "rising-edge wheel pulses emitted");

  /* Second frame with buttons held must not re-fire pulses. */
  ctrlSampleWheel(&cal, &a, &sh, &ws, axes, 4, btns, 20, CTRL_GEAR_2, 20.f,
                  5500.f, 6500.f, 1016, 0.016f, &out);
  CHECK(out.shiftUp == 0 && out.lights == 0 && out.indicator == 0 &&
            out.wiper == 0 && out.hazard == 0 && out.reset == 0 &&
            out.camera == 0,
        "held wheel buttons do not re-trigger pulses");
}

static void test_shifter_h_pattern_and_clutch(void) {
  CtrlShifterState sh;
  ctrlShifterInit(&sh);
  sh.mode = CTRL_SHIFTER_H_PATTERN;
  /* Logitech-style: 6th and Reverse share button 17 with push-down mod 18. */
  sh.hgate.gateButtons[0] = 17;
  sh.hgate.gateButtons[1] = 12;
  sh.hgate.gateButtons[2] = 13;
  sh.hgate.gateButtons[3] = 14;
  sh.hgate.gateButtons[4] = 15;
  sh.hgate.gateButtons[5] = 16;
  sh.hgate.gateButtons[6] = 17;
  sh.hgate.reverseModButton = 18;
  sh.hgate.debounceMs = 30;

  ctrlU8 btns[20];
  ctrlZero(btns, (unsigned)sizeof(btns));

  /* Engage 3rd gate (btn 14) and settle past debounce. */
  btns[14] = 1;
  CHECK(ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 100) == CTRL_GEAR_N,
        "debounce holds Neutral initially");
  CHECK(ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 135) == CTRL_GEAR_3,
        "3rd gear latched after debounce");

  /* Push down Reverse (btn 17 + mod 18). */
  btns[14] = 0;
  btns[17] = 1;
  btns[18] = 1;
  ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 200);
  CHECK(ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 240) == CTRL_GEAR_R,
        "push-down Reverse gate detected");

  /* Release mod -> 6th gear. */
  btns[18] = 0;
  ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 300);
  CHECK(ctrlHShifterUpdate(&sh.hgate, 0, 0, btns, 20, 340) == CTRL_GEAR_6,
        "6th gear detected without push-down mod");

  /* Analog 2-axis H-gate sanity check. */
  CtrlHShifter ag;
  ctrlZero(&ag, (unsigned)sizeof(ag));
  ag.useAnalogGate = 1;
  ag.xAxis = 0;
  ag.yAxis = 1;
  ag.xLeftThr = -12000;
  ag.xRightThr = 12000;
  ag.yUpThr = -12000;
  ag.yDownThr = 12000;
  ag.reverseModButton = 0;
  int a1[2] = {-20000, -20000};
  int a4[2] = {0, 20000};
  int aN[2] = {0, 0};
  int aR[2] = {20000, 20000};
  ctrlU8 mod[1] = {1};
  CHECK(ctrlHShifterSampleRaw(&ag, a1, 2, 0, 0) == CTRL_GEAR_1, "analog 1st");
  CHECK(ctrlHShifterSampleRaw(&ag, a4, 2, 0, 0) == CTRL_GEAR_4, "analog 4th");
  CHECK(ctrlHShifterSampleRaw(&ag, aN, 2, 0, 0) == CTRL_GEAR_N, "analog N");
  CHECK(ctrlHShifterSampleRaw(&ag, aR, 2, mod, 1) == CTRL_GEAR_R, "analog R");

  /* Anti-grind: block shift when autoClutch=0, antiGrind=1, clutch=0. */
  CtrlAssists a;
  ctrlAssistsApplyPreset(&a, CTRL_PRESET_SIMULATION);
  ControlsState out;
  ctrlStateReset(&out);
  out.clutch = 0.0f;
  ctrlApplyClutchAndGear(&sh, &a, CTRL_GEAR_2, CTRL_GEAR_3, 0, 0, 20.f, 4500.f,
                         6500.f, 0.016f, &out);
  CHECK(out.clutchGrind == 1 && out.gearRequest == CTRL_GEAR_NONE,
        "anti-grind blocks un-clutched shift");

  /* Depress clutch -> shift succeeds cleanly. */
  out.clutch = 0.85f;
  ctrlApplyClutchAndGear(&sh, &a, CTRL_GEAR_2, CTRL_GEAR_3, 0, 0, 20.f, 4500.f,
                         6500.f, 0.016f, &out);
  CHECK(out.clutchGrind == 0 && out.gearRequest == CTRL_GEAR_3,
        "clutch depressed allows shift");

  /* Raw mode (antiGrind=0) flags grind yet passes request through. */
  a.antiGrind = 0;
  out.clutch = 0.0f;
  ctrlApplyClutchAndGear(&sh, &a, CTRL_GEAR_2, CTRL_GEAR_3, 0, 0, 20.f, 4500.f,
                         6500.f, 0.016f, &out);
  CHECK(out.clutchGrind == 1 && out.gearRequest == CTRL_GEAR_3,
        "raw mode allows shift while flagging grind");

  /* Auto-clutch always succeeds and presses virtual clutch. */
  a.autoClutch = 1;
  out.clutch = 0.0f;
  ctrlApplyClutchAndGear(&sh, &a, CTRL_GEAR_2, CTRL_GEAR_3, 0, 0, 20.f, 4500.f,
                         6500.f, 0.016f, &out);
  CHECK(out.clutchGrind == 0 && out.gearRequest == CTRL_GEAR_3 &&
            out.clutch > 0.f,
        "auto-clutch engages virtual clutch cleanly");
}

static void test_assists_and_ffb(void) {
  CtrlAssists a;
  ctrlAssistsInit(&a);
  CHECK(a.preset == CTRL_PRESET_REALISTIC, "default preset is Realistic");
  CHECK(a.abs == 1 && a.tractionControl == 1 && a.stability == 1 &&
            a.autoClutch == 1 && a.antiGrind == 1 && a.autoGearbox == 0,
        "Realistic defaults sane");
  CHECK_NEAR(a.steerLinearity, 1.0f, 1e-6f, "Realistic linearity 1.0");
  CHECK(a.ffbStrength > 0.f && a.ffbStrength <= a.ffbGainMax,
        "Realistic FFB gain within ceiling");

  ctrlAssistsApplyPreset(&a, CTRL_PRESET_SIMULATION);
  CHECK(a.abs == 0 && a.tractionControl == 0 && a.stability == 0 &&
            a.autoClutch == 0 && a.steerAssist == 0.f,
        "Simulation disables electronic aids");

  ctrlAssistsApplyPreset(&a, CTRL_PRESET_CASUAL);
  CHECK(a.autoGearbox == 1 && a.autoBlip == 1 && a.autoClutch == 1 &&
            a.tractionControl == 2,
        "Casual enables driver aids");

  /* Toggle keys fire once on rising edge. */
  CtrlWheelCal cal;
  CtrlShifterState sh;
  CtrlDeviceManager dm;
  CtrlKeyboardState kb;
  ctrlAxisCalInitDefaults(&cal);
  ctrlShifterInit(&sh);
  ctrlDevManagerInit(&dm);
  ctrlKeyboardInit(&kb);
  ctrlU8 keys[CTRL_MAX_SCANCODES];
  ctrlZero(keys, (unsigned)sizeof(keys));
  keys[CTRL_SC_F5] = 1;
  ctrlAssistsApplyPreset(&a, CTRL_PRESET_REALISTIC);
  ctrlU32 e1 = ctrlPollAssistKeys(&a, &cal, &sh, &dm, &kb, keys,
                                  CTRL_MAX_SCANCODES);
  ctrlU32 e2 = ctrlPollAssistKeys(&a, &cal, &sh, &dm, &kb, keys,
                                  CTRL_MAX_SCANCODES);
  CHECK((e1 & CTRL_EVT_ABS) && a.abs == 0 && e2 == 0,
        "F5 toggles ABS once per press");

  /* FFB sign, safety clamp, and rumble fallback. */
  CtrlFfbState fst;
  ctrlFfbStateInit(&fst);
  fst.maxSlewPerSec = 100.f; /* let single frame reach target in unit test */
  a.ffbGainMax = 0.6f;
  a.ffbStrength = 0.9f; /* exceeds max -> clamped flag expected */
  CtrlFfbInput fin;
  ctrlZero(&fin, (unsigned)sizeof(fin));
  fin.speedMs = 30.f;
  fin.steerNorm = 0.8f; /* turned right */
  fin.latAccelG = 0.7f;
  fin.onGround = 4;
  fin.dtSec = 0.016f;
  fin.softLockOver = 0.5f;
  CtrlFfbRequest fout;
  ctrlFfbCompute(&fst, &a, &fin, &fout);
  CHECK(fout.clamped == 1, "gain above ceiling sets clamped flag");
  CHECK(fout.constantForce < 0.f && fabsf(fout.constantForce) <= 0.601f,
        "right turn + overshoot produces left-restoring clamped torque");
  CHECK(fout.rumbleLow >= 0.f && fout.rumbleLow <= 0.601f,
        "rumble fallback obeys ceiling");
  CHECK(fout.springCoeff > 0.f && fout.damperCoeff > 0.f,
        "condition effects populated at speed");
}

static void test_gamepad_and_keyboard_fallback(void) {
  CtrlAssists a;
  CtrlShifterState sh;
  CtrlGamepadState gp;
  CtrlKeyboardState kb;
  ControlsState out;
  ctrlAssistsInit(&a);
  ctrlShifterInit(&sh);
  ctrlGamepadInit(&gp);
  ctrlKeyboardInit(&kb);

  /* Gamepad sequential shift up + steer + trigger. */
  int axes[6] = {-16384, 0, 0, 0, 0, 32767};
  ctrlU32 btns = (1u << CTRL_PAD_RB) | (1u << CTRL_PAD_X);
  ctrlSampleGamepad(&gp, &a, &sh, axes, btns, CTRL_GEAR_2, 18.f, 5500.f,
                    6500.f, 0.016f, &out);
  CHECK(out.source == CTRL_DEV_GAMEPAD, "source == gamepad");
  CHECK(out.steer < -0.3f && out.throttle > 0.99f, "pad steer/throttle");
  CHECK(out.shiftUp == 1 && out.horn == 1, "pad RB shiftUp + X horn");
  CHECK(ctrlEncodeGamepadAxis(&out, CTRL_PAD_AXIS_RT) >= 32760,
        "encode RT back to SDL");
  CHECK(ctrlEncodeGamepadButton(&out, CTRL_PAD_RB) == 1,
        "encode RB back to SDL");

  /* Keyboard fallback: W + A + Space + E + direct 3rd gear. */
  ctrlU8 keys[CTRL_MAX_SCANCODES];
  ctrlZero(keys, (unsigned)sizeof(keys));
  keys[CTRL_SC_W] = 1;
  keys[CTRL_SC_A] = 1;
  keys[CTRL_SC_SPACE] = 1;
  keys[CTRL_SC_E] = 1;
  keys[CTRL_SC_3] = 1;
  ctrlSampleKeyboard(&kb, &a, &sh, keys, CTRL_MAX_SCANCODES, CTRL_GEAR_2, 10.f,
                     3000.f, 6500.f, 0.05f, &out);
  CHECK(out.source == CTRL_DEV_KEYBOARD, "source == keyboard");
  CHECK(out.steer < 0.f && out.throttle > 0.f && out.handbrake == 1.f,
        "keyboard ramps steer/throttle and holds handbrake");
  CHECK(out.shiftUp == 1 && out.gearRequest == CTRL_GEAR_3,
        "keyboard shift pulse + direct gear 3");
}

int main(void) {
  test_pow_curve();
  test_device_selection_and_hotplug();
  test_axis_calibration_separate_and_combined();
  test_deadzone_linearity_and_lock_scaling();
  test_sample_wheel_end_to_end();
  test_shifter_h_pattern_and_clutch();
  test_assists_and_ffb();
  test_gamepad_and_keyboard_fallback();
  if (g_fails) {
    fprintf(stderr, "FAILED: %d check(s)\n", g_fails);
    return 1;
  }
  printf("controls_test: all checks passed\n");
  return 0;
}
