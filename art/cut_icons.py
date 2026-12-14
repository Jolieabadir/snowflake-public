import numpy as np, sys
from PIL import Image
from scipy import ndimage as ndi
NAMES = ["snowflake","snowflake_sleep","snow_pair","cloud_snow","sun","moon","cloud_rain","cloud",
         "envelope","calendar","battery_low","battery_ok","heart","polaroid","wifi","gift"]
im = np.asarray(Image.open("sheet3.png").convert("RGB")).astype(np.int32)
H, W, _ = im.shape
r, g, b = im[..., 0], im[..., 1], im[..., 2]
green = (g > 120) & (g > r * 1.35) & (g > b * 1.35)
fg = ~green
lab, n = ndi.label(fg)
# drop anything touching the picture border (the rounded white corners of the capture)
border = set(np.unique(np.concatenate([lab[0], lab[-1], lab[:, 0], lab[:, -1]])))
cells = {}
for i, sl in enumerate(ndi.find_objects(lab), 1):
    if i in border: continue
    m = lab[sl] == i
    if m.sum() < 12: continue
    cy, cx = (sl[0].start + sl[0].stop) / 2, (sl[1].start + sl[1].stop) / 2
    k = (min(3, int(cy / (H / 4))), min(3, int(cx / (W / 4))))
    cells.setdefault(k, []).append(sl)
N = 64
for (row, col), sls in sorted(cells.items()):
    y0 = min(s[0].start for s in sls); y1 = max(s[0].stop for s in sls); x0 = min(s[1].start for s in sls); x1 = max(s[1].stop for s in sls)
    S = max(y1 - y0, x1 - x0) + 8; S += (-S) % N
    cy, cx = (y0 + y1) // 2, (x0 + x1) // 2
    ys, xs = cy - S // 2, cx - S // 2
    pad = S
    imp = np.pad(im, ((pad, pad), (pad, pad), (0, 0)), constant_values=0); fgp = np.pad(fg & ~np.isin(lab, list(border)), pad)
    crop = imp[ys + pad:ys + pad + S, xs + pad:xs + pad + S].astype(np.float64); m = fgp[ys + pad:ys + pad + S, xs + pad:xs + pad + S].astype(np.float64)
    f = S // N
    mm = m.reshape(N, f, N, f).sum((1, 3))
    cc = (crop * m[..., None]).reshape(N, f, N, f, 3).sum((1, 3)) / np.maximum(mm, 1)[..., None]
    a = (mm / (f * f) > 0.5)
    out = np.dstack([cc.round().clip(0, 255), a * 255]).astype(np.uint8)
    name = NAMES[row * 4 + col]
    Image.fromarray(out, "RGBA").save(f"v5/{name}.png")
    print(name, S, f)
# contact sheet on a twilight colour
sheet = Image.new("RGB", (8 * 136, 2 * 136), (96, 72, 150))
for i, nme in enumerate(NAMES):
    ic = Image.open(f"v5/{nme}.png").resize((128, 128), Image.NEAREST)
    sheet.paste(ic, ((i % 8) * 136 + 4, (i // 8) * 136 + 4), ic)
sheet.save("v5/contact.png")
