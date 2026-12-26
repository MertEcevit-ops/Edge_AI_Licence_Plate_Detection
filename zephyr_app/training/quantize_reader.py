#!/usr/bin/env python3
"""reader.pt -> int8 QDQ ONNX (160x32 grey in, 40 steps x 34 characters out)."""
import argparse, csv, random
from pathlib import Path
import cv2, numpy as np, torch
from onnxruntime.quantization import CalibrationDataReader, CalibrationMethod, QuantFormat, QuantType, quantize_static
from onnxruntime.quantization.shape_inference import quant_pre_process
from quantize_detector import INPUT_SCALE
from train_reader import H, W, Data, Reader

class Cal(CalibrationDataReader):
    def __init__(s, d, n): s.it = (d[i][0].numpy()[None] for i in range(n))
    def get_next(s):
        x = next(s.it, None); return None if x is None else {'image': x}

ap = argparse.ArgumentParser()
ap.add_argument('pt'); ap.add_argument('data', type=Path); ap.add_argument('out', type=Path)
a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True)
m = Reader(); m.load_state_dict(torch.load(a.pt, map_location='cpu')); m.eval()
fp, prep, q = a.out / 'reader_float.onnx', a.out / 'prep.onnx', a.out / 'reader_int8.onnx'
torch.onnx.export(m, torch.zeros(1, 1, H, W), str(fp), opset_version=13, dynamo=False, input_names=['image'], output_names=['chars'])
quant_pre_process(str(fp), str(prep))
R = [r for r in csv.DictReader(open(a.data / 'labels.csv')) if r['split'] == 'train' and r['text']]
quantize_static(str(prep), str(q), Cal(Data(R, a.data / 'crop', None, 400, 0), 400), quant_format=QuantFormat.QDQ, per_channel=True,
                activation_type=QuantType.QInt8, weight_type=QuantType.QInt8, calibrate_method=CalibrationMethod.MinMax,
                extra_options={**INPUT_SCALE, 'CalibMovingAverage': True, 'CalibMovingAverageConstant': 0.05, 'ActivationSymmetric': False, 'WeightSymmetric': True})
prep.unlink(); print(q, q.stat().st_size)
