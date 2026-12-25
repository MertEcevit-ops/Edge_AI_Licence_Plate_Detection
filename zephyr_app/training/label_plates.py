"""Cut every labelled plate and read it with an open OCR (two looks per plate) -> labels.csv"""
import csv, re, sys
from pathlib import Path
import cv2
from fast_plate_ocr import LicensePlateRecognizer
raw, out, yolo = map(Path, sys.argv[1:4])
OK = re.compile(r'(0[1-9]|[1-7]\d|8[01])([A-PR-VYZ]\d{4,5}|[A-PR-VYZ]{2}\d{3,4}|[A-PR-VYZ]{3}\d{2,3})$')
r = LicensePlateRecognizer('cct-s-v1-global-model', device='cpu')
split = {p.stem[2:]: s for s in ('train', 'val', 'test') for p in (yolo / 'images' / s).glob('tr*.jpg')}
rows, small = [], 0
for p in sorted((raw / 'images').glob('*.jpg'), key=lambda p: int(p.stem)):
    if p.stem not in split: continue
    im = cv2.imread(str(p)); H, W = im.shape[:2]
    for i, l in enumerate(p.with_suffix('.txt').read_text().split('\n')):
        if not l.strip(): continue
        _, x, y, w, h = map(float, l.split()); x *= W; w *= W; y *= H; h *= H
        if w < 60: small += 1; continue
        # keep 25 % margin so training can jitter the crop
        x0, x1 = int(max(0, x - w * .75)), int(min(W, x + w * .75)); y0, y1 = int(max(0, y - h)), int(min(H, y + h))
        c = im[y0:y1, x0:x1]; s = min(1, 400 / w); c = cv2.resize(c, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
        name = f'{p.stem}_{i}.png'; cv2.imwrite(str(out / 'crop' / name), c)
        box = [round(v * s, 1) for v in (x - w / 2 - x0, y - h / 2 - y0, x + w / 2 - x0, y + h / 2 - y0)]
        reads = []
        for m in (0.0, 0.06):
            a = im[int(max(0, y - h * (.5 + m))):int(y + h * (.5 + m)), int(max(0, x - w * (.5 + m))):int(x + w * (.5 + m))]
            reads.append(r.run_one(cv2.cvtColor(a, cv2.COLOR_BGR2RGB)).plate.replace('_', ''))
        good = [t for t in reads if OK.match(t)]
        text = good[0] if good and len(set(good)) == 1 else ''
        rows.append([name, split[p.stem], text, int(len(good) == 2), '|'.join(reads), *box])
with open(out / 'labels.csv', 'w', newline='') as f:
    csv.writer(f).writerows([['file', 'split', 'text', 'agree', 'reads', 'x0', 'y0', 'x1', 'y1'], *rows])
for s in ('train', 'val', 'test'):
    q = [r for r in rows if r[1] == s]; print(s, len(q), 'valid', sum(bool(r[2]) for r in q), 'both reads equal', sum(r[3] and bool(r[2]) for r in q))
print('too small, skipped', small); print([r[4] for r in rows if not r[2]][:25])
