"""Build four display-linear, red-fastest 33^3 Adobe cube tables."""
from pathlib import Path
from itertools import product

ROOT = Path(__file__).resolve().parents[1] / "assets/luts"
LOOKS = [
    ("01_fuji_daylight_fresh", (.004,.025,.028), (1.025,1.04,1.01),1.04),
    ("02_kodak_golden_warm", (.035,.022,.021), (1.08,1.015,.91),1.03),
    ("03_cyber_night_neon", (.012,.008,.057), (1.07,.97,1.12),1.14),
    ("04_anime_pastel_soft", (.068,.045,.065), (1.01,.99,1.02),.86),
]
def generate():
    ROOT.mkdir(exist_ok=True)
    for name, toe, shoulder, saturation in LOOKS:
        with (ROOT/(name+".cube")).open("w",encoding="ascii") as out:
            out.write(f'TITLE "{name}"\nLUT_3D_SIZE 33\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n')
            for b,g,r in product(range(33),repeat=3):
                rgb=[v/32 for v in (r,g,b)]
                y=sum(v*w for v,w in zip(rgb,(.2126,.7152,.0722)))
                color=[(y+(v-y)*saturation)*s + t*(1-y)**2 for v,s,t in zip(rgb,shoulder,toe)]
                out.write(" ".join(f"{max(0,min(1,v)):.6f}" for v in color)+"\n")
if __name__=="__main__":
    generate()
