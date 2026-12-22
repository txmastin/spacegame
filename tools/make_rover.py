"""The rover drone's sprite sheet, made from the starship_interiors sweeper
robot: recoloured hazard orange with a red eye, and given a pair of crab
pincers that open (first half of the strip) and close (second half).

    python3 tools/make_rover.py         assets/starship_interiors/animated/robot_sweeper_strip.png         assets/ship_parts/rover_drone.png  /tmp/rover_preview.png
"""
import sys
from PIL import Image
src, out, preview = sys.argv[1], sys.argv[2], sys.argv[3]
strip = Image.open(src).convert('RGBA')
FW, FH, N = 16, 12, strip.width // 16
W, H = 18, 16
OUT = (36, 28, 42, 255)
RECOLOR = {   # white dome -> hazard orange, cyan eye -> red
    (246, 248, 250): (255, 196, 96), (230, 233, 238): (244, 152, 52),
    (210, 215, 222): (208, 112, 36), (154, 162, 174): (142, 72, 30),
    (108, 119, 132): (92, 52, 30),   (174, 244, 236): (255, 84, 70),
}
METAL, METAL_DARK = (196, 200, 212, 255), (120, 126, 140, 255)
sheet = Image.new('RGBA', (W * N, H))
for f in range(N):
    body = strip.crop((f * FW, 0, f * FW + FW, FH))
    fr = Image.new('RGBA', (W, H))
    # Pincers first, so the body sits over where the arms join it.
    closed = f >= N // 2
    for side, cx in ((-1, 4), (1, 13)):     # front corners, set wide like a crab's
        px = {}
        px[(cx, 5)] = METAL_DARK; px[(cx - side, 6)] = METAL_DARK     # the arm, into the shoulder
        px[(cx - 1, 4)] = px[(cx, 4)] = px[(cx + 1, 4)] = METAL         # the palm
        if closed:
            px[(cx - 1, 3)] = px[(cx + 1, 3)] = METAL
            px[(cx, 2)] = METAL                                          # tips met
        else:
            px[(cx - 1, 3)] = px[(cx + 1, 3)] = METAL
            px[(cx - 1, 2)] = px[(cx + 1, 2)] = METAL
            px[(cx, 1)] = px[(cx + 2 * -side, 1)] = None                 # (nothing)
            px[(cx - 1 + (1 if side < 0 else 0), 1)] = METAL             # tips hooked in
            px[(cx + 1 - (1 if side > 0 else 0), 1)] = METAL
        for (x, y), c in px.items():
            if c and 0 <= x < W: fr.putpixel((x, y), c)
    # Outline round the claws.
    claws = [(x, y) for y in range(H) for x in range(W) if fr.getpixel((x, y))[3]]
    for x, y in claws:
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < W and 0 <= ny < H and fr.getpixel((nx, ny))[3] == 0: fr.putpixel((nx, ny), OUT)
    # The body, recoloured, below the claws.
    for y in range(FH):
        for x in range(FW):
            p = body.getpixel((x, y))
            if p[3] == 0: continue
            c = RECOLOR.get(p[:3], p[:3])
            fr.putpixel((x + 1, y + 4), c + (255,))
    sheet.paste(fr, (f * W, 0))
sheet.save(out)
sheet.resize((sheet.width * 8, sheet.height * 8), Image.NEAREST).save(preview)
print(sheet.size)
