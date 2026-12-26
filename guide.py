"""Render the menu key once at build time. It sits in the 4:3 side margin."""
import os
import shutil
import subprocess

font = os.environ.get("REMIX_FONT", "/usr/share/fonts/noto/NotoSans-Bold.ttf")
magick = shutil.which("magick") or (shutil.which("convert") if os.name != "nt" else None)
if not magick:
    raise SystemExit("Install ImageMagick and add it to PATH")

cmd=[magick,'-size','220x620','xc:black','-font',font,'-gravity','NorthWest']
def label(text,x,y,color='white',size=18):
    cmd.extend(['-fill',color,'-pointsize',str(size),'-annotate',f'+{x}+{y}',text])
label('MENU',12,12,'#ffcc30',16)
for i,(symbol,text) in enumerate([('D-pad','Move'),('A','Select'),('B','Back'),('RT','Throttle'),('LT','Brake'),('A','Handbrake'),('B','Look back'),('X','Horn'),('Y','Camera'),('RB','Shift up'),('LB','Shift down')]):
    if i==3: label('DRIVE',12,201,'#ffcc30',16)
    y=52+i*46+(52 if i>=3 else 0)
    label(symbol,12,y,{'A':'#82df55','B':'#ff6359','X':'#66baff','Y':'#ffca34'}.get(symbol,'#c9cfd8'),16)
    label(text,81,y,'#f6f7fa',16)
raw=subprocess.check_output(cmd+['-flip','-depth','8','rgba:-'])
assert len(raw)==220*620*4
with open('build/guide.h','w') as f:
    for i in range(0,len(raw),96):print(','.join(map(str,raw[i:i+96]))+',',file=f)
cmd=[magick,'-size','900x60','xc:#0d121c','-font',font,'-gravity','NorthWest']
for x,key,name in [(21,'LS','Steer'),(171,'RT','Gas'),(300,'LT','Brake'),(460,'A','Handbrake'),(680,'LB / RB','Shift − / +')]:
    label(key,x,14,'#ffce42',21)
    label(name,x+(96 if x==680 else 47),14,'#f1f3f8',21)
raw=subprocess.check_output(cmd+['-flip','-depth','8','rgba:-'])
with open('build/hints.h','w') as f:
    for i in range(0,len(raw),96):print(','.join(map(str,raw[i:i+96]))+',',file=f)
tips=[
'Move with the D-pad. A selects. B goes back.',
'Choose Single Player to set up your drive.',
'Choose a setting. Press B to return.',
'Balance engine, effects and voice levels.',
'Use 1920 × 1080 for the sharpest picture.',
'Choose Joystick for analog steering and triggers.',
'Pick a driver, then choose Select Race.',
'Try Cruise first. Choose rain for wet streets.',
'Pick a car. Turn off Automatic for manual shifts.',
'Select a car to inspect it in the showroom.',
'Squeeze RT gently. Steer with the left stick.',
'Press RB to shift up before the redline.',
'In reverse. Brake to a stop before shifting.',
'Neutral. Press RB to engage first gear.',
'Brake with LT before turning. Ease off as you steer.',
'Wet surface. Brake earlier and steer gently.',
'Build speed gradually. Keep room to stop.',
]
cmd=[magick,'-size',f'600x{64*len(tips)}','xc:#101927','-font',font,'-gravity','NorthWest']
for i,tip in enumerate(tips):label(tip,70,(len(tips)-1-i)*64+17,'#f3f7ff',19)
raw=subprocess.check_output(cmd+['-flip','-depth','8','rgba:-'])
with open('build/tips.h','w') as f:
    for i in range(0,len(raw),96):print(','.join(map(str,raw[i:i+96]))+',',file=f)
