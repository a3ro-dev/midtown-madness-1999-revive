"""Summarize local telemetry without including any names, paths or save data."""
from pathlib import Path
from statistics import median
import re
root=Path.home()/'Games/MidtownMadness'
for name in ('fsr-test','native-test','drive-test','remix'):
    text=(root/(name+'.log')).read_text(errors='replace')
    samples=[1000*int(f)/int(ms) for f,ms in re.findall(r'Remix: (\d+) frames in (\d+) ms, GL error 0\b',text) if int(ms)>=5000]
    if not samples:continue
    print(name,len(samples),'five-second intervals, median %.2f FPS, minimum %.2f FPS'%(median(samples),min(samples)))
    if name in ('drive-test','remix'):
        for sign in (-1,1):
            inputs=re.findall(r'Drive: (\d+) km/h stick=(-?\d+) steering=(-?\d+)',text)
            print('Matching steering direction samples',sign,sum(int(speed)>2 and int(stick)*sign>10000 and int(steer)*sign>0 for speed,stick,steer in inputs))
        print('Rumble requests accepted',text.count('accepted=1'),'rejected',text.count('accepted=0'))
        print('Observed shifts',len(re.findall('Drive: shift',text)))
