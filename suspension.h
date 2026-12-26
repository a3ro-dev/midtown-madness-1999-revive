// Suspension sampling, wheel-slip sensing and haptic mixing for the physical
// gamepad.
//
// Everything the driver feels (road/engine hum at speed, throttle load, brake
// scrub, ABS pulsing at hard braking, sliding tyres, kerbs, impacts, gear
// shifts, limiter) is mixed into ONE low/high motor stream per frame. Discrete
// events are short envelopes stored in a ring; continuous signals are smooth
// functions of live car state. The pad is refreshed about every 55 ms with a
// 170 ms duration so rumble never drops between frames, and is zeroed as soon
// as the mix goes quiet.
typedef struct {
  U t0, hold, total;
  float l1, h1, l2, h2;
} Pulse;
#define PULSES 8
static Pulse pulses[PULSES];
static int pulseNext, rawStick, contactsNow;
static float travel[4], steerSpeed, roadSlip, roadCompress;
static U nextRoad, quietUntil, lastReport, entered, rumbleAt, hapticLog;
static float rumbleLow, rumbleHigh;
static int rumbleLive, rumbleOk;

static float smooth(float a, float b, float x) {
  float t = bounded((x - a) / (b - a), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}
static float vSin(float x) {
  const float pi = 3.14159265f, twopi = 6.2831853f;
  x -= (float)(int)(x / twopi) * twopi;
  if (x > pi)
    x -= twopi;
  if (x < -pi)
    x += twopi;
  int neg = x < 0.f;
  if (neg)
    x = -x;
  float y = 16.f * x * (pi - x) / (49.348022f - 4.f * x * (pi - x));
  return neg ? -y : y;
}
static float vCos(float x) { return vSin(x + 1.5707963f); }
// Register a two-stage pulse: (l1,h1) is held for `hold` ms, then a smooth
// tail of (l2,h2) decays until `total` ms after `at`. Zero amplitudes are
// silent. `at` may be slightly in the future (used for two-tap sequences).
static void addPulse(U at, U hold, U total, float l1, float h1, float l2,
                      float h2) {
  Pulse *p = &pulses[pulseNext];
  pulseNext = (pulseNext + 1) % PULSES;
  p->t0 = at;
  p->hold = hold;
  p->total = total;
  p->l1 = l1;
  p->h1 = h1;
  p->l2 = l2;
  p->h2 = h2;
}
static void notify(U bass, U tick, U duration) {
  addPulse((U)SDL_GetTicks(), duration, duration,
           bounded(bass / 65535.f, 0.f, 1.f),
           bounded(tick / 65535.f, 0.f, 1.f), 0, 0);
}
// Samples per-wheel suspension travel / ground contact / tyre slip and turns
// genuine kerb hits into short pulses (rate limited, gated by quietUntil).
static void road(Byte *sim, float speed, U now, U elapsed, int reset) {
  float compression = 0, slip = 0;
  int contacts = 0;
  for (int i = 0; i < 4; i++) {
    Byte *wheel = sim + 2376 + 616 * i;
    float position = F(wheel, 472);
    if (I(wheel, 496)) {
      contacts++;
      if (elapsed && elapsed < 60 && !reset) {
        float velocity = absolute(position - travel[i]) * 1000.f / elapsed;
        if (velocity > compression)
          compression = velocity;
      }
      float skid = absolute(F(wheel, 528)) + absolute(F(wheel, 532));
      if (skid > slip)
        slip = skid;
    }
    travel[i] = position;
  }
  contactsNow = contacts;
  roadCompress = compression;
  roadSlip = slip;
  steerSpeed = bounded(speed / 48.f, 0.f, 1.f);
  if (reset) {
    nextRoad = now + 600;
    entered = now;
  }
  if (now - lastReport >= 1000) {
    lastReport = now;
    SDL_Log(
        "Drive: %d km/h stick=%d steering=%d wheels=%d travel=%d mm/s slip=%d",
        (int)(speed * 3.6f), rawStick, (int)(F(sim, 6156) * 1000), contacts,
        (int)(compression * 1000), (int)(slip * 1000));
  }
  if (now < quietUntil || now < nextRoad || speed < 2.2f || !contacts)
    return;
  // Suspension compression spike = kerb / pothole / hard bump. Sliding tyres
  // are felt continuously through roadSlip in haptics(), not pulsed here.
  if (compression > .42f) {
    float size = bounded((compression - .32f) / 1.90f, .08f, 1.f);
    if(size>.32f) CUE(kerb,.055f+.11f*size,0);
    addPulse(now, 18, 26 + (U)(size * 48.f), .14f + .40f * size,
             .04f + .12f * size, .05f * size, 0);
    nextRoad = now + 110;
  }
}
// Mix continuous feedback (speed/road, engine load, braking + ABS, sliding)
// with pending event pulses and push the result to the pad. Speeds are m/s,
// rpm/redline in rev/min.
static void haptics(Byte *sim, U now, float speed, float rpm, float redline,
                    int reset, float wobble, float radius) {
  float low = 0, high = 0, kmh = speed * 3.6f;
  float throttle = bounded(F(sim, 5760 + 92), 0.f, 1.f);
  float brake = bounded(F(sim, 6148), 0.f, 1.f);
  float handbrake = bounded(F(sim, 6152), 0.f, 1.f);
  int gear = I(sim, 6084);
  if (reset) {
    for (int i = 0; i < PULSES; i++)
      pulses[i].total = 0;
    nextRoad = now + 500;
    roadSlip = 0;
  }
  // 1. Road speed bed: gentle around town, a clear low-frequency roar and a
  //    light high-frequency tingle as speed builds toward top speed.
  if (kmh > 6.f) {
    float s = smooth(10.f, 190.f, kmh);
    float grain = .90f + .10f * vSin(now * .031f) * vSin(now * .0117f + 1.3f);
    low += (.018f + .33f * s) * grain;
    high += (.012f + .13f * s) * grain;
  }
  // A flat spot passes through the contact patch once per wheel revolution.
  static float phase;
  if(reset) phase=0;
  if(contactsNow && speed>1.f && wobble>.015f){
    phase+=speed*bounded((now-previousTime)*.001f,0,.05f)/bounded(radius,.18f,.85f);
    phase-=6.2831853f*(int)(phase/6.2831853f);
    low+=.24f*wobble*smooth(.45f,1.f,vCos(phase))*smooth(1.f,6.f,speed);
  }
  // 2. Engine: throttle load + revs; very light idle tremble at standstill.
  {
    float revs = bounded((rpm - 800.f) / (redline - 800.f + 1.f), 0.f, 1.f);
    float load = throttle * throttle;
    low += .035f * load + .075f * load * revs;
    high += .02f * load + .085f * load * revs * (.55f + .45f * revs);
    float idle = (1.f - smooth(900.f, 1600.f, rpm)) * .018f;
    low += idle * (.75f + .25f * vSin(now * .047f));
  }
  // 3. Braking: continuous scrub proportional to pedal + speed. ABS pulsing
  //    (7-9.5 Hz) blends in only when the pedal is near lockup, so gentle
  //    braking is a smooth rumble, never a chatter.
  if (kmh > 2.5f && brake > .02f) {
    float vf = bounded(kmh / 100.f, .25f, 1.f);
    float absAmt = smooth(.68f, 1.f, brake) * smooth(4.f, 14.f, kmh);
    float phase = now * .001f * (7.f + 2.5f * brake);
    float pulse = .5f - .5f * vCos(phase * 6.2831853f);
    float mod = 1.f - .58f * absAmt * (1.f - pulse);
    low += brake * (.11f + .43f * vf) * mod;
    high += brake * (.025f + .04f * vf) + absAmt * pulse * (.05f + .06f * vf);
  }
  // 4. Handbrake: rear wheels scrubbing, light chatter.
  if (kmh > 3.f && handbrake > .05f) {
    low += .06f * handbrake;
    high += .08f * handbrake * bounded(kmh / 30.f, .4f, 1.f);
  }
  // 5. Sliding tyres: continuous squeal driven by real wheel slip.
  if (roadSlip > .20f && kmh > 8.f) {
    float sr = bounded((roadSlip - .20f) / .75f, 0.f, 1.f);
    float wobble = .90f + .10f * vSin(now * .023f);
    float sh = (.10f + .46f * sr) * wobble;
    float sl = .07f + .16f * sr;
    if (sh > high)
      high = sh;
    if (sl > low)
      low = sl;
  }
  // 6. Event pulses: gear shifts, impacts, kerbs, limiter ticks.
  for (int i = 0; i < PULSES; i++) {
    Pulse *p = &pulses[i];
    if (!p->total)
      continue;
    U age = now - p->t0;
    if ((int)age < 0 || age >= p->total)
      continue;
    float pl, ph;
    if (age < p->hold || p->total <= p->hold) {
      pl = p->l1;
      ph = p->h1;
    } else {
      float k = 1.f - (float)(age - p->hold) / (float)(p->total - p->hold);
      k = k * k * (3.f - 2.f * k);
      pl = p->l2 * k;
      ph = p->h2 * k;
    }
    if (pl > low)
      low = pl;
    if (ph > high)
      high = ph;
  }
  low = bounded(low, 0.f, 1.f);
  high = bounded(high, 0.f, 1.f);
  if (low < .015f)
    low = 0;
  if (high < .015f)
    high = 0;
  if (controller) {
    if (low == 0.f && high == 0.f) {
      if (rumbleLive) {
        originalRumble(controller, 0, 0, 0);
        rumbleLive = 0;
      }
      rumbleLow = rumbleHigh = 0;
    } else {
      float dl = absolute(low - rumbleLow), dh = absolute(high - rumbleHigh);
      if (now - rumbleAt >= 55 ||
          (rumbleOk && (dl > .06f || dh > .06f))) {
        U L = (U)(low * 65535.f + .5f), H = (U)(high * 65535.f + .5f);
        int ok = originalRumble(controller, L, H, 170);
        rumbleAt = now;
        rumbleOk = ok;
        rumbleLive = ok;
        if (ok) {
          rumbleLow = low;
          rumbleHigh = high;
        }
      }
    }
  }
  if (now - hapticLog >= 1000) {
    hapticLog = now;
    SDL_Log(
        "Drive: haptics low=%d%% high=%d%% kmh=%d brake=%d%% thr=%d%% "
        "slip=%d gear=%d ok=%d",
        (int)(low * 100.f + .5f), (int)(high * 100.f + .5f), (int)kmh,
        (int)(brake * 100.f + .5f), (int)(throttle * 100.f + .5f),
        (int)(roadSlip * 100.f + .5f), gear, rumbleOk);
  }
}
