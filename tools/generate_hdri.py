"""Regenerate the built-in linear-radiance panoramas, using only Python's standard library."""
from math import sin, cos, pi, exp, frexp, floor
from pathlib import Path
from random import Random
from array import array

WIDTH, HEIGHT = 1536, 768
NAMES = ["01_golden_hour_terrace", "02_blue_hour_city", "03_softbox_gallery"]
ROOT = Path(__file__).resolve().parents[1] / "assets" / "hdri"

def city_lights(rng):
    """Paint radiance in a wrapped panorama; each building gets its own floor plan."""
    lights=array("f",[0])*(WIDTH*HEIGHT*3)
    roofs=[0]*WIDTH
    palette=[(1,.42,.12),(.4,.78,1),(1,.77,.42),(.98,.17,.44),(.12,1,.87)]
    def glow(x,y,rx,ry,color,power):
        for py in range(max(0,int(y-ry*2)),min(HEIGHT,int(y+ry*2)+1)):
            for px in range(int(x-rx*2),int(x+rx*2)+1):
                strength=power*exp(-2*((px-x)/rx)**2-2*((py-y)/ry)**2)
                idx=(py*WIDTH+px%WIDTH)*3
                for c in range(3): lights[idx+c]+=strength*color[c]
    x=0
    horizon=int(.54*HEIGHT)
    while x<WIDTH:
        width=rng.randrange(8,34)
        top=horizon-rng.randrange(12,100)
        for col in range(x,min(x+width,WIDTH)): roofs[col]=top
        row=top+3
        tint=rng.choice(palette[:3])
        pitch=rng.randrange(3,7)
        while row<horizon:
            if rng.random()<.47:
                start=rng.randrange(1,max(2,width-2))
                for col in range(start,min(width-1,start+rng.randrange(3,14)),pitch):
                    if rng.random()<.7:
                        glow(x+col,row,rng.uniform(.7,2.3),.9,tint,rng.uniform(.6,4))
            row+=rng.randrange(3,7)
        if rng.random()<.53:
            glow(x+width*.65,top+rng.randrange(4,20),rng.uniform(.7,7),rng.uniform(1,6),rng.choice(palette),3)
        x+=width+rng.randrange(1,5)
    for _ in range(230):
        px=rng.randrange(WIDTH)
        glow(px,horizon+5*sin(px*2*pi/WIDTH*4)+rng.uniform(-2,2),rng.uniform(1.1,3.8),.7,
             rng.choice([(1,.18,.07),(1,.83,.49)]),rng.uniform(1,5))
    return lights,roofs

def panorama(style):
    rng = Random(417)
    if style==1: lights,roofs=city_lights(rng)
    towers = [(rng.uniform(.035,.28), rng.uniform(.3,.95), rng.randrange(7)) for _ in range(100)]
    for y in range(HEIGHT):
        latitude = pi * (.5-(y+.5)/HEIGHT)
        row = bytearray()
        for x in range(WIDTH):
            u=(x+.5)/WIDTH
            angle=(u-.25)*2*pi
            h=latitude
            if style==0:
                haze=exp(-abs(h)*4)
                cloud=(.5+.5*sin(9*angle+22*h+1.8*sin(angle*17-7*h)))**3
                cloud*=exp(-((h-.12)*8)**2)
                sky=(.23+1.15*haze+.33*cloud,.22+.38*haze+.12*cloud,.51-.18*haze+.13*cloud)
                dx=2*sin((angle-.07)/2)
                d=dx*dx+(h-.085)**2
                sun=17*exp(-d*5700)+2*exp(-d*110)+.5*exp(-d*14)
                rgb=[sky[0]+sun,sky[1]+.69*sun,sky[2]+.25*sun]
                for layer in range(3):
                    ridge=.014-layer*.028+.022*sin(5*angle+layer)+.012*sin(12*angle+layer*4)+.006*cos(31*angle)
                    if h<ridge:
                        rgb=[.47-layer*.085,.28-layer*.05,.36-layer*.058]
                if h<-.09:
                    gleam=.43*exp(-dx*dx*16)*exp(-abs(h+.09)*3)
                    rgb=[.23+gleam,.14+.53*gleam,.16+.25*gleam]
                if abs(h+.11)<.003 or (h<-.11 and h>-.43 and (u*54)%1<.028):
                    rgb=[.13,.085,.105]
            elif style==1:
                horizon=exp(-abs(h)*3.8)
                rgb=[.012+.085*horizon,.018+.08*horizon,.069+.17*horizon]
                if roofs[x] and y>=roofs[x]:
                    haze=.5+.5*sin(angle*13+h*6)
                    rgb=[.016+.016*haze,.027+.02*haze,.058+.04*haze]
                if h<-.12:
                    shimmer=(.5+.5*cos(140*angle+2*sin(12*h)))**7*exp(3*h)
                    rgb=[.019+.16*shimmer,.026+.074*shimmer,.061+.19*shimmer]
                idx=(y*WIDTH+x)*3
                rgb=[v+lights[idx+c] for c,v in enumerate(rgb)]
            else:
                ceiling=max(0,sin(h)); floorlight=max(0,-sin(h))
                wall=.35+.22*cos(angle*2-.7)+.16*ceiling+.16*floorlight
                panel=(angle+.05)*7
                seam=exp(-((panel-round(panel))*66)**2)
                wash=.19*exp(-((angle+.08)*2)**2)*exp(-((h+.03)*5)**2)
                rgb=[wall*.92+.7*wash,wall*.96+.83*wash,wall+wash]
                for i in range(3): rgb[i]*=1-.12*seam

                for center,tint in ((-.64,(1,.82,.67)),(.78,(.72,.87,1)),(2.8,(1,.97,.91))):
                    dx=abs(2*sin((angle-center)/2))
                    edge=max(dx/.16,abs(h-.23)/.34)
                    glow=2.7*exp(-min(64,edge**8))+.33*exp(-edge*edge*.5)
                    for i in range(3): rgb[i]+=tint[i]*glow
                if h<-.12:
                    shade=exp(-abs(h+.12)*4)
                    rgb=[.44+.13*shade,.45+.13*shade,.46+.14*shade]
            m,e=frexp(max(rgb))
            scale=m*256/max(rgb)
            row.extend([min(255,int(c*scale)) for c in rgb]+[e+128])
        yield row

def write_hdr(path,rows):
    with path.open("wb") as f:
        f.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {HEIGHT} +X {WIDTH}\n".encode())
        for row in rows:
            f.write(bytes((2,2,WIDTH>>8,WIDTH&255)))
            for c in range(4):
                channel=row[c::4]
                for start in range(0,WIDTH,128):
                    chunk=channel[start:start+128]
                    f.write(bytes([len(chunk)])); f.write(chunk)

if __name__=="__main__":
    ROOT.mkdir(exist_ok=True)
    for i,name in enumerate(NAMES):
        write_hdr(ROOT/(name+".hdr"),panorama(i))
