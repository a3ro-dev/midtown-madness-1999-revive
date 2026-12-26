// SDL3 presentation extension for Open1560, 32-bit Windows ABI.
typedef unsigned U;
typedef unsigned long long Tick;
__declspec(dllimport) void *SDL_GL_GetProcAddress(const char *);
__declspec(dllimport) void *SDL_GL_GetCurrentContext(void);
__declspec(dllimport) void SDL_Log(const char *, ...);
__declspec(dllimport) Tick SDL_GetTicks(void);
__declspec(dllimport) _Bool originalSwap(void *) __asm__("_SDL_GL_SwapWindow");
#include "driving.h"
#include "coach_native.h"
static const char *fragment =
#include "build/shader.h"
    ;
static const char *vertex = "#version 450 core\nvoid "
                            "main(){gl_Position=vec4(vec2(gl_VertexID==1?3:-1,"
                            "gl_VertexID==2?3:-1),0,1);}";
#define FUNCTIONS(X)                                                           \
  X(void, BlendFuncSeparate, U, U, U, U)                                      \
  X(void, BlendEquationSeparate, U, U)                                        \
  X(void,Uniform4f,int,float,float,float,float) X(U, CreateProgram, void)                                                    \
  X(U, CreateShader, U) X(void, ShaderSource, U, int, const char **,           \
                          void *) X(void, CompileShader,                       \
                                    U) X(void, AttachShader, U,                \
                                         U) X(void, DeleteShader, U)           \
      X(void, LinkProgram, U) X(void, GetProgramiv, U, U, int *) X(            \
          void, GetProgramInfoLog, U, int, int *,                              \
          char *) X(void, GetShaderInfoLog, U, int, int *, char *)             \
          X(void, GetIntegerv, U, int *) X(void, GenVertexArrays, int, U *) X( \
              void,                                                            \
              BindVertexArray,                                                 \
              U) X(void, UseProgram, U)                                        \
              X(void, TextureSubImage2D, U, int, int, int, int, int, U, U,     \
                const void *) X(void, CreateTextures, U, int, U *)             \
                  X(void, TextureStorage2D, U, int, U, int,                    \
                    int) X(void, TextureParameteri, U, U, int)                 \
                      X(void, BindTextureUnit, U,                              \
                        U) X(void, CopyTextureSubImage2D, U, int, int, int,    \
                             int,                                              \
                             int,                                              \
                             int,                                              \
                             int) X(void, GetIntegeri_v, U, U, int *)          \
                          X(void, Viewport, int, int, int,                     \
                            int) X(void, DrawArrays, U, int,                   \
                                   int) X(void, Enable, U)                     \
                              X(void, Disable,                                 \
                                U) X(unsigned char, IsEnabled, U)              \
                                  X(void,                                      \
                                    GetNamedFramebufferAttachmentParameteriv,  \
                                    U, U, U, int *)                            \
                                      X(void, GetNamedRenderbufferParameteriv, \
                                        U, U, int *) X(U, GetError, void)      \
                                          X(void, DeleteTextures, int, U *)
#define DECLARE(ret, name, ...) static ret(__stdcall *name)(__VA_ARGS__);
FUNCTIONS(DECLARE)
#include "lighting.h"
static void *context;
static U program, vao, tex[2], frames, guide, hints, coach, cluster;
static const Byte bar[] = {
#include "build/native_hints.h"
};
static const Byte labels[] = {
#include "build/native_guide.h"
};
static const Byte tips[] = {
#include "build/native_tips.h"
};
static const Byte instruments[] = {
#include "build/native_cluster.h"
};

static void overlayTexture(U *texture, int w, int h, const Byte *pixels) {
  CreateTextures(0x0DE1, 1, texture);
  TextureStorage2D(*texture, 1, 0x8058, w, h);
  TextureSubImage2D(*texture, 0, 0, 0, w, h, 0x1908, 0x1401, pixels);
}

static int width;
static Tick start;
static char logbuf[2048];

