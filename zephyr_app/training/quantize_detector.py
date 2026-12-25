#!/usr/bin/env python3
"""best.pt -> int8 QDQ ONNX for the STM32N6 NPU.

The graph is cut before the box decoding: six raw maps leave the network (box
and score for strides 8/16/32). Each keeps its own int8 scale, so the scores do
not lose resolution next to box values, and the CPU decodes only cells that pass
the threshold. Input: uint8-range RGB already scaled by 1/255 (scale is folded).
"""
import argparse, random
from pathlib import Path
import cv2, numpy as np, onnx, torch
from onnxruntime.quantization import (CalibrationDataReader, CalibrationMethod, QuantFormat,
                                      QuantType, quantize_static)
from onnxruntime.quantization.shape_inference import quant_pre_process
from ultralytics import YOLO

W, H = 480, 288
# The board feeds raw pixels 0..255, so the input scale must be exactly 1/255. Calibration
# alone would pick the range it happens to see.
INPUT_SCALE = {'TensorQuantOverrides': {'image': [{'quant_type': QuantType.QInt8, 'scale': np.array(1 / 255, np.float32),
                                                   'zero_point': np.array(-128, np.int8)}]}}
NAMES = [f'{k}{s}' for s in (8, 16, 32) for k in ('box', 'cls')]

class Raw(torch.nn.Module):
    def __init__(self, m):
        super().__init__(); self.m = m
    def forward(self, x):
        y = []
        for l in self.m.model[:-1]:
            if l.f != -1:
                x = y[l.f] if isinstance(l.f, int) else [x if j == -1 else y[j] for j in l.f]
            x = l(x); y.append(x)
        d = self.m.model[-1]
        f = [y[j] for j in d.f]
        out = []
        for i in range(3):
            out += [d.cv2[i](f[i]), d.cv3[i](f[i])]
        return tuple(out)

def frame(path):
    """Same view as the board: centre crop to 5:3, then resize."""
    img = cv2.imread(str(path)); h, w = img.shape[:2]
    r = min(w / W, h / H); cw, ch = int(W * r), int(H * r)
    x, y = (w - cw) // 2, (h - ch) // 2
    img = cv2.resize(img[y:y + ch, x:x + cw], (W, H), interpolation=cv2.INTER_AREA)
    return cv2.cvtColor(img, cv2.COLOR_BGR2RGB)

class Reader(CalibrationDataReader):
    def __init__(self, files): self.it = iter(files)
    def get_next(self):
        p = next(self.it, None)
        return None if p is None else {'image': frame(p).transpose(2, 0, 1)[None].astype(np.float32) / 255}

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pt'); ap.add_argument('images', type=Path, help='training images for calibration')
    ap.add_argument('out', type=Path); ap.add_argument('-n', type=int, default=200)
    a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True)
    m = YOLO(a.pt).model.float().eval().fuse()
    fp, prep, q = a.out / 'detector_float.onnx', a.out / 'prep.onnx', a.out / 'detector_int8.onnx'
    torch.onnx.export(Raw(m).eval(), torch.zeros(1, 3, H, W), str(fp), opset_version=13, dynamo=False,
                      input_names=['image'], output_names=NAMES)
    quant_pre_process(str(fp), str(prep))
    files = sorted(a.images.glob('*.jpg')); random.Random(3).shuffle(files)
    quantize_static(str(prep), str(q), Reader(files[:a.n]), quant_format=QuantFormat.QDQ, per_channel=True,
                    activation_type=QuantType.QInt8, weight_type=QuantType.QInt8,
                    calibrate_method=CalibrationMethod.MinMax,
                    extra_options={**INPUT_SCALE, 'CalibMovingAverage': True, 'CalibMovingAverageConstant': 0.05,
                                   'ActivationSymmetric': False, 'WeightSymmetric': True})
    prep.unlink()
    print(q, q.stat().st_size, 'float', fp.stat().st_size)

if __name__ == '__main__':
    main()
