#!/bin/sh
# repo ki jad se: sh tools/shot/run.sh  ->  /tmp/shot/*.png (Mesa EGL/GLES chahiye)
set -e
mkdir -p /tmp/shot
python3 - <<'PY'
import glob, struct, os
from PIL import Image
for p in glob.glob('app/src/main/assets/tex/*.jpg'):
    im = Image.open(p).convert('RGB'); n = os.path.basename(p)[:-4]
    open('/tmp/shot/tex%s.raw' % n, 'wb').write(struct.pack('<iii', *im.size, 3) + im.tobytes())
for n, f, mode in [('atlas', 'atlas.png', 'RGBA'), ('sky', 'sky.jpg', 'RGB'), ('char', 'char.jpg', 'RGB'), ('fabric', 'fabric_n.png', 'RGB'), ('city', 'city.webp', 'RGBA'), ('town', 'town.webp', 'RGBA')]:
    im = Image.open('app/src/main/assets/' + f).convert(mode)
    open('/tmp/shot/%s.raw' % n, 'wb').write(struct.pack('<iii', *im.size, len(mode)) + im.tobytes())
PY
g++ -O1 -std=c++17 -Itools/shot/stub -Itools/shot tools/shot/shot.cpp -lEGL -lGLESv2 -o /tmp/shot/shot
/tmp/shot/shot
python3 -c "
import glob; from PIL import Image
for p in glob.glob('/tmp/shot/*.ppm'): Image.open(p).save(p[:-4]+'.png')
"
