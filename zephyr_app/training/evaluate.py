#!/usr/bin/env python3
"""Measures the int8 networks with the C code of the board (core/*.c), on photos never used in training.

Every photo is turned into the two images the camera hardware would give: 480x288 RGB for the
detector and 800x480 RGB565 for the reader.
"""
import argparse, csv, ctypes as C, json, subprocess, tempfile
from pathlib import Path
import cv2, numpy as np, onnx, onnxruntime as ort

NW, NH, SW, SH = 480, 288, 800, 480
HERE = Path(__file__).resolve().parent.parent

class QMap(C.Structure): _fields_ = [('q', C.c_void_p), ('scale', C.c_float), ('zero', C.c_int)]
class Level(C.Structure): _fields_ = [('box', QMap), ('score', QMap), ('w', C.c_int), ('h', C.c_int), ('stride', C.c_int)]
class Box(C.Structure): _fields_ = [(k, C.c_float) for k in ('x0', 'y0', 'x1', 'y1', 'score')]
class Image(C.Structure): _fields_ = [('px', C.c_void_p), ('w', C.c_int), ('h', C.c_int)]

def load_core():
    so = Path(tempfile.mkdtemp()) / 'core.so'
    subprocess.run(['gcc', '-O2', '-shared', '-fPIC', '-I', HERE / 'core', '-o', so,
                    *[HERE / 'core' / f for f in ('detect.c', 'plate_text.c', 'image.c')], '-lm'], check=True)
    L = C.CDLL(str(so)); L.plate_text_decode.restype = C.c_float; L.plate_text_valid.restype = C.c_bool
    L.detect_decode.argtypes = [C.POINTER(Level), C.c_float, C.c_float, C.POINTER(Box), C.c_int]
    L.image_crop_grey.argtypes = [C.POINTER(Image)] + [C.c_float] * 4 + [C.c_void_p, C.c_int, C.c_int]
    return L

class Net:
    """int8 or float ONNX; outputs come back as int8 maps with their scale, as on the NPU."""
    def __init__(s, path):
        m = onnx.load(path); init = {i.name: onnx.numpy_helper.to_array(i) for i in m.graph.initializer}
        s.q = []
        for o in m.graph.output:                       # read the int8 tensor in front of the last DequantizeLinear
            n = next(n for n in m.graph.node if o.name in n.output)
            s.q.append((float(init[n.input[1]]), int(init[n.input[2]])) if n.op_type == 'DequantizeLinear' else None)
        so = ort.SessionOptions(); so.intra_op_num_threads = 8
        s.s = ort.InferenceSession(str(path), so, providers=['CPUExecutionProvider'])
    def __call__(s, x):
        out = []
        for y, q in zip(s.s.run(None, {'image': x}), s.q):
            y = y[0].transpose(1, 2, 0)                # channels last
            if q is None:                              # float network, kept as reference
                out.append((y, None))
            else:
                out.append((np.ascontiguousarray(np.clip(np.round(y / q[0]) + q[1], -128, 127).astype(np.int8)), q))
        return out

