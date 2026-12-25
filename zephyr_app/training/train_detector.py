#!/usr/bin/env python3
"""Train the YOLOv8n plate detector (deployed at 480x288, the 5:3 shape of the board's screen)."""
import argparse
import torch
import torch.nn.functional as F
from ultralytics import YOLO

if torch.version.hip:
    # MIOpen compiles BatchNorm at run time and needs C++ headers that a pip-only
    # ROCm install lacks; PyTorch's own GPU BatchNorm does not.
    def batch_norm(x, mean, var, weight=None, bias=None, training=False, momentum=0.1, eps=1e-5):
        with torch.backends.cudnn.flags(enabled=False):
            return torch.batch_norm(x, weight, bias, mean, var, training, momentum, eps, False)
    F.batch_norm = batch_norm

ap = argparse.ArgumentParser()
ap.add_argument('data'); ap.add_argument('--out', default='runs')
ap.add_argument('--weights', default='yolov8n.pt'); ap.add_argument('--epochs', type=int, default=120)
ap.add_argument('--name', default='detector_v8n_480')
a = ap.parse_args()
YOLO(a.weights).train(
    data=a.data, epochs=a.epochs, imgsz=480, batch=64, device=0, workers=10, seed=0,
    project=a.out, name=a.name, exist_ok=True, cache='ram', amp=False,
    optimizer='AdamW', lr0=1e-3, lrf=0.01, cos_lr=True, warmup_epochs=3, close_mosaic=15, patience=40,
    # a camera on a stand sees tilted, dark, far and near plates; text must never be mirrored
    degrees=8, perspective=0.0004, shear=3, scale=0.6, translate=0.15,
    fliplr=0.0, hsv_h=0.02, hsv_s=0.6, hsv_v=0.5, mixup=0.05)
