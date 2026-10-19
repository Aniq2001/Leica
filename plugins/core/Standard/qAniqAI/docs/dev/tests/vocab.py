"""vocab.py <routes.txt> <ccAniqAIDlg.cpp> <allprompts.txt> <out.txt>: the words the AI's requests are made of (4 letters and
more), for the typo fixer: from the routing test, the built-in examples and the logged prompts, plus everyday words; known
misspellings left out (so they are corrected, not taken as words)"""
import re
import sys
from collections import Counter

routes, cpp, prompts, out = sys.argv[1:5]
text = []
for line in open(routes, encoding="utf-8"):
    if line.startswith("#") or not line.strip():
        continue
    text.append(line.split("\t")[0])
src = open(cpp, encoding="utf-8", errors="replace").read()
for m in re.finditer(r'^"?([^"\n{}]{3,200}?) => \{', src, re.M):
    text.append(m.group(1))
for line in open(prompts, encoding="utf-8"):
    text.append(line.strip())
words = Counter(w.lower() for t in text for w in re.findall(r"(?<![\w.\-])[A-Za-z]{4,}(?![\w.\-])", t))
# misspellings in the corpus (the matchers know some on purpose; the fixer should correct them, not keep them)
typos = {"backgroudn", "defaukt", "buidings", "buiding", "buldings", "bulding", "buildngs", "buildng", "builidngs", "builidng", "outine",
         "outlin", "outlins", "otline", "otlines", "seperate", "classfy", "clasify", "vegitation", "vegetaion", "groud", "grond",
         "remvoe", "remve", "contur", "conture", "subsmaple", "outlnie", "buidling", "biulding", "hilshade", "hillshde", "volumne"}
extra = """
about above across after again against align aligned also always another anything apart area areas around asked automatic away back
background bare base based before behind below best better between bigger black blocks blue both bottom bring brown building buildings
bump cars cell cells centre center change changed changes check choose classes classify classification clean clear close cloud clouds
colour colours color colors column columns compare contour contours convert copy corner corners create current curve cut data default
delete density detail difference distance divide doors down draw drawing each earth edge edges elevation else empty every everything
export extract face faces fast faster file files fill filter find first flat flatten floor floors folder footprint footprints forest
front full give gray grey green grid ground half hand height heights help here hide high higher hill hills hilly hole holes house houses
image inside intensity into keep large larger last layer layers left less level levels light lighter line lines list load look lower
make many mark mesh mesh meshes metre metres meter meters model models more most move much name near need never next noise none north
number object objects only open orange order origin other outline outlines outside over page part parts perspective photo picture
place plain plan plane plans please point points pole poles polygon polygons polyline polylines purple quick rather really red reduce
remove render report right road roads roof roofs rotate round same save scan scans scene second section sections select selected
separate shade shaded shape shapes show side sides size slice slope small smaller smooth smoother solid some south speed split
square steep step steps storey storeys street surface take than that them then there these thick thicker thin this those three
through tiles together tree trees triangle triangles turn under until view walls wall want water what when where which white whole
wider width window windows with without yellow your zoom please could would should tolong buang pokok bangunan rumah tingkat aras buat
simpan hutan kontur pelan lantai kurangkan semua setiap sisi keliling asingkan pisahkan bahagikan bandingkan perubahan kolam tasik
isipadu potong pecahkan bahagi penuh lengkap lama tanah jalan atas bawah warna tunjuk tukar hapus padam kecilkan besarkan saja sahaja
include includes including included texture textured glb gltf geodatabase shapefile autocad leica arcgis cityengine website online
browser laggy lightweight optimise optimize decimate subsample downsample thinned classify classified unclassified vegetation
hillshade contour orthophoto ortho raster rasterize rasterise geotiff tiff dsm dtm dem terrain ground filter cloth noise outliers
stray birds flying floating isolated statistical return returns intensity scalar field fields gpstime overlap bridge bridges deck
volume stockpile earthworks cut fill base level datum reduced
"""
for w in re.findall(r"[a-z]{4,}", extra):
    words[w] += 1
vocab = sorted(w for w in words if w not in typos)
open(out, "w", encoding="utf-8").write(" ".join(vocab))
print(len(vocab), "words")
