// One in-flight lighting request. Neither the game nor the renderer blocks
// waiting for the other process. Skip stale frames on menu changes.
typedef struct {volatile U request,done;float camera[16];U rgba[384*216];} Light;
__declspec(dllimport) void* __stdcall CreateFileA(const char*,U,U,void*,U,U,void*);
__declspec(dllimport) void* __stdcall CreateFileMappingA(void*,void*,U,U,U,const char*);
__declspec(dllimport) void* __stdcall MapViewOfFile(void*,U,U,U,U);
__declspec(dllimport) int __stdcall CloseHandle(void*);
static Light *link;
static U lighting, uploaded, lastResponse;
static void connectLight(void){
 if(!link){
   void *file=CreateFileA("light.bin",0xc0000000,3,0,3,0,0);
   if(file==(void*)-1)return;
   void *map=CreateFileMappingA(file,0,4,0,sizeof(Light),0);
   CloseHandle(file);
   if(!map)return;
   link=MapViewOfFile(map,6,0,0,sizeof(Light));
   CloseHandle(map);
 }
 CreateTextures(0x0DE1,1,&lighting);
 TextureStorage2D(lighting,1,0x8058,384,216);
 TextureParameteri(lighting,0x2801,0x2601);
 TextureParameteri(lighting,0x2802,0x812F);
 TextureParameteri(lighting,0x2803,0x812F);
 uploaded=lastResponse=0;
}
static int traceScene(void){
 if(!link||!lastSim||!lighting)return 0;
 Byte *camera=lastSim-136+18412;
 Byte *vp=PTR(camera,32);
 if(!vp)return 0;
 Byte *params=vp+24;
 U done=link->done;
 U now=(U)SDL_GetTicks();
 if(done==link->request){
    if(done && done!=uploaded){
      TextureSubImage2D(lighting,0,0,0,384,216,0x1908,0x1401,link->rgba);
      uploaded=done;lastResponse=now;
      if(done%600==1)SDL_Log("RTX: received frame %u",done);
    }
    for(int i=0;i<4;i++)for(int j=0;j<3;j++)
      link->camera[4*i+j]=F(params,68+12*i+4*j);
    link->camera[3]=F(params,36);link->camera[7]=F(params,40);
    if(!(link->camera[3]>.01f && link->camera[7]>.01f))return 0;
    __atomic_store_n(&link->request,done+1,__ATOMIC_RELEASE);
 }
 return uploaded && now-lastResponse<80;
}