static int setup(void) {
#define LOAD(ret, name, ...)                                                   \
  if (!(name = SDL_GL_GetProcAddress("gl" #name)))                             \
    return 0;
  FUNCTIONS(LOAD)
  U p = CreateProgram();
  for (int i = 0; i < 2; i++) {
    U sh = CreateShader(i ? 0x8B30 : 0x8B31);
    ShaderSource(sh, 1, i ? &fragment : &vertex, 0);
    CompileShader(sh);
    GetShaderInfoLog(sh, sizeof logbuf, 0, logbuf);
    if (*logbuf)
      SDL_Log("Shader: %s", logbuf);
    AttachShader(p, sh);
    DeleteShader(sh);
  }
  LinkProgram(p);
  int ok;
  GetProgramiv(p, 0x8B82, &ok);
  if (!ok) {
    GetProgramInfoLog(p, sizeof logbuf, 0, logbuf);
    SDL_Log("Link: %s", logbuf);
    return 0;
  }
  GenVertexArrays(1, &vao);
  program = p;
  overlayTexture(&guide, 224, 760, labels);
  overlayTexture(&hints, 1020, 42, bar);
  overlayTexture(&coach, 680, sizeof(tips) / (680 * 4), tips);
  overlayTexture(&cluster, 640, 132, instruments);
  connectLight();
  connectAgent();
  width = 0;
  return 1;
}
static void render(void) {
  int fbo = 0, w = 1920, h = 1080;
  GetIntegerv(0x8CAA, &fbo);
  if (fbo) {
    int rb = 0;
    GetNamedFramebufferAttachmentParameteriv(fbo, 0x8CE0, 0x8CD1, &rb);
    if (!rb)
      return;
    GetNamedRenderbufferParameteriv(rb, 0x8D42, &w);
    GetNamedRenderbufferParameteriv(rb, 0x8D43, &h);
  }
  connectAgent();
  agentPoll();
  int sidebar = w == 640 && h == 480;
  U now = (U)SDL_GetTicks();
  if (sidebar)
    driveIdle(1, now);
  else
    updateCar();
  if (!sidebar && !((w == 1280 && h == 720) || (w == 1920 && h == 1080)))
    return;
  if (!sidebar && w != width) {
    if (width)
      DeleteTextures(2, tex);
    CreateTextures(0x0DE1, 2, tex);
    for (int i = 0; i < 2; i++) {
      TextureStorage2D(tex[i], 1, i ? 0x81A6 : 0x8058, w, h);
      TextureParameteri(tex[i], 0x2802, 0x812F);
      TextureParameteri(tex[i], 0x2803, 0x812F);
      TextureParameteri(tex[i], 0x2801, 0x2600);
      TextureParameteri(tex[i], 0x2800, 0x2600);
    }
    width = w;
    start = SDL_GetTicks();
    frames = 0;
    SDL_Log("Remix: %dx%d to 1920x1080, FSR EASU=%d", w, h, w == 1280);
  }
  int old[2], view[4], v, p;
  GetIntegerv(0x8B8D, &p);
  GetIntegerv(0x85B5, &v);
  GetIntegerv(0xBA2, view);
  U caps[] = {0xB71, 0xBE2, 0xB44, 0xC11, 0xB90};
  int enabled[5];
  for (int i = 0; i < 5; i++) {
    enabled[i] = IsEnabled(caps[i]);
    Disable(caps[i]);
  }
  for (int i = 0; i < 2; i++) {
    GetIntegeri_v(0x8069, i, old + i);
    if (!sidebar)
      CopyTextureSubImage2D(tex[i], 0, 0, 0, 0, 0, w, h);
    if (!sidebar)
      BindTextureUnit(i, tex[i]);
  }
  UseProgram(program);
  BindVertexArray(vao);
  int oldLight, oldReflection, oldUV;
  GetIntegeri_v(0x8069, 4, &oldUV);
  GetIntegeri_v(0x8069, 3, &oldReflection);
  GetIntegeri_v(0x8069, 2, &oldLight);
  int live = !sidebar && traceScene();
  if (live)
    BindTextureUnit(2, lighting);
  if(live){BindTextureUnit(3,reflection); BindTextureUnit(4,projectUV);}
  Uniform4f(1, live, image ? I(image, 0x2d4858 + 104) : 0, live, 0);

  int inCar = !sidebar && lastSim;
  int showHints = inCar && (now - entered < 9500 || previousSpeed < .7f);
  int cockpit = inCar && lastSim[0x22fc] & 1;
  coachExt.lightsOn = signalOutput.lamp_low || signalOutput.lamp_high;
  coachExt.highBeam = signalOutput.lamp_high;
  coachExt.turnLeft = signalOutput.dash_turn_left;
  coachExt.turnRight = signalOutput.dash_turn_right;
  coachExt.hazard = signalOutput.lamp_hazard;
  coachExt.stalled = signalOutput.stalled;
  coachExt.absLevel = vehicle.sig.absWarning ? 1.f : 0.f;
  int tip = adviceNative(sidebar);
  U lamps = coachLastLamps;
  // uHudDrive.z uses the bit layout in effect_next.glsl. Signal state owns blink timing.
  U flags = (1u << 17) |
            ((lamps & COACH_LAMP_TURN_L) ? 1u << 1 : 0) |
            ((lamps & COACH_LAMP_TURN_R) ? 1u << 2 : 0) |
            ((lamps & COACH_LAMP_HIGH_BEAM) ? 1u << 4 : 0) |
            ((lamps & COACH_LAMP_LOW_BEAM) ? 1u << 5 : 0) |
            ((lamps & COACH_LAMP_HANDBRAKE) ? 1u << 6 : 0) |
            ((lamps & COACH_LAMP_ABS) ? 1u << 7 : 0) |
            ((lamps & COACH_LAMP_SHIFT_UP) ? 1u << 16 : 0);
  if (inCar && I(lastSim, 5920))
    flags |= 1u << 12;
  float raceTime = inCar ? (float)(now - entered) * .001f : 0.f;
  float redline = inCar ? F(lastSim, 5800) : 0.f;
  Uniform4f(0, inCar ? previousSpeed : 0,
            image && I(image, 0x2d4858 + 100) == 2, tip,
            (now % 2400) / 2400.f);
  Uniform4f(2, 1920, 1080, inCar ? (cockpit ? 2 : 1) : 0, showHints);
  Uniform4f(3, inCar ? previousSpeed * 3.6f : 0,
            inCar ? vehicle.rpm : 0, redline, redline);
  Uniform4f(4, gear, inCar ? vehicle.steerWheelAngleDeg * .0174532925f : 0,
            (float)flags, raceTime);
  Uniform4f(5, 0, damageModel.effects.coolantTempC,
            damageModel.effects.overallDamage, raceTime);
  Uniform4f(6, damageModel.bodyZone[DMG_ZONE_FRONT],
            damageModel.bodyZone[DMG_ZONE_REAR],
            damageModel.bodyZone[DMG_ZONE_LEFT],
            damageModel.bodyZone[DMG_ZONE_RIGHT]);
  Uniform4f(7, .65f, 0, 1, damageModel.engine);
  if (!sidebar) {
    Viewport(0, 0, 1920, 1080);
    DrawArrays(4, 0, 3);
  }

  static const U blendParams[] = {0x80C9, 0x80C8, 0x80CB, 0x80CA, 0x8009, 0x883D};
  int blend[6];
  for (int i = 0; i < 6; i++)
    GetIntegerv(blendParams[i], &blend[i]);
  BlendFuncSeparate(0x0302, 0x0303, 1, 0x0303);
  BlendEquationSeparate(0x8006, 0x8006);
  Enable(0xBE2);
  if (sidebar) {
    BindTextureUnit(0, guide);
    Viewport(1688, 160, 224, 760);
    DrawArrays(4, 0, 3);
  }
  if (showHints) {
    BindTextureUnit(0, hints);
    Viewport(450, 12, 1020, 42);
    DrawArrays(4, 0, 3);
  }
  if (inCar && !cockpit) {
    BindTextureUnit(0, cluster);
    Viewport(640, showHints ? 62 : 12, 640, 132);
    DrawArrays(4, 0, 3);
  }
  if (tip >= 0) {
    BindTextureUnit(0, coach);
    Viewport(sidebar ? 620 : 18, sidebar ? 8 : 956, 680, 52);
    DrawArrays(4, 0, 3);
  }
  Disable(0xBE2);
  BlendFuncSeparate(blend[0], blend[1], blend[2], blend[3]);
  BlendEquationSeparate(blend[4], blend[5]);
  if(live){BindTextureUnit(2,oldLight); BindTextureUnit(3,oldReflection); BindTextureUnit(4,oldUV);}
  BindVertexArray(v);
  UseProgram(p);
  Viewport(view[0], view[1], view[2], view[3]);
  for (int i = 0; i < 2; i++)
    BindTextureUnit(i, old[i]);
  for (int i = 0; i < 5; i++)
    if (enabled[i])
      Enable(caps[i]);
  if (sidebar)
    return;
  ++frames;
  Tick frameTime = SDL_GetTicks();
  if (frames == 1 || frameTime - start >= 5000) {
    SDL_Log("Remix: %u frames in %u ms, GL error %x", frames, (U)(frameTime - start),
            GetError());
    if (frames > 1) {
      start = frameTime;
      frames = 0;
    }
  }
}
_Bool present(void *window) {
  void *current = SDL_GL_GetCurrentContext();
  if (current && current != context) {
    context = current;
    program = 0;
    SDL_Log("Remix: OpenGL setup %d", setup());
  }
  if (current && program)
    render();
  return originalSwap(window);
}
