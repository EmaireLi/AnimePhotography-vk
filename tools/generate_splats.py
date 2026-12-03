"""Build the two procedural studio locations as deterministic INRIA-compatible PLYs."""
import math
import random
import struct
from pathlib import Path

out = Path(__file__).resolve().parents[1] / "assets" / "splats"
out.mkdir(exist_ok=True)
rng = random.Random(209)
u = rng.uniform
rows = bytearray()
record = struct.Struct("<14f")
fields = "x y z f_dc_0 f_dc_1 f_dc_2 opacity scale_0 scale_1 scale_2 rot_0 rot_1 rot_2 rot_3".split()


def point(pos, color, scale, axis=(1, 0, 0), opacity=.92):
    # Rotate local X onto the desired long axis.
    x, y, z = axis
    norm = math.sqrt(x*x+y*y+z*z) or 1
    x, y, z = x/norm, y/norm, z/norm
    w = math.sqrt(max(0, (1+x)/2))
    rotation = (w, 0, -z/(2*w), y/(2*w)) if w > 1e-6 else (0, 0, 1, 0)
    rows.extend(record.pack(*pos, *((v-.5)/.28209479177387814 for v in color),
                            math.log(opacity/(1-opacity)), *map(math.log, scale), *rotation))


def mix(color, light):
    return tuple(c*light for c in color)


def beam(start, end, radius, color):
    axis = tuple(b-a for a, b in zip(start, end))
    steps = max(2, math.ceil(math.dist(start, end)/(radius*.65)))
    for i in range(steps+1):
        p = tuple(a+t*i/steps for a, t in zip(start, axis))
        point(p, mix(color, u(.84, 1.12)), (radius*1.3, radius, radius), axis)


def write(name):
    count = len(rows)//record.size
    header = f"ply\nformat binary_little_endian 1.0\nelement vertex {count}\n"
    header += "".join(f"property float {f}\n" for f in fields)
    (out/name).write_bytes((header+"end_header\n").encode()+rows)
    print(name, count)
    rows.clear()


