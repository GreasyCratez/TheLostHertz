"""pack_plates.py - brings the 3D bake (build/3d/, see render_pedal.py) to screen size and into tools/chassis/.

"base" plates are kept whole. Of the plates with the moving parts only the patches the skin cuts out are kept, the rest is
cleared, so the folder stays small.
"""
import json
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(os.path.dirname(HERE), "build", "3d")
CHASSIS = os.path.join(HERE, "chassis")


def main():
    with open(os.path.join(CHASSIS, "layout.json"), encoding="utf-8") as fh:
        layout = json.load(fh)
    for name, spec in layout.items():
        for state in ("base", "0", "1", "2"):
            path = os.path.join(WORK, "%s_%s.png" % (name, state))
            if not os.path.isfile(path):
                continue
            im = Image.open(path).convert("RGBA")
            if im.size != (1280, 628):
                im = im.convert("RGBa").resize((1280, 628), Image.LANCZOS).convert("RGBA")
            if state != "base":
                keep = Image.new("RGBA", im.size, (0, 0, 0, 0))
                for p in spec["parts"]:
                    if "patch" in p and state in p["states"]:
                        x, y, w, h = p["patch"]
                        keep.paste(im.crop((x, y, x + w, y + h)), (x, y))
                im = keep
                if not im.getbbox():
                    continue
            im.save(os.path.join(CHASSIS, "%s_%s.png" % (name, state)), optimize=True)
            print("%s_%s.png" % (name, state))


if __name__ == "__main__":
    main()
