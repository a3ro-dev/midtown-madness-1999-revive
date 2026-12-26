/*
 * damage_test.c — Host verification suite for damage.h.
 * Build & run:
 *   gcc -O2 -Wall -Wextra -Werror -o /tmp/damage_test damage_test.c -lm && /tmp/damage_test
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "damage.h"

static int g_checks = 0;
static int g_failures = 0;

static void check(int cond, const char *msg) {
  g_checks++;
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

static int isFiniteState(const DmgState *st) {
  const DmgEffects *e = &st->effects;
  if (!isfinite(st->engine) || !isfinite(st->radiator) ||
      !isfinite(st->transmission) || !isfinite(st->steering) ||
      !isfinite(st->steeringBias) || !isfinite(st->body) ||
      !isfinite(st->structure) || !isfinite(st->coolantLevel) ||
      !isfinite(st->coolantTempC) || !isfinite(st->misfirePhase) ||
      !isfinite(st->simTime))
    return 0;
  if (!isfinite(e->enginePower) || !isfinite(e->engineRoughness) ||
      !isfinite(e->transEfficiency) || !isfinite(e->shiftDelayMul) ||
      !isfinite(e->steeringOffset) || !isfinite(e->steeringLockMul) ||
      !isfinite(e->steeringPlay) || !isfinite(e->brakeForceMul) ||
      !isfinite(e->brakeBiasShift) || !isfinite(e->extraAeroDrag) ||
      !isfinite(e->downforceMul) || !isfinite(e->smokeIntensity) ||
      !isfinite(e->coolantTempC) || !isfinite(e->coolantLevel) ||
      !isfinite(e->integrity) || !isfinite(e->overallDamage))
    return 0;
  for (int z = 0; z < DMG_NUM_ZONES; z++)
    if (!isfinite(st->bodyZone[z]))
      return 0;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    const DmgWheelState *w = &st->wheel[i];
    if (!isfinite(w->suspension) || !isfinite(w->alignment) ||
        !isfinite(w->tyre) || !isfinite(w->tyrePressure) ||
        !isfinite(w->punctureRate) || !isfinite(w->wheelLock) ||
        !isfinite(w->brake) || !isfinite(w->toeOffset) ||
        !isfinite(w->camberOffset))
      return 0;
    if (!isfinite(e->tyreGrip[i]) || !isfinite(e->wheelDragRatio[i]) ||
        !isfinite(e->wheelDragN[i]) || !isfinite(e->springMul[i]) ||
        !isfinite(e->damperMul[i]) || !isfinite(e->toeOffset[i]) ||
        !isfinite(e->camberOffset[i]) || !isfinite(e->wheelWobble[i]))
      return 0;
  }
  return 1;
}

static int stateGe(const DmgState *after, const DmgState *before) {
  const float eps = -1e-6f;
  if (after->engine - before->engine < eps) return 0;
  if (after->radiator - before->radiator < eps) return 0;
  if (after->transmission - before->transmission < eps) return 0;
  if (after->steering - before->steering < eps) return 0;
  if (after->body - before->body < eps) return 0;
  if (after->structure - before->structure < eps) return 0;
  for (int z = 0; z < DMG_NUM_ZONES; z++)
    if (after->bodyZone[z] - before->bodyZone[z] < eps) return 0;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    if (after->wheel[i].suspension - before->wheel[i].suspension < eps) return 0;
    if (after->wheel[i].alignment - before->wheel[i].alignment < eps) return 0;
    if (after->wheel[i].tyre - before->wheel[i].tyre < eps) return 0;
    if (after->wheel[i].wheelLock - before->wheel[i].wheelLock < eps) return 0;
    if (after->wheel[i].brake - before->wheel[i].brake < eps) return 0;
    if (before->wheel[i].detached && !after->wheel[i].detached) return 0;
  }
  return 1;
}

static DmgCarSpec beetleSpec(void) {
  DmgCarSpec s = dmgDefaultSpec();
  s.mass = 1300.0f;
  s.length = 4.09f;
  s.width = 1.72f;
  s.height = 1.50f;
  s.wheelbase = 2.51f;
  s.track = 1.51f;
  s.cgOffset = (DmgVec3){0.0f, -0.07f, -0.01f};
  s.drivetrainType = 1; /* FWD */
  s.numForwardGears = 5;
  return s;
}

