// One in-flight lighting request. Neither the game nor the renderer blocks
// waiting for the other process. Skip stale frames on menu changes.
typedef struct {volatile U request,done;float camera[16];U rgba[384*216],refl[384*216],uv[384*216];char car[16];float pose[17][12];U count;} Light;
__declspec(dllimport) void* __stdcall CreateFileA(const char*,U,U,void*,U,U,void*);
__declspec(dllimport) void* __stdcall CreateFileMappingA(void*,void*,U,U,U,const char*);
__declspec(dllimport) void* __stdcall MapViewOfFile(void*,U,U,U,U);
__declspec(dllimport) int __stdcall CloseHandle(void*);
static Light *link;
static U projectUV, reflection, lighting, uploaded, lastResponse;
static void connectLight(void){
 if(!link){
   void *file=CreateFileA("scene3.bin",0xc0000000,3,0,3,0,0);
   if(file==(void*)-1)return;
   void *map=CreateFileMappingA(file,0,4,0,sizeof(Light),0);
   CloseHandle(file);
   if(!map)return;
   link=MapViewOfFile(map,6,0,0,sizeof(Light));
   CloseHandle(map);
 }
 CreateTextures(0x0DE1,1,&projectUV);
 TextureStorage2D(projectUV,1,0x822C,384,216); // RG16
 TextureParameteri(projectUV,0x2801,0x2600);
 TextureParameteri(projectUV,0x2800,0x2600);
 CreateTextures(0x0DE1,1,&reflection);
 TextureStorage2D(reflection,1,0x8058,384,216);
 TextureParameteri(reflection,0x2801,0x2601);
 TextureParameteri(reflection,0x2802,0x812F);
 TextureParameteri(reflection,0x2803,0x812F);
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
      TextureSubImage2D(reflection,0,0,0,384,216,0x1908,0x1401,link->refl);
      TextureSubImage2D(projectUV,0,0,0,384,216,0x8227,0x1403,link->uv);
      uploaded=done;lastResponse=now;
      if(done%600==1)SDL_Log("RTX: received frame %u",done);
    }
    for(int i=0;i<4;i++)for(int j=0;j<3;j++)
      link->camera[4*i+j]=F(params,68+12*i+4*j);
    link->camera[3]=F(params,36);link->camera[7]=F(params,40);
    if(!(link->camera[3]>.01f && link->camera[7]>.01f))return 0;
    for(int i=0;i<15;i++){
      char c=image[NPC_MMSTATE_RVA+108+i];
      link->car[i]=(c>='A' && c<='Z')?c+32:c;
    }
    link->car[15]=0;
    for(int i=0;i<12;i++) link->pose[0][i]=F(lastSim,160+4*i);
    link->count=1;
    if(npc && (npc->flags & NPC_FLAG_TELEMETRY_VALID) && now-npc->tick<150){
      for(U i=0;i<npc->numNpcs && i<NPC_MAX;i++){
        NpcEntry *e=&npc->npcs[i];
        float x=e->heading[0],z=e->heading[1],dt=(now-npc->tick)*.001f;
        if(!(x*x+z*z>.94f && x*x+z*z<1.06f))continue;
        float *m=link->pose[link->count++];
        m[0]=-z;m[1]=0;m[2]=x;m[3]=0;m[4]=1;m[5]=0;m[6]=-x;m[7]=0;m[8]=-z;
        for(int k=0;k<3;k++)m[9+k]=e->pos[k]+dt*e->vel[k];
      }
    }
    __atomic_store_n(&link->request,done+1,__ATOMIC_RELEASE);
 }
 return uploaded && now-lastResponse<80;
}
