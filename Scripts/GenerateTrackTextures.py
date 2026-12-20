"""Generate original seamless synthetic height-derived textures with Python 3."""
import math, random, struct
from pathlib import Path
rng = random.Random(470)
n = 256
for kind in ['Steel','Wood','Concrete','Stone']:
    cells = 12
    seeds = {(x,y):(rng.random(),rng.random(),rng.random()) for x in range(cells) for y in range(cells)}
    H = []
    for y in range(n):
        for x in range(n):
            a,b = x*math.tau/n,y*math.tau/n
            h = rng.random()*.14 + .48
            if kind == 'Stone':
                u,v = x*cells/n,y*cells/n
                distances = []
                for i in range(int(u)-1,int(u)+2):
                    for j in range(int(v)-1,int(v)+2):
                        ox,oy,c = seeds[i%cells,j%cells]
                        distances.append((math.hypot(u-i-ox,v-j-oy),c))
                (d,c),(e,_) = sorted(distances)[:2]
                h += .34*c - .17*d - .27*max(0,1-7*(e-d))
            elif kind == 'Wood':
                h += .09*math.sin(48*b+3*math.sin(a)+5*math.sin(5*b))+.06*math.cos(97*b+math.sin(3*a))
            elif kind == 'Steel':
                h = .78+.045*math.sin(87*b)+.06*rng.random()
            else:
                h += .09*math.sin(4*a+math.cos(7*b))+.18*rng.random()
            H.append(h)
    def height(x,y): return H[(y%n)*n+x%n]
    for normal in (False,True):
        data = bytearray(struct.pack('<BBB5xHHHHBB',0,0,2,0,0,n,n,24,32))
        for y in range(n):
            for x in range(n):
                if normal:
                    k = 2 if kind == 'Stone' else .65
                    dx,dy = k*(height(x-1,y)-height(x+1,y)),k*(height(x,y-1)-height(x,y+1))
                    s = 127/math.sqrt(1+dx*dx+dy*dy)
                    data.extend(int(128+s*t) for t in (1,dy,dx))
                else:
                    data.extend([round(255*height(x,y))]*3)
        Path('T_SYNTH_'+kind+('_N' if normal else '_D')+'.tga').write_bytes(data)
