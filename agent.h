// Agent bridge: one 256-byte shared page (remix/agent.bin) between the game
// DLL and external controllers (mcb.py / MCP / HTTP / autopilot).
//
// Telemetry is published with a seqlock (seq is odd while writing). Virtual
// gamepad input is latched whenever inputSeq changes and only honoured while
// the client keeps it fresh, so a dead controller can never lock out the pad.
static const U AGENT_MAGIC = 0x4d434231u; // "MCB1"
static const U AGENT_VPAD = 1u;           // flags bit0: virtual gamepad
static const U AGENT_LEASE = 1000;        // ms an input lease stays valid
typedef struct {
  volatile U seq;        // 0   telemetry seqlock (odd while the game writes)
  U magic;               // 4   AGENT_MAGIC once mapped
  volatile U inputSeq;   // 8   bumped by the client on every input write
  U flags;               // 12  bit0 = virtual gamepad owns input
  int axis[6];           // 16  LX LY RX RY LT RT, SDL range -32768..32767
  U buttons;             // 40  SDL gamepad button bitmask (ids 0..31)
  U reserved0;           // 44
  U tick;                // 48  SDL ticks at publish
  volatile U ready;      // 52  1 when telemetry below is valid
  volatile U menu;       // 56  1 while a menu/sidebar is on screen
  int gear;              // 60  current gear
  int autoGear;          // 64  1 automatic, 0 manual
  int numGears;          // 68  forward gears in the current gearbox
  float speedRaw;        // 72  mmCarSim::Speed (metres per second)
  float speedKmh;        // 76
  float rpm;             // 80  mmEngine::RPM
  float redline;         // 84  mmEngine::MaxRPM
  float damage;          // 88  attenuated CurrentDamage
  float maxDamage;       // 92  MaxDamageScaled
  float mass;            // 96
  float steering;        // 100 mmCarSim::Steering (front wheel angle, rad)
  float throttle;        // 104 mmEngine::Throttle 0..1
  float brakes;          // 108 Brakes 0..1
  float handbrake;       // 112 HandBrake 0..1
  float pos[3];          // 116 ICS.World.m3
  float forward[3];      // 128 ICS.World.m2
  float vel[3];          // 140 ICS.LinearVelocity (world)
  float cam[3];          // 152 camera eye
  float yawRate;         // 164 ICS.AngularVelocity.y (rad/s about world Y)
  float dt;              // 168 ms since previous telemetry update
  int clock;             // 172 ms since telemetry reset (race entry)
  U pad[20];             // 176..255 reserved
} Agent;
__declspec(dllimport) void *__stdcall CreateFileA(const char *, U, U, void *,
                                                  U, U, void *);
__declspec(dllimport) void *__stdcall CreateFileMappingA(void *, void *, U, U,
                                                         U, const char *);
__declspec(dllimport) void *__stdcall MapViewOfFile(void *, U, U, U, U);
__declspec(dllimport) int __stdcall CloseHandle(void *);
static Agent *agent;
static U agentInput, agentInputAt, agentFlags, agentButtons;
static int agentAxis[6];
static void connectAgent(void) {
  if (agent)
    return;
  void *file = CreateFileA("agent.bin", 0xc0000000, 3, 0, 3, 0, 0);
  if (file == (void *)-1)
    return;
  void *map = CreateFileMappingA(file, 0, 4, 0, sizeof(Agent), 0);
  CloseHandle(file);
  if (!map)
    return;
  agent = MapViewOfFile(map, 6, 0, 0, sizeof(Agent));
  CloseHandle(map);
  if (agent)
    agent->magic = AGENT_MAGIC;
}
static void agentPoll(void) {
  if (!agent)
    return;
  U s = agent->inputSeq;
  if (s == agentInput)
    return;
  agentInput = s;
  agentInputAt = (U)SDL_GetTicks();
  agentFlags = agent->flags;
  for (int i = 0; i < 6; i++)
    agentAxis[i] = agent->axis[i];
  agentButtons = agent->buttons;
}
static int agentDriving(void) {
  return agent && (agentFlags & AGENT_VPAD) &&
         (U)((U)SDL_GetTicks() - agentInputAt) < AGENT_LEASE;
}
static void agentIdle(U inMenu, U now) {
  if (!agent)
    return;
  U seq = agent->seq;
  agent->seq = seq + 1;
  agent->ready = 0;
  agent->menu = inMenu;
  agent->tick = now;
  agent->seq = seq + 2;
}
static void agentCar(Byte *s, U now, int gearNow, int autoNow, int totalGears,
                     float speed, float rpm, float redline, float damage,
                     float limit, float dt, U signalBits, float wiper, U weather) {
  if (!agent)
    return;
  float cam[3] = {0, 0, 0};
  Byte *camera = lastSim - 136 + 18412;
  Byte *vp = PTR(camera, 32);
  if (vp) {
    Byte *params = vp + 24;
    for (int i = 0; i < 3; i++)
      cam[i] = F(params, 104 + 4 * i);
  }
  U seq = agent->seq;
  agent->seq = seq + 1;
  agent->ready = 1;
  agent->menu = 0;
  agent->tick = now;
  agent->gear = gearNow;
  agent->autoGear = autoNow;
  agent->numGears = totalGears;
  agent->speedRaw = speed;
  agent->speedKmh = speed * 3.6f;
  agent->rpm = rpm;
  agent->redline = redline;
  agent->damage = damage;
  agent->maxDamage = limit;
  agent->mass = F(s, 6188);
  agent->steering = F(s, 6156);
  agent->throttle = F(s, 5760 + 92);
  agent->brakes = F(s, 6148);
  agent->handbrake = F(s, 6152);
  for (int i = 0; i < 3; i++) {
    agent->pos[i] = F(s, 196 + 4 * i);     // ICS.World.m3
    agent->forward[i] = -F(s, 184 + 4 * i); // driving direction is -ICS.World.m2
    agent->vel[i] = F(s, 284 + 4 * i);     // ICS.LinearVelocity
    agent->cam[i] = cam[i];
  }
  agent->yawRate = F(s, 300); // ICS.AngularVelocity.y
  agent->dt = dt;
  agent->clock = (int)(now - entered);
  agent->pad[0] = signalBits;
  agent->pad[1] = (union { float f; U u; }){.f = wiper}.u;
  agent->pad[13] = weather;
  agent->seq = seq + 2;
}
