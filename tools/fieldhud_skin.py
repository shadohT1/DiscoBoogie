"""Build FieldHUD's native bitmap controls alongside the original inventory art.

Run with Python and Pillow on Windows. Arguments are the source directory of
the user's inventory PNGs and a separate candidate directory. No game writes.
"""
import argparse
from pathlib import Path
from shutil import copyfile
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
INVENTORY = "disc chaingun grenade plasma sniper blaster elf mortar target repkit beacon gren".split()
S = 4
INK = "#07131df4"
LIP = "#869cac88"
WHITE = "#f4faff"
ICE = "#62dafa"
FIRE = "#ff876c"
MINT = "#7af5bd"
GOLD = "#ffcf69"


class Panel:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.canvas = Image.new("RGBA", (S * w, S * h))
        self.d = ImageDraw.Draw(self.canvas)

    def poly(self, color, *points):
        self.d.polygon([(round(S*x), round(S*y)) for x, y in points], fill=color)

    def rect(self, color, x, y, w, h):
        self.d.rectangle((x*S, y*S, (x+w)*S-1, (y+h)*S-1), fill=color)

    def text(self, text, size, color, x, y):
        font = ImageFont.truetype("bahnschrift.ttf", size*S)
        font.set_variation_by_name("Bold SemiCondensed")
        l, t, r, b = self.d.textbbox((0, 0), text, font=font)
        self.d.text((round(x*S-(l+r)/2), round(y*S-(t+b)/2)), text, fill=color, font=font)

    def save(self, directory, name):
        self.canvas.resize((self.w, self.h), Image.Resampling.LANCZOS).save(directory / (name+".png"))


def match(out):
    # The clock is independent of the two team panels for non-CTF modes.
    p = Panel(112, 48)
    p.poly(INK, (0,0),(112,0),(104,34),(90,43),(64,43),(56,48),(48,43),(22,43),(8,34))
    p.rect("#576f81", 1, 0, 110, 1)
    for i in (-1,0,1):
        x = 56 + i*12
        p.poly("#aec1ca" if i == 0 else "#405868", (x-4,36),(x+4,36),(x,40))
    p.save(out, "chrono")
    for side, color, body, shade in [
        ("a", ICE, "#123a50f5", "#226383"),
        ("b", FIRE, "#51262af5", "#923f37"),
    ]:
        p = Panel(134, 58)
        def wing(fill, *points):
            p.poly(fill, *((x if side == "a" else 134-x, y) for x,y in points))
        wing(INK, (0,0),(125,0),(134,36),(121,57),(37,57),(22,36))
        wing(body, (1,1),(124,1),(132,34),(22,34))
        wing(shade, (1,1),(74,1),(54,34),(22,34))
        wing(color, (0,0),(126,0),(126,2),(6,2),(25,34),(21,34))
        wing(color, (37,55),(122,55),(121,57),(38,57))
        # Small forked pennant, kept upright on both sides.
        x = 32 if side == "a" else 84
        p.poly(color, (x,8),(x+20,8),(x+14,14),(x+18,19),(x+1,19),(x-1,28),(x-4,28))
        p.save(out, "wing"+side)
    p = Panel(84, 16)
    p.text("H O M E", 14, "#c3d6e2",42,8)
    p.save(out, "home")


def meters(out):
    p = Panel(224, 66)
    p.poly(INK,(0,11),(11,0),(224,0),(214,27),(206,33),(214,39),(224,66),(11,66),(0,55))
    p.poly(LIP,(0,11),(11,0),(224,0),(222,1),(11,1),(1,12),(1,54),(11,65),(222,65),(224,66),(11,66),(0,55))
    for y, tint in ((17,MINT),(49,ICE)):
        p.rect("#273e4b",35,y-5,132,10)
        for x in range(68,167,33):
            p.rect("#89a6b6",x-1,y+7,1,2)
        p.rect(tint,0,y-6,2,12)
    p.poly(MINT,(11,10),(25,10),(25,18),(23,22),(18,25),(13,22),(11,18))
    p.poly(INK,(14,13),(22,13),(22,17),(18,21),(14,17))
    p.poly(ICE,(19,40),(25,40),(19,47),(25,47),(13,59),(16,51),(11,51))
    p.save(out,"vitals")
    for name, color in (("armor", MINT),("jet", ICE),("critical",FIRE)):
        p = Panel(132,10)
        p.rect(color,0,0,132,10)
        p.rect("#ffffff92",0,0,132,1)
        p.rect("#09172344",0,8,132,2)
        for x in range(33,132,33):
            p.rect(INK,x-1,0,1,10)
        p.save(out,name)


def rack(out):
    for active in (False,True):
        p = Panel(156,36)
        edge = GOLD if active else "#597182"
        p.poly("#182632f5" if active else "#07131ddc",(0,35),(14,0),(156,0),(156,35))
        p.poly("#624929e8" if active else "#162736cc",(1,35),(15,1),(67,1),(54,35))
        p.poly(edge,(0,35),(14,0),(18,0),(4,35))
        p.rect(edge,153,0,3,36)
        if active:
            p.rect(GOLD,18,0,135,1)
            p.poly(GOLD,(62,13),(68,18),(62,23))
        p.save(out, "selected" if active else "slot")
    p = Panel(156,36)
    p.poly(INK,(0,0),(156,0),(156,25),(145,36),(0,36))
    for x in (51,103):
        p.rect("#385061",x,8,1,20)
    p.poly(LIP,(0,35),(144,35),(156,24),(156,26),(146,36),(0,36))
    p.save(out,"items")


def glyphs(out):
    for kind, w, h, points in (("score",17,28,34), ("time",14,24,28), ("n",11,18,20)):
        for digit in "0123456789":
            p = Panel(w,h)
            p.text(digit,points,WHITE,w/2,h/2)
            p.save(out,kind+digit)
    p = Panel(8,24)
    for y in (7,14):
        p.rect(WHITE,2,y,4,4)
    p.save(out,"colon")


def build(source, out):
    if any((parent / "Tribes.exe").exists() for parent in (out.resolve(), *out.resolve().parents)):
        raise ValueError("Build in a separate folder outside the game")
    if out.exists():
        raise FileExistsError(f"Choose a new output folder. {out} already exists.")
    missing = [name+".png" for name in INVENTORY if not (source / (name+".png")).is_file()]
    if missing:
        raise FileNotFoundError("Missing inventory artwork in " + str(source) + " — " + ", ".join(missing))
    out.mkdir(parents=True)
    for icon in INVENTORY:
        copyfile(source / (icon+".png"), out / (icon+".png"))
    match(out)
    meters(out)
    rack(out)
    glyphs(out)
    copyfile(ROOT / "config/Modules/FieldHUD/FieldHUD.acs.cs", out / "FieldHUD.acs.cs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("out",type=Path)
    args=parser.parse_args()
    try:
        build(args.source,args.out)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Built FieldHUD in {args.out}")
