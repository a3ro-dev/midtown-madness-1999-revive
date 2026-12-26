// Open1560 build 104 only. The public .map and .pdb shipped with the engine
// define these offsets. Both the launcher and the DLL check the build.
typedef unsigned char Byte;
__declspec(dllimport) Byte *__stdcall GetModuleHandleA(const char *);
__declspec(dllimport) short originalAxis(void *,
                                         int) __asm__("_SDL_GetGamepadAxis");
__declspec(dllimport) _Bool
originalButton(void *, int) __asm__("_SDL_GetGamepadButton");
__declspec(dllimport) _Bool originalRumble(void *, unsigned short,
                                           unsigned short,
                                           U) __asm__("_SDL_RumbleGamepad");
__declspec(dllimport) _Bool SDL_GamepadConnected(void *);
__declspec(dllimport) int *SDL_GetGamepads(int *);
__declspec(dllimport) void *SDL_OpenGamepad(int);
__declspec(dllimport) void SDL_CloseGamepad(void *);
__declspec(dllimport) void SDL_free(void *);
// Hotplug guard: the game keeps the SDL_Gamepad* it opened at start-up. If the
// pad drops off USB and re-enumerates (that handle is then dead), reopen the
// first available gamepad and serve reads from it until the game restarts.
static void *padRevived, *padDead, *padSource;
static U padNextProbe;
static void *livePad(void *pad) {
  if (pad && SDL_GamepadConnected(pad))
    return pad;
  if (padRevived && SDL_GamepadConnected(padRevived))
    return padRevived;
  if (pad != padDead || padRevived) {
    padDead = pad;
    padNextProbe = (U)SDL_GetTicks();
    if (padRevived)
      SDL_CloseGamepad(padRevived);
    padRevived = 0;
  }
  U now = (U)SDL_GetTicks();
  if ((int)(now - padNextProbe) >= 0) {
    padNextProbe = now + 350;
    int count = 0;
    int *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count && !padRevived; i++)
      padRevived = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
    if (padRevived)
      SDL_Log("Drive: physical pad reconnected");
  }
  return padRevived;
}
#define FIELD(t, p, i) (*(t *)((p) + (i)))
#define F(p, i) FIELD(float, p, i)
#define I(p, i) FIELD(int, p, i)
#define PTR(p, i) FIELD(Byte *, p, i)
int _fltused = 0;
static Byte *image, *lastSim;
static int menu = 1, gear, ready;
static float previousDamage, previousSpeed;
static U previousTime;
static void *controller;
static int stick[4];
static float absolute(float v) { return v < 0 ? -v : v; }
static float bounded(float v, float a, float b) {
  return v < a ? a : v > b ? b : v;
}
#include "sfx.h"
#include "suspension.h"
#include "agent.h"
#include "controls.h"
#include "damage.h"
#include "signals.h"
#include "vehicle.h"
#include "npc_bridge.h"

static VehState vehicle;
static DmgState damageModel;
static float damageBraking;
static DmgVec3 priorLocalVelocity;
static SigState signals;
static SigOutput signalOutput;
static U signalButtons;
static NpcShm *npc;
static U npcNext;

static void usePad(void *pad) {
  if (controller != pad) {
    controller = pad;
    rumbleLive = rumbleOk = 0;
    rumbleAt = (U)SDL_GetTicks() - 55;
    signalButtons = 0;
    for (int i = 0; i < 4; i++)
      stick[i] = 0;
  }
}