static void printSummaryRow(const char *label, const DmgState *st,
                            const DmgImpactEvent *ev) {
  DmgSummary sum;
  dmgGetSummary(st, &sum);
  printf("%-24s | dv=%4.1f e=%5.1fkJ J=%5.1fkNs sev=%.2f | "
         "ovr=%3d%% eng=%3d%% rad=%3d%% tr=%3d%% str=%3d%% brk=%3d%% bdy=%3d%% | "
         "pwr=%.2f pull=%+.3f brkBias=%+.2f drag=+%.3f T=%.0fC cool=%3d%% wo=%d\n",
         label, ev ? ev->deltaV : 0.0f,
         ev ? ev->crushEnergyJ * 0.001f : 0.0f,
         ev ? ev->impulseNs * 0.001f : 0.0f,
         ev ? ev->severity : 0.0f,
         sum.overallPct, sum.enginePct, sum.radiatorPct, sum.transmissionPct,
         sum.steeringPct, sum.brakesPct, sum.bodyPct,
         st->effects.enginePower, st->effects.steeringOffset,
         st->effects.brakeBiasShift, st->effects.extraAeroDrag,
         st->coolantTempC, sum.coolantPct, sum.writtenOff);
}

int main(void) {
  DmgCarSpec spec = beetleSpec();
  DmgState st;
  DmgImpact imp;
  DmgImpactEvent ev;
  DmgSummary sum;

  printf("=== Scenario Matrix (VPBUG 1300 kg FWD) ===\n");

  /* 0. Math helpers sanity */
  check(fabsf(dmgSqrt(2.0f) - 1.41421356f) < 1e-5f, "dmgSqrt(2)");
  check(dmgSqrt(-1.0f) == 0.0f && dmgSqrt(NAN) == 0.0f, "dmgSqrt edge");
  check(fabsf(dmgExp(0.0f) - 1.0f) < 1e-5f, "dmgExp(0)");
  check(fabsf(dmgExp(-1.0f) - 0.36787944f) < 1e-4f, "dmgExp(-1)");
  check(fabsf(dmgExp(-10.0f) - expf(-10.0f)) < 1e-5f, "dmgExp(-10)");
  check(dmgExp(-100.0f) == 0.0f, "dmgExp(-100)");

  /* 1. Baseline healthy car */
  dmgInit(&st, &spec);
  check(isFiniteState(&st), "init finite");
  check(st.effects.enginePower == 1.0f, "init enginePower == 1");
  check(st.effects.steeringOffset == 0.0f, "init steeringOffset == 0");
  check(st.effects.brakeForceMul == 1.0f, "init brakeForceMul == 1");
  check(st.effects.brakeBiasShift == 0.0f, "init brakeBiasShift == 0");
  check(st.effects.extraAeroDrag == 0.0f, "init extraAeroDrag == 0");
  check(st.effects.integrity == 1.0f, "init integrity == 1");
  check(st.effects.overallDamage == 0.0f, "init overallDamage == 0");

  /* 2. Low-speed wall scrape: only bodywork affected */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {1.2f, 0.0f, 10.0f},
      .contactOffset = {spec.width * 0.5f, 0.05f, 0.2f},
      .normalOutward = {1.0f, 0.0f, 0.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Low-speed scrape", &st, &ev);
  check(ev.accepted == 1, "scrape accepted");
  check(ev.hitZone == DMG_ZONE_RIGHT, "scrape hit right zone");
  check(st.body > 0.01f && st.bodyZone[DMG_ZONE_RIGHT] > st.bodyZone[DMG_ZONE_FRONT],
        "scrape damages right bodywork");
  check(st.engine == 0.0f, "scrape spares engine");
  check(st.radiator == 0.0f, "scrape spares radiator");
  check(st.transmission == 0.0f, "scrape spares transmission");
  check(st.steering == 0.0f, "scrape spares steering");
  check(st.structure == 0.0f, "scrape spares structure");
  check(st.effects.enginePower == 1.0f, "scrape keeps full engine power");
  check(st.effects.brakeBiasShift == 0.0f, "scrape keeps balanced brakes");
  check(ev.hapticScrape > 0.3f && ev.hapticRight > ev.hapticLeft,
        "scrape haptic right+buzz");
  check(isFiniteState(&st), "scrape finite");

  /* 3. Front 50 km/h (13.89 m/s) rigid wall hit (centered) */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, 50.0f / 3.6f},
      .contactOffset = {0.0f, 0.0f, spec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, 1.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Front 50km/h center", &st, &ev);
  check(ev.accepted == 1 && ev.hitZone == DMG_ZONE_FRONT, "front zone");
  check(ev.deltaV > 14.0f && ev.deltaV < 16.0f, "front 50km/h deltaV ~15 m/s");
  check(ev.crushEnergyJ > 110000.0f && ev.crushEnergyJ < 135000.0f,
        "front 50km/h crush energy ~125 kJ");
  check(ev.impulseDir.z < -0.99f, "front impulse pushes car backward (-z)");
  check(st.engine > 0.45f, "front 50km/h hurts engine");
  check(st.radiator > 0.55f && ev.radiatorBurst == 1, "front 50km/h bursts radiator");
  check(st.effects.enginePower < 0.55f, "front 50km/h severely derates power");
  check(st.steering > 0.4f && st.effects.steeringLockMul < 0.85f,
        "front 50km/h damages steering rack & lock");
  check(fabsf(st.effects.steeringOffset) < 1e-4f,
        "centered front hit preserves L/R symmetry");
  check(st.effects.extraAeroDrag > 0.08f, "front crush raises aero drag");
  check(ev.hapticBrake > 0.7f, "front hit drives brake kick");
  check(isFiniteState(&st), "front center finite");

  /* 4. Front 50 km/h offset right hit (40% overlap) */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, 50.0f / 3.6f},
      .contactOffset = {0.45f, -0.05f, spec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, 1.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Front 50km/h off-R", &st, &ev);
  check(st.effects.enginePower < 0.65f, "offset front hit drops engine power");
  check(st.effects.steeringOffset > 0.03f, "offset-right front hit pulls right");
  check(ev.bentSteering == 1, "offset front hit sets bentSteering");
  check(st.wheel[DMG_WHEEL_FR].alignment > st.wheel[DMG_WHEEL_FL].alignment,
        "offset-right front hit damages FR > FL");
  check(ev.hapticRight > ev.hapticLeft, "offset-right haptic right > left");

  /* 5. Side T-bone (equal-mass car hitting left door at 50 km/h) */
  dmgReset(&st);
  float engAfterFront = 0.5f;
  imp = (DmgImpact){
      .closingVel = {-50.0f / 3.6f, 0.0f, 0.0f},
      .contactOffset = {-spec.width * 0.5f, 0.0f, 0.0f},
      .normalOutward = {-1.0f, 0.0f, 0.0f},
      .otherMass = 1300.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Side T-bone L 50km/h", &st, &ev);
  check(ev.hitZone == DMG_ZONE_LEFT, "T-bone left zone");
  check(ev.deltaV > 7.0f && ev.deltaV < 8.5f, "equal-mass T-bone deltaV ~7.5 m/s");
  check(ev.impulseDir.x > 0.99f, "left T-bone pushes car right (+x)");
  check(st.bodyZone[DMG_ZONE_LEFT] > 0.30f, "T-bone crushes left door");
  check(st.bodyZone[DMG_ZONE_LEFT] > st.bodyZone[DMG_ZONE_RIGHT] * 5.0f,
        "T-bone localized to left");
  check(st.engine < engAfterFront * 0.5f, "T-bone spares engine vs head-on");
  check(st.structure > 0.12f, "T-bone hits chassis integrity");
  check(ev.hapticLeft > ev.hapticRight, "left T-bone haptic left > right");
  check(isFiniteState(&st), "T-bone finite");

  /* 6. Rear shunt (rear-ended by 1300 kg car at 50 km/h) */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, -50.0f / 3.6f},
      .contactOffset = {0.0f, 0.0f, -spec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, -1.0f},
      .otherMass = 1300.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Rear shunt 50km/h", &st, &ev);
  check(ev.hitZone == DMG_ZONE_REAR, "rear zone");
  check(ev.impulseDir.z > 0.99f, "rear shunt pushes car forward (+z)");
  check(st.bodyZone[DMG_ZONE_REAR] > 0.30f, "rear shunt crushes rear body");
  check(st.engine == 0.0f, "front-engine car engine spared on rear shunt");
  check(st.radiator == 0.0f, "front-engine radiator spared on rear shunt");
  check(st.steering == 0.0f, "front steering spared on rear shunt");
  check(st.wheel[DMG_WHEEL_BL].suspension > 0.0f &&
        st.wheel[DMG_WHEEL_BR].suspension > 0.0f,
        "rear shunt hits rear suspension");
  check(isFiniteState(&st), "rear shunt finite");

  /* 7. Kerb strike on Front-Right wheel (pull right + drag + susp/tyre) */
  dmgReset(&st);
  DmgVec3 frPos = dmgWheelPos(&spec, DMG_WHEEL_FR);
  imp = (DmgImpact){
      .closingVel = {6.5f, -3.5f, 1.5f},
      .contactOffset = {frPos.x + 0.08f, frPos.y - 0.12f, frPos.z + 0.05f},
      .normalOutward = {0.82f, -0.55f, 0.16f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  printSummaryRow("Kerb strike FR wheel", &st, &ev);
  check(ev.hitWheel == DMG_WHEEL_FR, "kerb identifies FR wheel");
  check(st.wheel[DMG_WHEEL_FR].suspension > 0.15f, "kerb damages FR suspension");
  check(st.wheel[DMG_WHEEL_FR].tyre > 0.25f, "kerb damages FR tyre");
  check(st.wheel[DMG_WHEEL_FR].alignment > 0.12f, "kerb bends FR alignment");
  check(st.effects.tyreGrip[DMG_WHEEL_FR] < st.effects.tyreGrip[DMG_WHEEL_FL],
        "kerb lowers FR grip");
  check(st.effects.wheelDragN[DMG_WHEEL_FR] > st.effects.wheelDragN[DMG_WHEEL_FL],
        "kerb adds FR wheel drag");
  check(st.effects.steeringOffset > 0.01f, "FR wheel hit pulls right");
  check(st.engine == 0.0f, "kerb strike spares engine");
  check(st.effects.springMul[DMG_WHEEL_FR] < 1.0f &&
        st.effects.damperMul[DMG_WHEEL_FR] < 1.0f,
        "kerb weakens FR spring & damper");

  /* Let puncture deflate over 10 s and check drag/pull worsen */
  float pBefore = st.wheel[DMG_WHEEL_FR].tyrePressure;
  float dragBefore = st.effects.wheelDragN[DMG_WHEEL_FR];
  for (int f = 0; f < 600; f++)
    dmgStep(&st, 1.0f / 60.0f, 0.4f, 18.0f, 0.45f);
  check(st.wheel[DMG_WHEEL_FR].tyrePressure < pBefore, "puncture deflates over time");
  check(st.effects.wheelDragN[DMG_WHEEL_FR] >= dragBefore, "deflation increases drag");

  /* 8. Damaged brakes pull to the stronger side */
  dmgReset(&st);
  st.wheel[DMG_WHEEL_FL].brake = 0.85f; /* left front brake failed */
  dmgRecomputeEffects(&st);
  check(st.effects.brakeForceMul < 0.85f, "damaged brake cuts total braking");
  check(st.effects.brakeBiasShift > 0.25f, "failed FL brake pulls RIGHT");
  dmgReset(&st);
  st.wheel[DMG_WHEEL_FR].brake = 0.85f; /* right front brake failed */
  dmgRecomputeEffects(&st);
  check(st.effects.brakeBiasShift < -0.25f, "failed FR brake pulls LEFT");
  dmgGetSummary(&st, &sum);
  check((sum.warningFlags & DMG_WARN_BRAKES) != 0u, "brake warning flag set");

  /* 9. Monotonic accumulation across repeated escalating impacts */
  dmgReset(&st);
  DmgState prev = st;
  float speeds[] = {2.0f, 4.0f, 6.0f, 8.0f, 11.0f, 14.0f, 18.0f, 25.0f};
  for (int i = 0; i < (int)(sizeof(speeds) / sizeof(speeds[0])); i++) {
    imp = (DmgImpact){
        .closingVel = {0.2f * (float)(i & 1 ? 1 : -1), 0.0f, speeds[i]},
        .contactOffset = {0.3f * (float)(i & 1 ? 1 : -1), 0.0f, spec.length * 0.5f},
        .normalOutward = {0.0f, 0.0f, 1.0f},
        .otherMass = 0.0f,
    };
    dmgApplyImpact(&st, &imp, &ev);
    check(stateGe(&st, &prev), "monotonic damage accumulation");
    check(isFiniteState(&st), "escalation finite");
    prev = st;
  }
  printSummaryRow("After 8 front hits", &st, &ev);
  check(st.writtenOff == 1 && st.engineDead == 1 && st.effects.stalled == 1,
        "repeated hard hits cause write-off and dead engine");
  check(st.effects.enginePower == 0.0f, "dead engine outputs zero power");
  dmgGetSummary(&st, &sum);
  check((sum.warningFlags & DMG_WARN_WRITEOFF) != 0u, "write-off flag set");

  /* 10. 60-second time-step stability: healthy car stays healthy & cool */
  dmgReset(&st);
  for (int f = 0; f < 3600; f++) {
    dmgStep(&st, 1.0f / 60.0f, 0.85f, 35.0f, 0.78f);
  }
  check(isFiniteState(&st), "60s healthy finite");
  check(st.coolantTempC >= 85.0f && st.coolantTempC <= 102.0f,
        "60s healthy coolant stays nominal");
  check(st.effects.overheated == 0 && st.effects.stalled == 0,
        "60s healthy no overheat");
  check(st.effects.enginePower == 1.0f, "60s healthy keeps 100% power");

  /* 10b. 60-second stability: burst radiator under hard throttle overheats */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, 13.5f},
      .contactOffset = {0.0f, 0.0f, spec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, 1.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  float pwrRightAfterHit = st.effects.enginePower;
  int sawOverheat = 0;
  for (int f = 0; f < 3600; f++) {
    dmgStep(&st, 1.0f / 60.0f, 0.90f, 22.0f, 0.75f);
    if (st.overheated)
      sawOverheat = 1;
    if (!isFiniteState(&st)) {
      check(0, "60s damaged step non-finite");
      break;
    }
  }
  printSummaryRow("60s post-front-hit", &st, NULL);
  check(isFiniteState(&st), "60s damaged finite");
  check(st.coolantLevel < 0.35f, "damaged radiator loses coolant over 60s");
  check(sawOverheat == 1, "damaged radiator reaches overheat stall under load");
  check(st.effects.enginePower <= pwrRightAfterHit, "thermal fade lowers power");

  /* 10c. Recovery cooldown after stalling */
  for (int f = 0; f < 3600; f++) {
    dmgStep(&st, 1.0f / 60.0f, 0.0f, 0.0f, 0.0f);
  }
  check(st.coolantTempC < DMG_TEMP_COOL_RESET_C, "stalled car cools down over 60s");
  check(st.overheated == 0, "overheat latch clears once cooled");

  /* 11. Partial & full repair */
  dmgRepair(&st, 0.5f);
  check(st.engine < 0.35f && st.coolantLevel >= 0.49f, "50% repair restores systems");
  dmgRepair(&st, 1.0f);
  check(st.effects.overallDamage == 0.0f && st.effects.enginePower == 1.0f &&
        st.writtenOff == 0 && st.stuckGear == -1,
        "100% repair restores factory state");

  check(dmgDriverSteer(&st.effects,.5f,20,1)==.5f,"repair restores steering");
  DmgEffects rack=st.effects;
  rack.steeringOffset=.06f;
  rack.brakeBiasShift=.4f;
  check(dmgDriverSteer(&rack,0,0,1)==0,"stationary wheels do not drift");
  check(dmgDriverSteer(&rack,0,20,1)>dmgDriverSteer(&rack,0,20,0),"uneven braking increases pull");
  check(dmgDriverSteer(&rack,-1,20,1)<-.8f,"countersteering remains available");

  /* 12. Rear-engine car respects rear impact zone */
  DmgCarSpec rearSpec = beetleSpec();
  rearSpec.engineRear = 1;
  rearSpec.drivetrainType = 0;
  dmgInit(&st, &rearSpec);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, -14.0f},
      .contactOffset = {0.0f, 0.0f, -rearSpec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, -1.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  check(st.engine > 0.45f, "rear-engine car loses engine on rear wall hit");

  /* 13. Heavy bus vs small car asymmetry */
  DmgCarSpec busSpec = dmgDefaultSpec();
  busSpec.mass = 9910.0f;
  busSpec.length = 11.0f;
  busSpec.width = 2.5f;
  busSpec.height = 3.0f;
  busSpec.wheelbase = 6.2f;
  busSpec.track = 2.1f;
  DmgState busSt, carSt;
  dmgInit(&busSt, &busSpec);
  dmgInit(&carSt, &spec);
  DmgImpact busHit = {.closingVel = {0.0f, 0.0f, 12.0f},
                      .contactOffset = {0.0f, 0.0f, 5.5f},
                      .normalOutward = {0.0f, 0.0f, 1.0f},
                      .otherMass = 1300.0f};
  DmgImpact carHit = {.closingVel = {0.0f, 0.0f, 12.0f},
                      .contactOffset = {0.0f, 0.0f, 2.04f},
                      .normalOutward = {0.0f, 0.0f, 1.0f},
                      .otherMass = 9910.0f};
  DmgImpactEvent busEv, carEv;
  dmgApplyImpact(&busSt, &busHit, &busEv);
  dmgApplyImpact(&carSt, &carHit, &carEv);
  check(carEv.deltaV > busEv.deltaV * 5.0f, "bus vs car deltaV ratio realistic");
  check(carSt.effects.overallDamage > busSt.effects.overallDamage * 5.0f,
        "small car takes far heavier damage than bus");

  /* 14. Inferred normal handles wall scrape without explicit normal */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {1.2f, 0.0f, 12.0f},
      .contactOffset = {spec.width * 0.5f, 0.0f, 0.2f},
      .normalOutward = {0.0f, 0.0f, 0.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  check(ev.closingNormal < 1.5f && ev.closingTangent > 11.0f,
        "inferred normal separates lateral bump from forward scrape");
  check(st.engine == 0.0f, "inferred scrape spares engine");

  /* 15. Stock delta adapter + adversarial NaN/Inf inputs */
  dmgInit(&st, &spec);
  DmgImpact adapt;
  check(dmgImpactFromDelta(&spec, 18000.0f, (DmgVec3){0, 0, 14.0f},
                           (DmgVec3){0, 0, 0.0f}, &adapt) == 1,
        "dmgImpactFromDelta valid");
  dmgApplyImpact(&st, &adapt, &ev);
  check(st.engine > 0.35f && ev.hitZone == DMG_ZONE_FRONT,
        "adapted front impulse damages front/engine");

  DmgImpact nanImp = {
      .closingVel = {NAN, INFINITY, -NAN},
      .contactOffset = {INFINITY, NAN, 0.0f},
      .normalOutward = {NAN, 0.0f, INFINITY},
      .otherMass = -5.0f,
  };
  dmgApplyImpact(&st, &nanImp, &ev);
  dmgStep(&st, NAN, INFINITY, -NAN, INFINITY);
  dmgStep(&st, 100.0f, 1.0f, 50.0f, 1.0f);
  check(isFiniteState(&st), "NaN/Inf/huge-dt inputs remain finite");

  /* 16. Transmission jam check after severe underbody/trans hit */
  dmgReset(&st);
  for (int i = 0; i < 4; i++) {
    imp = (DmgImpact){
        .closingVel = {0.0f, -13.0f, 0.0f},
        .contactOffset = {0.0f, -spec.height * 0.45f, 0.2f},
        .normalOutward = {0.0f, -1.0f, 0.0f},
        .otherMass = 0.0f,
    };
    dmgApplyImpact(&st, &imp, &ev);
  }
  check(st.transmission > 0.75f && st.stuckGear >= 2,
        "severe underbody/drivetrain damage jams gearbox");
  check(st.effects.transEfficiency < 0.6f && st.effects.shiftDelayMul > 2.5f,
        "damaged gearbox slips & lags shifts");

  /* 17. Low-speed bumper tap stays within noise floor or light scuff */
  dmgReset(&st);
  imp = (DmgImpact){
      .closingVel = {0.0f, 0.0f, 0.25f},
      .contactOffset = {0.0f, 0.0f, spec.length * 0.5f},
      .normalOutward = {0.0f, 0.0f, 1.0f},
      .otherMass = 0.0f,
  };
  dmgApplyImpact(&st, &imp, &ev);
  check(ev.accepted == 0 && st.effects.overallDamage == 0.0f,
        "sub-threshold tap ignored");

  printf("\nChecks: %d, Failures: %d\n", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
