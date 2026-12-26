#include "build/samples.h"
__declspec(dllimport) _Bool SDL_InitSubSystem(U);
__declspec(dllimport) void *SDL_OpenAudioDeviceStream(U,const int*,void*,void*);
__declspec(dllimport) _Bool SDL_ResumeAudioStreamDevice(void*);
__declspec(dllimport) _Bool SDL_FlushAudioStream(void*);
__declspec(dllimport) int SDL_GetAudioStreamQueued(void*);
__declspec(dllimport) _Bool SDL_ClearAudioStream(void*);
__declspec(dllimport) _Bool SDL_PutAudioStreamData(void*,const void*,int);
__declspec(dllimport) _Bool SDL_SetAudioStreamGain(void*,float);
__declspec(dllimport) const char *SDL_getenv(const char *);
static void *foley;
static void initSfx(void) {
  static int tried;
  if(tried) return;
  tried=1;
  const int spec[]={0x8010,1,24000};
  if(SDL_getenv("MMR_NO_SFX") || !SDL_InitSubSystem(0x10)) return;
  foley=SDL_OpenAudioDeviceStream(~0u,spec,0,0);
  if(foley && !SDL_ResumeAudioStreamDevice(foley)) foley=0;
  SDL_Log("Earshot: stream=%d",foley!=0);
}
static void playCue(const Byte *pcm,int bytes,float gain,U now,int impact){
  static U lastHit, lastCue;
  if(!foley || (lastHit && now-lastHit<350)) return;
  if(impact){lastHit=now; SDL_ClearAudioStream(foley);}
  else if(SDL_GetAudioStreamQueued(foley)>0) {
    if(now-lastCue<200) return;
    SDL_ClearAudioStream(foley);
  }
  lastCue=now;
  SDL_SetAudioStreamGain(foley,gain);
  if(SDL_PutAudioStreamData(foley,pcm,bytes) && SDL_FlushAudioStream(foley))
    SDL_Log("Earshot: %d bytes gain=%d",bytes,(int)(gain*100));
}
#define CUE(name,gain,hit) playCue(sound_##name,sizeof sound_##name,gain,now,hit)
