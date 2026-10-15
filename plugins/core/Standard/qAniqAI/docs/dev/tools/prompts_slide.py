"""The DSM-to-DTM prompts slide (1280 x 680): py -I prompts_slide.py out.png"""
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 1280, 680
im = Image.new("RGB", (W, H), (22, 24, 27))
d = ImageDraw.Draw(im)
title = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 30)
head = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 19)
body = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 18)
mono = ImageFont.truetype(r"C:\Windows\Fonts\consola.ttf", 17)
d.text((40, 22), "DSM to DTM: all 32 prompts tested in the AI assistant", font=title, fill=(255, 255, 255))
d.rectangle([40, 66, 160, 69], fill=(200, 16, 46))
groups = [
    ("Standard DTM (CSF, 1 m grid)", ["dsm to dtm", "make a dtm", "buat dtm", "dsm to dtm 1 m", "make a dem", "generate dem", "digital elevation model"]),
    ("Forest / steep ground (finer cloth: more ground found under the trees)", ["dsm to dtm forest", "dsm to dtm for forest"]),
    ("Buildings, mobile lidar", ["dsm to dtm building", "dsm2dtm building area", "dsm to dtm mobile lidar", "remove buildings from the dsm", "remove buildings and trees to get dtm"]),
    ("PCI Geomatica-style filter (no cloth; terrain type, object size, gradient)", ["dsm to dtm like pci geomatica", "filter the dsm", "dsm to dtm filter object size 100 gradient 35 hilly", "dsm to dtm flat terrain bump 7 5 pit 7 5 median 9"]),
    ("Contour lines", ["dtm with 1 m contours", "contour 0.5 m", "buat contour 1 m", "contour lines every 5 m and save as asc"]),
    ("More results", ["dtm and dsm as geotiff", "dtm with ndsm", "height above ground", "make dtm 1 m and 5 m", "make dtm 1m and 5m"]),
    ("Ground and trees (the tutorial workflow: DTM 1 m and 5 m, trees coloured by height)", ["separate ground and trees", "separate ground and vegetation and colour it by height", "do it like the tutorial: ground, dtm and vegetation by height"]),
    ("Touch-ups of a DTM (draw a polygon round the area first)", ["remove this building from the dtm", "flatten the pond"]),
]
y = 84
for name, prompts in groups:
    d.text((40, y), name, font=head, fill=(255, 220, 120))
    y += 25
    x = 56
    for p in prompts:
        t = f'"{p}"'
        w = d.textlength(t, font=mono) + 22
        if x + w > W - 40:
            x = 56
            y += 22
        d.text((x, y), t, font=mono, fill=(225, 230, 235))
        x += w
    y += 30
d.text((40, H - 40), "All 32 ran without errors: 30 made their DTM / contours / ground and trees; the 2 touch-ups asked for the polygon, as they should.",
       font=body, fill=(150, 220, 150))
im.save(sys.argv[1])
print(sys.argv[1], "bottom of the list at", y)