static void publishNpc(Byte *sim, U now) {
  if ((int)(now - npcNext) < 0)
    return;
  npcNext = now + (npc ? 50 : 1000);
  if (!npc) {
    void *file = CreateFileA("npc.bin", 0xc0000000, 3, 0, 4, 0, 0);
    if (file == (void *)-1)
      return;
    void *map = CreateFileMappingA(file, 0, 4, 0, sizeof(NpcShm), 0);
    CloseHandle(file);
    if (!map)
      return;
    npc = MapViewOfFile(map, 6, 0, 0, sizeof(NpcShm));
    CloseHandle(map);
    if (!npc)
      return;
  }
  U flags = (signalOutput.lamp_turn_left ? NPC_PFLAG_SIG_LEFT : 0) |
            (signalOutput.lamp_turn_right ? NPC_PFLAG_SIG_RIGHT : 0) |
            (signalOutput.lamp_hazard ? NPC_PFLAG_HAZARD : 0) |
            (gear == 0 ? NPC_PFLAG_REVERSE : 0);
  static NpcState state;
  static U last;
  U applied = 0;
  if (sim) {
    npcPollCmds(&state, npc, now);
    applied = npcApply(image, &state, now, (now - last) * .001f);
  } else {
    state.applyEnabled = 0;
    for (int i = 0; i < NPC_CACHE_MAX; i++)
      state.base[i].id = 0;
  }
  last = now;
  npcCollect(image, sim, flags, now, applied, npc);
}

static void driveIdle(int inMenu, U now) {
  menu = inMenu;
  lastSim = 0;
  steerSpeed = 0;
  signalButtons = 0;
  if (controller && rumbleLive) {
    originalRumble(controller, 0, 0, 0);
    rumbleLive = 0;
  }
  agentIdle(inMenu, now);
  if (npc && (npc->flags & NPC_FLAG_TELEMETRY_VALID)) {
    npcNext = now;
    publishNpc(0, now);
  }
}

static U physicalSignalButtons(void *pad) {
  U mask = 0;
  if (pad && (originalButton(pad, CTRL_PAD_L3) ||
              originalButton(pad, CTRL_PAD_R3))) {
    for (int id = CTRL_PAD_DPAD_UP; id <= CTRL_PAD_DPAD_RIGHT; id++)
      if (originalButton(pad, id))
        mask |= 1u << id;
    if (originalButton(pad, CTRL_PAD_L3))
      mask <<= 16;
  }
  return mask;
}

static void updateSignals(Byte *s, U now, U elapsed, float speed, float rpm,
                          int next, int reset) {
  SigInput in;
  sigZeroBytes(&in, sizeof in);
  if (reset)
    sigInit(&signals);
  U held = agentDriving() ? 0 : physicalSignalButtons(controller);
  U pressed = reset ? 0 : held & ~signalButtons;
  signalButtons = held;
  in.now_ms = now;
  in.dt_ms = (float)elapsed;
  in.speed_ms = speed;
  in.prev_speed_ms = previousSpeed;
  in.steer_left = -F(s, 6156);
  in.yaw_rate_left = F(s, 300);
  in.brake = F(s, 6148);
  in.throttle = F(s, 5852);
  in.rpm = rpm;
  in.gear = next;
  in.auto_gear = I(s, 5920);
  in.horn_held = I(s, 7948) != 0;
  in.turn_left_held = (held >> (16 + CTRL_PAD_DPAD_LEFT)) & 1;
  in.turn_right_held = (held >> (16 + CTRL_PAD_DPAD_RIGHT)) & 1;
  in.cmd_lights_cycle = (pressed >> (16 + CTRL_PAD_DPAD_UP)) & 1;
  in.cmd_hazard_toggle = (pressed >> (16 + CTRL_PAD_DPAD_DOWN)) & 1;
  in.cmd_highbeam_toggle = (pressed >> CTRL_PAD_DPAD_UP) & 1;
  in.flash_to_pass_held = (held >> CTRL_PAD_DPAD_DOWN) & 1;
  in.cmd_wiper_cycle = (pressed >> CTRL_PAD_DPAD_RIGHT) & 1;
  in.washer_held = (held >> CTRL_PAD_DPAD_LEFT) & 1;
  int relay = signalOutput.dash_turn_left || signalOutput.dash_turn_right;
  sigStep(&signals, &in, 0, &signalOutput);
  if (!reset && !relay && (signalOutput.dash_turn_left || signalOutput.dash_turn_right)) CUE(relay,.065f,0);
  if (!reset && signalOutput.haptic.triggered)
    addPulse(now, signalOutput.haptic.hold_ms, signalOutput.haptic.total_ms,
             signalOutput.haptic.low, signalOutput.haptic.high, 0, 0);
}

