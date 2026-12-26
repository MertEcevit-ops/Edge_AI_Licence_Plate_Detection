#!/usr/bin/env python3
"""Train the small plate reader: 160x32 grey crop -> 40 steps x 34 classes (CTC)."""
import argparse, csv, random, time
from pathlib import Path
import cv2, numpy as np, torch
import torch.nn as nn, torch.nn.functional as F
from PIL import Image, ImageDraw, ImageFont

W, H, STEPS = 160, 32, 40
CHARS = '_0123456789ABCDEFGHIJKLMNOPRSTUVYZ'          # index 0: CTC blank
LET = CHARS[11:]

def cbr(i, o, k=3, p=None):
    return nn.Sequential(nn.Conv2d(i, o, k, padding=(k // 2 if p is None else p), bias=False), nn.BatchNorm2d(o), nn.ReLU())

class Reader(nn.Module):
    def __init__(s):
        super().__init__()
        s.net = nn.Sequential(
            cbr(1, 24), nn.MaxPool2d(2), cbr(24, 48), nn.MaxPool2d(2),
            cbr(48, 96), cbr(96, 96), nn.MaxPool2d((2, 1)), cbr(96, 128), cbr(128, 128), nn.MaxPool2d((2, 1)),
            cbr(128, 160, (2, 1), 0), cbr(160, 160, (1, 5), (0, 2)), nn.Dropout(0.1), nn.Conv2d(160, len(CHARS), 1))
    def forward(s, x):
        return s.net(x)                                # N, 34, 1, 40

def decode(logits):
    out = []
    for row in logits.squeeze(2).argmax(1).cpu().numpy():
        out.append(''.join(CHARS[c] for i, c in enumerate(row) if c and (i == 0 or c != row[i - 1])))
    return out

def random_text():
    n = random.choice([1, 2, 2, 3, 3])
    d = random.choice({1: [4, 4, 5], 2: [3, 4], 3: [2, 3]}[n])
    return f'{random.randint(1, 81):02d}', ''.join(random.choices(LET, k=n)), ''.join(random.choices('0123456789', k=d))

def synthetic(fonts):
    parts = random_text(); f = ImageFont.truetype(random.choice(fonts), random.randint(78, 92))
    dark = random.random() < .06
    im = Image.new('L', (520, 112), 40 if dark else random.randint(215, 255)); d = ImageDraw.Draw(im)
    ink = 235 if dark else random.randint(0, 45)
    d.rectangle((0, 0, 44, 112), fill=random.randint(60, 110))
    d.text((8, 74), 'TR', fill=230, font=ImageFont.truetype(fonts[0], 20))
    seg = []
    for p in parts:                                    # squeeze every glyph to the narrow plate style
        gl = []
        for c in p:
            b = f.getbbox(c); g = Image.new('L', (b[2] - b[0] + 4, b[3] - b[1] + 4), 0)
            ImageDraw.Draw(g).text((2 - b[0], 2 - b[1]), c, 255, font=f)
            gl.append(g.resize((22 if c in '1I' else random.randint(40, 47), 82)))
        seg.append(gl)
    width = sum(g.width + 5 for s in seg for g in s); gap = max(8, (520 - 56 - width) // 3)
    x = 56 + random.randint(0, 10)
    for s in seg:
        for g in s:
            im.paste(ink, (x, 15), g); x += g.width + random.randint(2, 7)
        x += min(gap, 60)
    im = np.array(im.crop((0, 0, max(520, x), 112)))
    pad = 60; im = cv2.copyMakeBorder(im, pad, pad, pad, pad, cv2.BORDER_CONSTANT, value=random.randint(10, 160))
    return im, (pad, pad, im.shape[1] - pad, im.shape[0] - pad), ''.join(parts)

def crop(im, box, jit, tilt=None):
    """What the board cuts: the upright box around the plate, which may be tilted inside it."""
    x0, y0, x1, y1 = box; w, h = x1 - x0, y1 - y0; c = np.float32([(x0 + x1) / 2, (y0 + y1) / 2])
    if tilt is None: tilt = 0 if not jit else np.random.normal(0, 2.5) if random.random() < .5 else random.uniform(-15, 15)
    a = np.deg2rad(tilt); r = np.float32([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]])
    w, h = w * abs(np.cos(a)) + h * abs(np.sin(a)), h * abs(np.cos(a)) + w * abs(np.sin(a))
    q = np.float32([[-.53 * w, -.58 * h], [.53 * w, -.58 * h], [.53 * w, .58 * h], [-.53 * w, .58 * h]])
    if jit:                                            # detector errors and perspective
        q += np.random.uniform(-1, 1, (1, 2)).astype(np.float32) * [.02 * w, .06 * h]
        q *= np.random.uniform(.97, 1.05, (1, 2)).astype(np.float32)
        q += np.random.normal(0, 1, (4, 2)).astype(np.float32) * [.01 * w, .04 * h]
    q = (q @ r.T + c).astype(np.float32)
    s = random.uniform(.3, 1.0) if jit else 1.0        # far plates have few pixels
    tw = max(48, int(min(w, 230) * s)); th = max(12, int(tw * h / w))
    M = cv2.getPerspectiveTransform(q.astype(np.float32), np.float32([[0, 0], [tw, 0], [tw, th], [0, th]]))
    if w > 1.5 * tw: im = cv2.GaussianBlur(im, (0, 0), .35 * w / tw)
    return cv2.resize(cv2.warpPerspective(im, M, (tw, th), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE), (W, H), interpolation=cv2.INTER_LINEAR)

def dirt(g):
    g = g.astype(np.float32)
    if random.random() < .3:
        k = random.choice([3, 5, 7]); m = np.zeros((k, k), np.float32); m[k // 2] = 1 / k
        g = cv2.filter2D(g, -1, m if random.random() < .6 else m.T)
    if random.random() < .3: g = cv2.GaussianBlur(g, (0, 0), random.uniform(.4, 1.3))
    if random.random() < .3: g *= np.linspace(random.uniform(.4, 1), random.uniform(.4, 1), W, dtype=np.float32)[None]
    g = (g - 128) * random.uniform(.35, 1.3) + 128 + random.uniform(-70, 50)
    return np.clip(g + np.random.normal(0, random.uniform(0, 12), g.shape), 0, 255).astype(np.uint8)

class Data(torch.utils.data.Dataset):
    def __init__(s, rows, folder, fonts, n, synth):
        s.rows, s.n, s.fonts, s.synth = rows, n, fonts, synth
        s.im = [cv2.imread(str(folder / r['file']), 0) for r in rows]
        s.box = [[float(r[k]) for k in ('x0', 'y0', 'x1', 'y1')] for r in rows]
    def __len__(s): return s.n or len(s.rows)
    def __getitem__(s, i):
        if s.n is None: g, t = crop(s.im[i], s.box[i], False), s.rows[i]['text']
        else:
            random.seed(); np.random.seed(random.getrandbits(32))
            if random.random() < s.synth: im, b, t = synthetic(s.fonts)
            else:
                k = random.randrange(len(s.rows)); im, b, t = s.im[k], s.box[k], s.rows[k]['text']
            g = dirt(crop(im, b, True))
        y = [CHARS.index(c) for c in t]
        return torch.from_numpy(g)[None].float() / 255, torch.tensor(y + [0] * (9 - len(y))), len(y), t

def score(m, dl, dev):
    m.eval(); ok = n = 0; bad = []
    with torch.no_grad():
        for x, _, _, t in dl:
            for p, q in zip(decode(m(x.to(dev))), t):
                n += 1; ok += p == q
                if p != q: bad.append(f'{q}->{p}')
    return ok / n, bad

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('data', type=Path); ap.add_argument('out', type=Path)
    ap.add_argument('--fonts', nargs='+', required=True); ap.add_argument('--epochs', type=int, default=60)
    a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True); torch.manual_seed(0)
    if torch.version.hip: torch.backends.cudnn.enabled = False     # see train_detector.py: MIOpen BatchNorm needs missing headers
    R = [r for r in csv.DictReader(open(a.data / 'labels.csv')) if r['text']]
    held = {r['text'] for r in R if r['split'] != 'train'}
    S = {k: [r for r in R if r['split'] == k and (k != 'train' or r['text'] not in held)] for k in ('train', 'val', 'test')}
    print({k: len(v) for k, v in S.items()}, 'unique', {k: len({r['text'] for r in v}) for k, v in S.items()}, flush=True)
    dev = 'cuda'; f = a.data / 'crop'
    tr = torch.utils.data.DataLoader(Data(S['train'], f, a.fonts, 256 * 80, .5), 256, num_workers=10, persistent_workers=True, drop_last=True)
    va, te = (torch.utils.data.DataLoader(Data(S[k], f, a.fonts, None, 0), 64) for k in ('val', 'test'))
    m = Reader().to(dev); print('parameters', sum(p.numel() for p in m.parameters()))
    opt = torch.optim.AdamW(m.parameters(), 2e-3, weight_decay=1e-2)
    sch = torch.optim.lr_scheduler.OneCycleLR(opt, 4e-3, total_steps=a.epochs * len(tr)); best = -1
    for e in range(a.epochs):
        m.train(); L = 0; t0 = time.time()
        for x, y, n, _ in tr:
            lp = F.log_softmax(m(x.to(dev)).squeeze(2), 1).permute(2, 0, 1)
            loss = F.ctc_loss(lp, y.to(dev), torch.full((len(x),), STEPS, device=dev), n.to(dev), zero_infinity=True)
            opt.zero_grad(); loss.backward(); nn.utils.clip_grad_norm_(m.parameters(), 5); opt.step(); sch.step(); L += loss.item()
        s, bad = score(m, va, dev)
        if s >= best: best = s; torch.save(m.state_dict(), a.out / 'reader.pt')
        if e % 3 == 2 or e == a.epochs - 1: print(f'{e + 1} loss {L / len(tr):.4f} val {s:.4f} {time.time() - t0:.0f}s {bad[:6]}', flush=True)
    m.load_state_dict(torch.load(a.out / 'reader.pt')); s, bad = score(m, te, dev); print(f'TEST whole plates {s:.4f} ({len(S["test"])})', bad)

if __name__ == '__main__': main()