def detect(L, out, thr, iou=.45, top=50):
    if out[0][1] is None:                              # float reference: plain numpy version of core/detect.c
        B = []
        for i, st in enumerate((8, 16, 32)):
            b, c = out[2 * i][0], out[2 * i + 1][0][..., 0]; p = 1 / (1 + np.exp(-c))
            for y, x in zip(*np.where(p >= thr)):
                d = b[y, x].reshape(4, 16); d = np.exp(d - d.max(1, keepdims=True)); d = (d * np.arange(16)).sum(1) / d.sum(1)
                B.append([(x + .5 - d[0]) * st, (y + .5 - d[1]) * st, (x + .5 + d[2]) * st, (y + .5 + d[3]) * st, p[y, x]])
        B.sort(key=lambda b: -b[4]); keep = []
        for b in B:
            if all(iou_(b, k) <= iou for k in keep): keep.append(b)
        return keep[:top]
    lv = (Level * 3)()
    for i, st in enumerate((8, 16, 32)):
        (b, qb), (c, qc) = out[2 * i], out[2 * i + 1]
        lv[i] = Level(QMap(b.ctypes.data, *qb), QMap(c.ctypes.data, *qc), NW // st, NH // st, st)
    r = (Box * top)(); n = L.detect_decode(lv, thr, iou, r, top)
    return [[b.x0, b.y0, b.x1, b.y1, b.score] for b in r[:n]]

def iou_(a, b):
    w = min(a[2], b[2]) - max(a[0], b[0]); h = min(a[3], b[3]) - max(a[1], b[1])
    if w <= 0 or h <= 0: return 0.
    return w * h / ((a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - w * h)

def view(img, boxes):
    """5:3 window of full width around the plates (the user points the camera at the car)."""
    h, w = img.shape[:2]; cw, ch = (w, w * .6) if w * .6 <= h else (h / .6, h)
    cx, cy = (np.mean([[(b[0] + b[2]) / 2, (b[1] + b[3]) / 2] for b in boxes], 0) if boxes else (w / 2, h / 2))
    x0, y0 = np.clip(cx - cw / 2, 0, w - cw), np.clip(cy - ch / 2, 0, h - ch)
    c = img[int(y0):int(y0 + ch), int(x0):int(x0 + cw)]; out = []
    for b in boxes:
        v = [(b[0] - x0) / cw, (b[1] - y0) / ch, (b[2] - x0) / cw, (b[3] - y0) / ch]
        inside = max(0, min(v[2], 1) - max(v[0], 0)) * max(0, min(v[3], 1) - max(v[1], 0)) / max((v[2] - v[0]) * (v[3] - v[1]), 1e-9)
        out.append(np.clip(v, 0, 1) if inside > .6 else None)
    return c, out

def turn(c, boxes, tilt):
    """Turns the whole photo, as a tilted camera would. Returns it and the plate centers (0..1)."""
    h, w = c.shape[:2]; M = cv2.getRotationMatrix2D((w / 2, h / 2), tilt, 1)
    p = [M @ [(b[0] + b[2]) / 2 * w, (b[1] + b[3]) / 2 * h, 1] for b in boxes]
    return (cv2.warpAffine(c, M, (w, h), borderMode=cv2.BORDER_REFLECT) if tilt else c), [(x / w, y / h) for x, y in p]

def screen_image(c):
    """The 800x480 RGB565 image of the camera hardware."""
    s = cv2.resize(c, (SW, SH), interpolation=cv2.INTER_AREA if c.shape[1] > SW else cv2.INTER_LINEAR).astype(np.uint16)
    return np.ascontiguousarray(((s[..., 2] >> 3) << 11) | ((s[..., 1] >> 2) << 5) | (s[..., 0] >> 3))

def read(L, net, s, d):
    """Reads one found plate exactly as src/main.c does. Returns the text and whether the board would accept it."""
    x0, y0, x1, y1 = np.array(d[:4]) * SW / NW; mx, my = (x1 - x0) * .03, (y1 - y0) * .08
    grey = np.zeros((32, 160), np.uint8)
    L.image_crop_grey(C.byref(Image(s.ctypes.data, SW, SH)), x0 - mx, y0 - my, x1 + mx, y1 + my, grey.ctypes.data, 160, 32)
    (o, q), = net(grey[None, None].astype(np.float32) / 255)
    if q is None: q = (float(np.abs(o).max() / 127), 0); o = np.ascontiguousarray(np.round(o / q[0]).astype(np.int8))
    buf = C.create_string_buffer(12); conf = L.plate_text_decode(C.byref(QMap(o.ctypes.data, *q)), 40, buf)
    return buf.value.decode(), conf >= .8 and bool(L.plate_text_valid(buf))

def ap(dets, gts, thr):
    """dets: list of (image, box+score); gts: {image: [boxes]}. All-point interpolated AP."""
    used = {k: [False] * len(v) for k, v in gts.items()}; tp = []
    for i, d in sorted(dets, key=lambda t: -t[1][4]):
        o = [iou_(d, g) for g in gts.get(i, [])]; j = int(np.argmax(o)) if o else -1
        good = j >= 0 and o[j] >= thr and not used[i][j]
        if good: used[i][j] = True
        tp.append(good)
    n = sum(map(len, gts.values())); tp = np.array(tp, float); c = np.cumsum(tp)
    r = np.r_[0, c / n, 1]; p = np.r_[1, c / np.arange(1, len(tp) + 1), 0]; p = np.maximum.accumulate(p[::-1])[::-1]
    return float(np.sum(np.diff(r) * p[1:]))

def main():
    ap_ = argparse.ArgumentParser(); ap_.add_argument('yolo', type=Path); ap_.add_argument('ocr', type=Path); ap_.add_argument('models', type=Path)
    ap_.add_argument('--reader', type=Path); ap_.add_argument('--thr', type=float, default=.45); ap_.add_argument('--json', type=Path)
    a = ap_.parse_args(); L = load_core()
    lab = {r['file'][:-4]: r for r in csv.DictReader(open(a.ocr / 'labels.csv'))}
    seen = {r['text'] for r in lab.values() if r['split'] == 'train' and r['text']}
    items = []
    for p in sorted((a.yolo / 'images/test').glob('*.jpg')):
        img = cv2.imread(str(p)); h, w = img.shape[:2]
        L_ = [list(map(float, l.split()))[1:] for l in (a.yolo / 'labels/test' / f'{p.stem}.txt').read_text().split('\n') if l.strip()]
        bx = [[(x - bw / 2) * w, (y - bh / 2) * h, (x + bw / 2) * w, (y + bh / 2) * h] for x, y, bw, bh in L_]
        c, g = view(img, bx); text = [lab.get(f'{p.stem[2:]}_{i}', {}).get('text', '') for i in range(len(bx))]
        items.append((p.stem, c, [(b, t) for b, t in zip(g, text) if b is not None]))
    neg = [view(cv2.imread(str(p)), [])[0] for p in sorted((a.yolo / 'images/negtest').glob('*.jpg'))]
    net_in = lambda c: cv2.cvtColor(cv2.resize(c, (NW, NH), interpolation=cv2.INTER_AREA), cv2.COLOR_BGR2RGB).transpose(2, 0, 1)[None].astype(np.float32) / 255
    res = {}
    for name in ('float', 'int8'):
        net = Net(a.models / f'detector_{name}.onnx'); D = {}
        for k, c, _ in items: D[k] = detect(L, net(net_in(c)), .01)
        fp = sum(len(detect(L, net(net_in(c)), a.thr)) > 0 for c in neg)
        for part, keep in (('all', lambda t: True), ('new cars', lambda t: t and t not in seen)):
            G = {k: [b * [NW, NH, NW, NH] for b, t in g] for k, _, g in items if all(keep(t) for _, t in g) and g}
            dl = [(k, d) for k in G for d in D[k]]
            hit = sum(any(d[4] >= a.thr and iou_(d, g) >= .5 for d in D[k]) for k in G for g in G[k])
            n = sum(map(len, G.values())); shown = sum(d[4] >= a.thr for _, d in dl)
            res[f'{name} {part}'] = dict(plates=n, mAP50=ap(dl, G, .5), mAP50_95=float(np.mean([ap(dl, G, t) for t in np.arange(.5, .96, .05)])), recall=hit / n, precision=hit / max(shown, 1))
        res[f'{name} photos without plate'] = dict(photos=len(neg), false_alarm=fp)
    if a.reader:
        det8 = Net(a.models / 'detector_int8.onnx')
        for name, tilts in (('float', (0,)), ('int8', (0, -15, -10, -5, 5, 10, 15))):
            net = Net(a.reader / f'reader_{name}.onnx')
            for tilt in tilts:
                ok = no_answer = wrong = n = 0; bad = []
                for k, c, g in items:
                    c, centers = turn(c, [b for b, _ in g], tilt); s = screen_image(c)
                    D = [d for d in detect(L, det8(net_in(c)), a.thr)]
                    for (b, t), (cx, cy) in zip(g, centers):
                        if not t or (b[2] - b[0]) * SW < 56: continue          # no known text, or too small to be read
                        d = [d for d in D if d[0] < cx * NW < d[2] and d[1] < cy * NH < d[3]]; n += 1
                        r, sure = read(L, net, s, d[0]) if d else ('(not found)', False)
                        ok += sure and r == t; wrong += sure and r != t; no_answer += not sure
                        if r != t: bad.append(f'{t}->{r}')
                res[f'{name} reading, one frame' + (f', tilt {tilt}' if tilt else '')] = dict(plates=n, correct=ok / n, no_answer=no_answer / n, wrong=wrong / n)
                print(name, tilt, bad[:8])
    for k, v in res.items(): print(f'{k:28}', '  '.join(f'{x}={y:.4f}' if isinstance(y, float) else f'{x}={y}' for x, y in v.items()))
    if a.json: a.json.write_text(json.dumps(res, indent=1))

if __name__ == '__main__': main()
