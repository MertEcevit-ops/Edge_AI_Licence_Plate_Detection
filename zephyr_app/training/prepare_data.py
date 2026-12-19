#!/usr/bin/env python3
"""Turkish plate dataset -> YOLO layout, WITHOUT the same car landing in two splits.

The photos were taken in bursts (one car, 2-4 consecutive numbers), so a random
split leaks test cars into training. Splits are made from blocks of consecutive
numbers, border images are dropped from training, exact look-alikes are removed.
"""
import argparse, json, random
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import cv2, numpy as np

BLOCK, EDGE, SIDE = 30, 3, 960

def dhash(img):
    g = cv2.resize(cv2.cvtColor(img, cv2.COLOR_BGR2GRAY), (9, 8), interpolation=cv2.INTER_AREA)
    return int.from_bytes(np.packbits(g[:, 1:] > g[:, :-1]).tobytes(), 'big')

def convert(job):
    src, lab, img_out, lab_out = job
    img = cv2.imread(str(src))
    h = dhash(img)
    s = SIDE / max(img.shape[:2])
    if s < 1:
        img = cv2.resize(img, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
    cv2.imwrite(str(img_out), img, [cv2.IMWRITE_JPEG_QUALITY, 92])
    lab_out.write_text(lab.read_text() if lab else '')
    return str(img_out), h

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('raw', type=Path); ap.add_argument('out', type=Path)
    ap.add_argument('--coco', type=Path, help='folder with val2017/ and annotations/')
    a = ap.parse_args()
    ims = {int(p.stem): p for p in (a.raw / 'images').glob('*.jpg')}
    blocks = sorted({n // BLOCK for n in ims})
    random.Random(7).shuffle(blocks)
    k = len(blocks) // 10
    part = {b: 'test' if i < k else 'val' if i < 2 * k else 'train' for i, b in enumerate(blocks)}
    jobs, where = [], {}
    for sp in ('train', 'val', 'test', 'negtest'):
        (a.out / 'images' / sp).mkdir(parents=True, exist_ok=True)
        (a.out / 'labels' / sp).mkdir(parents=True, exist_ok=True)
    def add(src, lab, sp, name):
        o = a.out / 'images' / sp / f'{name}.jpg'
        jobs.append((src, lab, o, a.out / 'labels' / sp / f'{name}.txt')); where[str(o)] = sp
    for n, p in sorted(ims.items()):
        sp = part[n // BLOCK]
        near = {part.get((n + d) // BLOCK, sp) for d in (-EDGE, EDGE)}
        if sp == 'train' and near != {'train'}:
            continue
        add(p, a.raw / 'images' / f'{n}.txt', sp, f'tr{n}')
    if a.coco:
        J = json.load(open(a.coco / 'annotations/instances_val2017.json'))
        vehicles = {c['id'] for c in J['categories'] if c['supercategory'] == 'vehicle'}
        bad = {x['image_id'] for x in J['annotations'] if x['category_id'] in vehicles}
        free = sorted(i['file_name'] for i in J['images'] if i['id'] not in bad)
        random.Random(7).shuffle(free)
        for i, f in enumerate(free[:1400]):
            sp = 'train' if i < 800 else 'val' if i < 900 else 'negtest'
            add(a.coco / 'val2017' / f, None, sp, f'bg{Path(f).stem}')
    with ProcessPoolExecutor(12) as ex:
        R = list(ex.map(convert, jobs, chunksize=16))
    held = np.array([h for p, h in R if where[p] in ('val', 'test')], dtype=np.uint64)
    dropped = 0
    for p, h in R:
        if where[p] == 'train' and np.bitwise_count(held ^ np.uint64(h)).min() <= 3:
            Path(p).unlink(); Path(p.replace('/images/', '/labels/').replace('.jpg', '.txt')).unlink(); dropped += 1
    (a.out / 'data.yaml').write_text(f'path: {a.out.resolve()}\ntrain: images/train\nval: images/val\ntest: images/test\nnames:\n  0: license_plate\n')
    print({s: len(list((a.out / 'images' / s).glob('*.jpg'))) for s in ('train', 'val', 'test', 'negtest')}, 'look-alikes dropped:', dropped)

if __name__ == '__main__':
    main()
