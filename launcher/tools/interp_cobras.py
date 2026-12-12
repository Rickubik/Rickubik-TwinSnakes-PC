# MGSTT 2.1 - cobras do fundo do launcher: as 36 fotos nativas (4 por segundo) viram um laco fluido a 24 q/s.
# Tira as fotos repetidas, gera os quadros do meio por fluxo optico (Farneback, ida e volta) e fecha o laco
# na emenda 35->0 com mais passos. Saida: res/reel-v8/snake-motion-NNN (JPEG), originais em res/reel-v8-native.
import os, sys, glob, shutil
import numpy as np, cv2

here = os.path.dirname(os.path.abspath(__file__))
res = os.path.join(here, '..', 'res', 'reel-v8')
keep = os.path.join(here, '..', 'res', 'reel-v8-native')
os.makedirs(keep, exist_ok=True)
for f in glob.glob(os.path.join(res, 'native-frame-*')):
    shutil.move(f, os.path.join(keep, os.path.basename(f)))
for f in glob.glob(os.path.join(res, 'snake-motion-*')):
    os.remove(f)

src = [cv2.imread(f, cv2.IMREAD_COLOR) for f in sorted(glob.glob(os.path.join(keep, 'native-frame-*')))]
frames = [src[0]]
for im in src[1:]:
    if np.abs(im.astype(np.int16) - frames[-1].astype(np.int16)).mean() > 0.3:
        frames.append(im)
print('fotos', len(src), 'unicas', len(frames))

def flow(a, b):
    ga, gb = cv2.cvtColor(a, cv2.COLOR_BGR2GRAY), cv2.cvtColor(b, cv2.COLOR_BGR2GRAY)
    return cv2.calcOpticalFlowFarneback(ga, gb, None, 0.5, 4, 31, 5, 7, 1.5, 0)

h, w = frames[0].shape[:2]
gx, gy = np.meshgrid(np.arange(w, dtype=np.float32), np.arange(h, dtype=np.float32))
def warp(im, f):
    return cv2.remap(im, gx + f[..., 0], gy + f[..., 1], cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT)

out = []
n = len(frames)
for i in range(n):
    a, b = frames[i], frames[(i + 1) % n]
    d = np.abs(a.astype(np.int16) - b.astype(np.int16)).mean()
    steps = int(max(5, min(16, round(6 * d / 2.9))))
    f01, f10 = flow(a, b), flow(b, a)
    for s in range(steps):
        t = s / steps
        if s == 0:
            out.append(a); continue
        ft0 = -(1 - t) * t * f01 + t * t * f10
        ft1 = (1 - t) * (1 - t) * f01 - t * (1 - t) * f10
        im = (1 - t) * warp(a, ft0).astype(np.float32) + t * warp(b, ft1).astype(np.float32)
        out.append(np.clip(im + 0.5, 0, 255).astype(np.uint8))
total = 0
# the launcher's dark veil (alpha 108 of 7,16,19) baked in: the window no longer fills it per frame
veil_a = 108 / 255.0
veil = np.array([19, 16, 7], np.float32)  # BGR
out = [np.clip(im.astype(np.float32) * (1 - veil_a) + veil * veil_a + 0.5, 0, 255).astype(np.uint8) for im in out]
for j, im in enumerate(out):
    p = os.path.join(res, 'snake-motion-%03d' % j)
    ok, buf = cv2.imencode('.jpg', im, [cv2.IMWRITE_JPEG_QUALITY, 84])
    open(p, 'wb').write(buf.tobytes()); total += len(buf)
print('quadros', len(out), 'bytes', total, 'segundos a 24', round(len(out) / 24, 2))
