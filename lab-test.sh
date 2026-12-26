#!/bin/bash
set -eu
root=$HOME/Games/MidtownMadness
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cp -r vendor *.glsl *.h renderer.c guide.py build.sh "$dir"
cd "$dir"
# Simulate a menu selection, then an analog input sweep in the private test build.
python - <<'PY'
p='driving.h'
s=open(p).read().replace('int raw=originalAxis(pad,id);','''int raw=originalAxis(pad,id);
    U clock=(U)SDL_GetTicks();
    if(!menu && id==0) raw=(clock/1200)%2?26000:-26000;
    if(!menu && id==5) raw=28000;''').replace('return originalButton(pad,id)||','''if(menu && id==0)return ((U)SDL_GetTicks()%4000)<350;
    if(!menu && id==10)return ((U)SDL_GetTicks()%5000)<300;
    return 0||''')
open(p,'w').write(s)
PY
sed -i 's/    if(controller){/    if(0){/' driving.h
./build.sh "$root/lab"
cd "$root"
cp remix/{audio.ar,core.ar} lab/
sed -i 's/ResChoice=5/ResChoice=7/' lab/video.cfg
if [[ -f lab/MM.LOCK ]];then mv lab/MM.LOCK old.lock;fi
DISPLAY=:82 XDG_RUNTIME_DIR=/run/user/1000 ./lab-play