def paving(wood):
    for r in range(140):
        z = 2.2-r*.095
        for col in range(-42, 43):
            x = col*.095
            if wood:
                board = math.floor(x/.38)
                seam = .46 if col%4==0 or (r+board*19)%32==0 else 1.
                grain = .81+.16*math.sin(board*12.3)+.10*math.sin(col*6.7+r*.06)
                color = mix((.32,.153,.071), seam*grain)
                scales = (.18,.008,.072)
                point((x,.147,z), mix(color,u(.78,1.1)), scales, (0,0,1))
            else:
                step = max(0, math.floor((-z-2)/.75))*.075
                stone = math.floor((x+(r//4%2)*.3)/.62)
                seam = .58 if r%4==0 or (col+3*(r//4%2))%7==0 else 1.
                color = mix((.39,.38,.36), seam*(.92+.14*math.sin(stone*7+r//4)))
                if abs(x)>1.55: color=(.15,.23,.12)
                point((x,.145+step,z),mix(color,u(.82,1.12)),(.10,.015,.077))
    if not wood:
        for z in range(2,12):
            beam((-1.55,.16+(z-2)*.08,-z),(1.55,.16+(z-2)*.08,-z),.035,(.32,.33,.34))


def blooms(center, radius, n):
    for _ in range(n):
        a=u(0,2*math.pi); h=u(-1,1); d=radius*rng.random()**.33
        t=math.sqrt(1-h*h)*d
        pos=(center[0]+math.cos(a)*t,center[1]+h*d*.57,center[2]+math.sin(a)*t)
        pink=u(0,1)
        point(pos, mix((1.18,.40+.44*pink,.56+.34*pink),u(.7,1.2)),
              (.031,.012,.023),(u(-1,1),u(-1,1),u(-1,1)),u(.71,.96))


def shrine():
    paving(False)
    red=(.67,.099,.037)
    for z in [-4.2,-8]:
        for side in [-1,1]:
            x=side*1.04
            beam((x,.22,z),(x*.94,2.74,z),.115,red)
            beam((x,.24,z),(x,.55,z),.14,(.13,.14,.14))
        beam((-1.36,2.36,z),(1.36,2.36,z),.085,red)
        beam((0,2.32,z),(0,2.74,z),.095,red)
        for i in range(14):
            x=-1.68+i*.24
            for y,c in [(2.75,red),(2.87,(.11,.095,.09))]:
                beam((x,y+.048*x*x,z),(x+.24,y+.048*(x+.24)**2,z),.09,c)
    # Braided shimenawa and folded paper streamers below the lower lintel.
    for i in range(96):
        x=-.95+i*.02
        point((x,2.13+.18*x*x,-4.05),(.63,.45,.20),(.024,.018,.016),(1,.36*x,0))
        if i%18==8:
            beam((x,2.13+.18*x*x,-4.05),(x-.03,2.01+.18*x*x,-4.05),.019,(.95,.92,.82))
    for z in [-1.8,-4.8,-7.8]:
        for x in [-.98,.98]:
            stone=(.32,.35,.34)
            beam((x,.18,z),(x,1.18,z),.09,stone)
            for y,r,c in [(.25,.22,stone),(.86,.17,stone),(1.04,.14,(1.3,.82,.39)),(1.19,.23,stone),(1.30,.14,stone),(1.40,.07,stone)]:
                point((x,y,z),c,(r,.085,r))
    bark=(.19,.108,.087)
    for side in [-1,1]:
        for i in range(5):
            z=.0-i*2.15; x=side*u(1.65,2.25)
            beam((x,.15,z),(x+side*.25,2.5,z),.16,bark)
            for j in range(10):
                tip=(x+u(-1.05,1.05),u(2.4,3.65),z+u(-1.05,1.05))
                beam((x+side*.25,1.75,z),tip,.048,bark)
                blooms(tip,.64,310)
    # A foreground spray curling into the side of the portrait.
    joints=[(-.88,1.95,.83),(-.57,1.78,.83),(-.39,1.54,.80),(-.22,1.40,.78),(-.13,1.34,.76)]
    for start,end in zip(joints,joints[1:]):
        beam(start,end,.010,bark)
        for j in range(8):
            t=u(0,1)
            root=tuple(a+(b-a)*t for a,b in zip(start,end))
            flower=(root[0]+u(-.06,.04),root[1]-u(.02,.085),root[2]+u(-.03,.03))
            beam(root,flower,.0035,(.31,.19,.14))
            spin=u(0,6.28)
            for petal in range(5):
                a=spin+petal*2*math.pi/5
                dx,dy=math.cos(a),math.sin(a)
                point((flower[0]+dx*.016,flower[1]+dy*.016,flower[2]),
                      (1.12,u(.57,.85),.79),(.016,.009,.006),(dx,dy,.22))
            point(flower,(1.14,.69,.22),(.006,.005,.004))
    for i in range(340):
        point((u(-1.9,1.9),u(.2,2.7),u(-6,1)),(1.1,.67,.79),(.016,.006,.013),(1,u(-1,1),0))
    write("01_sakura_shrine_path.ply")


def terrace():
    paving(True)
    wood=(.29,.132,.059)
    for z in [-3.7,-6.4]:
        for y in [.39,1.03]:
            beam((-4,y,z),(4,y,z),.065,wood)
        for i in range(-12,13):
            x=i*.33
            beam((x,.16,z),(x,1.03,z),.047,wood)
    for x,z in [(-1.25,-1.2),(1.35,-1.85),(-2.25,-3)]:
        for i in range(700):
            a=u(0,6.28);r=.55*math.sqrt(rng.random())
            point((x+r*math.cos(a),.88,z+r*math.sin(a)),mix(wood,u(.8,1.4)),(.05,.017,.039))
        beam((x,.15,z),(x,.88,z),.075,wood)
        for dx in [-.60,.60]:
            beam((x+dx,.17,z),(x+dx,.94,z),.035,wood)
            point((x+dx,.57,z),wood,(.18,.04,.18))
    # Porcelain espresso cup with a dark elliptical opening and curved handle.
    for cx,cz in [(-.78,-.94),(.97,-1.72)]:
        point((cx,.90,cz),(.84,.77,.63),(.122,.015,.103))
        for i in range(60):
            a=2*math.pi*i/60
            for j in range(6):
                r=.065+j*.003
                point((cx+r*math.cos(a),.914+j*.018,cz+r*math.sin(a)),(.83,.77,.63),(.014,.020,.013))
        point((cx,1.004,cz),(.076,.037,.017),(.070,.006,.070))
        for i in range(24):
            a=i*math.pi/23
            point((cx+.069+.047*math.sin(a),.961+.035*math.cos(a),cz),(.83,.77,.63),(.011,.012,.01))
    for zi in range(3):
        z=-2.3-1.6*zi
        cable=lambda x: 2.05+.11*(x+.2)**2+.24*zi
        for i in range(100):
            x=-4+i*.08
            beam((x,cable(x),z),(x+.08,cable(x+.08),z),.012,(.09,.07,.045))
        for i in range(23):
            x=-3.85+i*.35
            beam((x,cable(x),z),(x,cable(x)-.10,z),.010,(.20,.15,.07))
            point((x,cable(x)-.13,z),(4.8,2.65,.88),(.035,.051,.035))
    for plant in range(20):
        x=rng.choice([-1,1])*u(1.0,3.7); z=u(-6,.8)
        height=u(.38,1.46)
        point((x,.38,z),(.44,.19,.10),(.19,.24,.19))
        for j in range(12):
            a=u(0,6.28);dx=.32*math.cos(a);dz=.32*math.sin(a)
            h=height*u(.6,1.1)
            beam((x,.42,z),(x+dx,.44+h,z+dz),.012,(.13,.19,.08))
            for k in range(31):
                t=u(.2,1)
                point((x+dx*t+u(-.08,.08),.44+h*t,z+dz*t+u(-.07,.07)),
                      mix((.115,.31,.115),u(.55,1.5)),(.072,.012,.028),(dx,u(-.2,.3),dz))
    # Distant foliage and lit windows beyond the railing.
    for i in range(6000):
        x=u(-5,5);y=u(.45,3.8);z=u(-7.8,-6.8)
        point((x,y,z),mix((.16,.23,.18),u(.54,1.34)),(.08,.045,.064))
    for i in range(80):
        point((u(-5,5),u(.8,2.2),u(-6.9,-6.6)),(1.7,.83,.29),(.035,.063,.029))
    write("02_cafe_terrace_evening.ply")


if __name__ == "__main__":
    shrine()
    terrace()
