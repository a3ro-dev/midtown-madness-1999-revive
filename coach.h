static const Byte tips[]={
#include "build/tips.h"
};
static int advice(int sidebar){
    if(sidebar){
        Byte *base=GetModuleHandleA(0);
        if(I(base,I(base,60)+8)!=0x69e5f91d)return 0;
        Byte *manager=PTR(base,0x2d4388);
        int id=manager?I(manager,296):0;
        return id>=1 && id<=9?id:0;
    }
    if(!lastSim)return -1;
    if(gear==0)return 12;
    if(gear==1)return 13;
    if(previousSpeed<1)return 10;
    if(!I(lastSim,5920) && F(lastSim,5864)>.87f*F(lastSim,5800) && gear<I(lastSim,6068)-1)return 11;
    U elapsed=(U)SDL_GetTicks()-entered;
    if(elapsed<5500)return 10;
    if(elapsed<11000)return I(image,0x2d4858+100)==2?15:16;
    if(elapsed<17500)return 14;
    return -1;
}