static Byte *simulation(void) {
  if (!image) {
    Byte *base = GetModuleHandleA(0);
    if (I(base, I(base, 60) + 8) != 0x69e5f91d)
      return 0;
    image = base;
  }
  if (I(image, 0x2d4858 + 276) != -1)
    return 0;
  Byte *manager = PTR(image, 0x28dbc0);
  Byte *game = manager ? PTR(manager, 32) : 0;
  Byte *player = game ? PTR(game, 32) : 0;
  if (!player)
    return 0;
  Byte *sim = player + 56 + 80;
  if (PTR(sim, 5884 + 32) != sim || PTR(sim, 5760 + 116) != sim)
    return 0;
  return sim;
}
static void updateCar(void) {
  Byte *s = simulation();
  menu = 0;
  U now = (U)SDL_GetTicks();
  usePad(livePad(padSource));
  if (!s) {
    driveIdle(0, now);
    return;
  }
  initSfx();
  int next = I(s, 5884 + 200);
  float speed = absolute(F(s, 6192)), damage = F(s, 6272), limit = F(s, 6292);
  float rpm = F(s, 5760 + 104), redline = F(s, 5760 + 40);
  if (next < 0 || next > 8 ||
      !(speed >= 0 && speed < 220 && limit > 0 && redline > 0 &&
        rpm >= 0 && rpm < 30000 && damage >= 0 && damage < 1.e9f)) {
    driveIdle(0, now);
    return;
  }
  int reset = s != lastSim || now - previousTime > 200;
  if (reset) {
    SDL_Log("Drive: gear=%d auto=%d speed=%d rpm=%d damage=%d/%d", next,
            I(s, 5920), (int)speed, (int)rpm, (int)damage, (int)limit);
    lastSim = s;
    gear = next;
    previousSpeed = speed;
    previousDamage = damage;
    ready = 1;
  }
  float added = damage - previousDamage;
  if (reset || (damage == 0 && previousDamage > 0))
    vehicle.lastSimPtr = 0;
  VehInput vehicleInput = vehDefaultInput();
  vehicleInput.steer = bounded((float)rawStick / 32767.f, -1.f, 1.f);
  vehicleInput.wetness = I(image, 0x2d4858 + 100) == 2 ? 1.f : 0.f;
  U elapsed = reset ? 0 : now - previousTime;
  float dt = (float)elapsed * .001f;
  vehStepFromSim(&vehicle, s, &vehicleInput, dt);

  DmgVec3 local = {
    F(s,284)*F(s,160) + F(s,288)*F(s,164) + F(s,292)*F(s,168),
    F(s,284)*F(s,172) + F(s,288)*F(s,176) + F(s,292)*F(s,180),
    -(F(s,284)*F(s,184) + F(s,288)*F(s,188) + F(s,292)*F(s,192))
  };
  DmgImpactEvent impactEvent;
  impactEvent.accepted = 0;
  if (reset || (damage == 0 && previousDamage > 0)) {
    DmgCarSpec spec = dmgDefaultSpec();
    spec.mass = F(s, 6188);
    spec.wheelbase = vehicle.spec->wheelbase;
    spec.drivetrainType = vehicle.spec->drivetrain;
    spec.yawInertia = vehicle.spec->yawInertia;
    spec.track = (vehicle.spec->trackFront + vehicle.spec->trackRear) * .5f;
    spec.width = spec.track + .28f;
    spec.length = spec.wheelbase + 1.55f;
    spec.engineRear = vehicle.spec->id == VEH_CAR_VPFER;
    spec.numForwardGears = vehicle.spec->forwardGears;
    dmgInit(&damageModel, &spec);
  } else if (added > 0 && FIELD(short, s, 6238)) {
    DmgImpact impact;
    if (dmgImpactFromDelta(&damageModel.spec, added, priorLocalVelocity, local,
                           &impact))
      dmgApplyImpact(&damageModel, &impact, &impactEvent);
  }
  priorLocalVelocity = local;
  damageBraking = F(s,6148);
  dmgStep(&damageModel, dt, F(s, 5852), speed, rpm / redline);
  updateSignals(s, now, elapsed, speed, rpm, next, reset);
  if (!reset && (impactEvent.accepted || added > limit * .002f)) {
    // Impact: heavy low thump with a sharp high crack, tail scales with force.
    quietUntil = now + 170;
    float strength =
        bounded(added / limit * 6.f + absolute(previousSpeed - speed) * .05f,
                .12f, 1.f);
    if (impactEvent.accepted && impactEvent.severity>strength) strength=impactEvent.severity;
    if (strength > .48f) CUE(crush,.32f*strength,1);
    else CUE(dent,.09f+.31f*strength,1);
    if (impactEvent.accepted)
      addPulse(now, 30, (U)bounded(impactEvent.durationMs, 55, 220),
               impactEvent.hapticThump, impactEvent.hapticScrape,
               .22f * impactEvent.severity, .10f * impactEvent.severity);
    else
      addPulse(now, 42, 60 + (U)(strength * 130.f),
               .30f + .68f * strength, .16f + .58f * strength,
               .22f * strength, .10f * strength);
    SDL_Log("Drive: impact zone=%d pull=%d power=%d damage=%.1f strength=%d",
            impactEvent.accepted ? impactEvent.hitZone : -1,
            (int)(damageModel.effects.steeringOffset*1000),
            (int)(damageModel.effects.enginePower*100), added,
            (int)(strength * 100.f));
  } else if (next != gear) {
    CUE(shift,I(s,5920)?.085f:.14f,0);
    // Gear engagement: every shift has a distinct, short mechanical feel.
    // Upshift = low clunk + high tick. Downshift = rev blip + low thump.
    // Neutral/reverse/engage-from-N = clicks and two-tap thunk.
    SDL_Log("Drive: shift %d to %d rpm=%d auto=%d", gear, next, (int)rpm,
            I(s, 5920));
    quietUntil = now + 70;
    float q = I(s, 5920) ? .72f : 1.f; // automatic shifts slightly softer
    if (next >= 2 && gear <= 1) {
      addPulse(now, 16, 42, .18f * q, .08f * q, 0, 0);
      addPulse(now + 52, 20, 86, .44f * q, .24f * q, .12f * q, .03f * q);
    } else if (next == 1) {
      addPulse(now, 18, 46, .10f * q, .16f * q, 0, 0);
    } else if (next == 0) {
      addPulse(now, 20, 36, .20f * q, .10f * q, 0, 0);
      addPulse(now + 48, 24, 90, .36f * q, .16f * q, .10f * q, 0);
    } else if (next > gear) {
      addPulse(now, 22, 96, .52f * q, .26f * q, .16f * q, .04f * q);
    } else {
      addPulse(now, 26, 122, .46f * q, .24f * q, .28f * q, .03f * q);
    }
  } else if (!I(s, 5920) && ready && next >= 2 && speed > 4 &&
             rpm > redline * .91f) {
    quietUntil = now + 40;
    addPulse(now, 22, 44, 0, .17f, 0, 0);
    ready = 0;
  }
  if (rpm < redline * .78f)
    ready = 1;
  road(s, speed, now, now - previousTime, reset);
  float wobble=0;
  for(int i=0;i<4;i++)
    if(damageModel.effects.wheelWobble[i]>wobble) wobble=damageModel.effects.wheelWobble[i];
  haptics(s, now, speed, rpm, redline, reset,wobble,vehicle.spec->wheelRadius);
  agentCar(s, now, next, I(s, 5920), I(s, 5936), speed, rpm, redline, damage,
           limit, (float)elapsed, signalOutput.packed_bits, signalOutput.wiper_pos,
           I(image, 0x2d4858 + 100));
  gear = next;
  previousDamage = damage;
  previousSpeed = speed;
  previousTime = now;
  publishNpc(s, now);
}
short axis(void *pad, int id) {
  padSource = pad;
  pad = livePad(pad);
  usePad(pad);
  agentPoll();
  int virtualPad = agentDriving() && id >= 0 && id < 6;
  int raw = virtualPad ? ctrlClampI(agentAxis[id], -32768, 32767)
                       : pad ? originalAxis(pad, id) : 0;
  if (menu && (id == 0 || id == 1)) {
    int i = id ? 0 : 2;
    stick[i] = raw < -(stick[i] ? 10000 : 19000);
    stick[i + 1] = raw > (stick[i + 1] ? 10000 : 19000);
    return 0;
  }
  DmgEffects *fx = &damageModel.effects;
  int damaged = lastSim && !menu && previousDamage > 0;
  if (damaged && id == 5 && raw > 0)
    return (short)(raw * bounded(fx->enginePower * fx->transEfficiency,.55f,1.f));
  if (id != 0)
    return (short)raw;
  rawStick = raw;
  if (virtualPad && !damaged) return (short)raw;
  float steer = virtualPad ? raw/32768.f : ctrlMapStickAxis(raw, .06f, 1.18f + .20f * steerSpeed);
  if (damaged)
    steer = dmgDriverSteer(fx,steer,previousSpeed,damageBraking);
  return (short)(steer * (steer < 0 ? 32768.f : 32767.f));
}
_Bool button(void *pad, int id) {
  padSource = pad;
  pad = livePad(pad);
  usePad(pad);
  agentPoll();
  int drv = agentDriving();
  _Bool r;
  if (drv && id >= 0 && id < 32)
    r = ((agentButtons >> id) & 1) ||
        (menu && id >= 11 && id <= 14 && stick[id - 11]);
  else
    r = (pad && originalButton(pad, id)) ||
        (menu && id >= 11 && id <= 14 && stick[id - 11]);
  if (!drv && lastSim && !menu && id >= CTRL_PAD_DPAD_UP &&
      id <= CTRL_PAD_DPAD_RIGHT && physicalSignalButtons(pad))
    r = 0;
  if (id == 6) {
    static _Bool was;
    if (r != was) {
      was = r;
      SDL_Log("Drive: start id6=%d drv=%d agent=%u menu=%d", r, drv, agentButtons,
              menu);
    }
  }
  return r;
}
// Suppress legacy continuous vibration. All new effects have a short expiry.
_Bool motors(void *pad, unsigned short low, unsigned short high, U ms) {
  padSource = pad;
  pad = livePad(pad);
  usePad(pad);
  return 1;
}

