"""compare.py <gl frames> <vulkan frames> [out.png] : counts differing pixels, and shows the worst frame (OpenGL, Vulkan, difference)."""
import sys, os, numpy as np
from PIL import Image
a, b = sys.argv[1:3]
load = lambda d, f: np.fromfile(f'{d}/{f}', np.uint8).reshape(960, 640, 3)
rows = []
for f in sorted(set(os.listdir(a)) & set(os.listdir(b))):
    if f.endswith('.rgb') and f != '00000.rgb':  # nothing was drawn yet in the very first one
        d = np.abs(load(a, f).astype(int) - load(b, f)).max(2)
        rows.append((int((d > 8).sum()), int(d.max()), f))
print(len(rows), 'frames,', sum(r[1] == 0 for r in rows), 'identical')
for count, most, f in sorted(rows, reverse=True)[:5]:
    print(f'{f}: {count} pixels differ by more than 8, at most by {most}')
if len(sys.argv) > 3 and rows:
    f = max(rows)[2]; A, B = load(a, f), load(b, f)
    D = np.repeat((np.abs(A.astype(int) - B).max(2, keepdims=True) > 8) * 255, 3, 2).astype(np.uint8)
    Image.fromarray(np.concatenate([A, B, D], 1)).save(sys.argv[3])