// Open1560 only polls axes when it enumerated a gamepad during startup.
// SDL 3.4.4 Win32 descriptor, pinned by the stock library hash in install.py.
typedef struct {
  U version;
  unsigned short type, reserved, vendor, product, axes, buttons;
  unsigned short unused[6];
  U buttonMask, axisMask;
  const char *name;
  void *unusedPointers[11];
} AgentPad;
_Static_assert(sizeof(AgentPad) == 84, "SDL3 Win32 virtual joystick ABI");
__declspec(dllimport) _Bool SDL_HasGamepad(void);
__declspec(dllimport) const char *SDL_getenv(const char *);
__declspec(dllimport) U SDL_AttachVirtualJoystick(const AgentPad *);
_Bool hasPad(void) {
  if (SDL_HasGamepad()) return 1;
  const char *enabled = SDL_getenv("MMR_AGENT_PAD");
  if (!enabled || enabled[0] != '1' || enabled[1]) return 0;
  static const AgentPad desc = {
    .version = sizeof(AgentPad), .type = 1, .axes = 6, .buttons = 15,
    .buttonMask = 0x7fff, .axisMask = 63, .name = "Midtown Agent"
  };
  return SDL_AttachVirtualJoystick(&desc) != 0;
}
int *listPads(int *count) {
  hasPad();
  return SDL_GetGamepads(count);
}
