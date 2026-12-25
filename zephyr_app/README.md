# Licence plate reader on the STM32N6570-DK (Zephyr + NPU)

Finds and reads Turkish licence plates on the board itself. No PC is needed; one can be connected to
collect the results.

```
camera ─► DCMIPP hardware ─┬─ 480x288 RGB ─► NPU: find plates ─┐
 IMX335                    └─ 800x480 RGB565 ─► cut the plate ◄┘
                                                    │
        screen ◄─ box + text ◄─ vote over frames ◄─ NPU: read plate
        console, encrypted TCP packet ◄─ once per plate
```

Read the code in this order: `src/app_config.h` (all numbers), `src/main.c` (the loop above),
`src/camera.c`, `src/npu.c`, then `core/` (plain C without Zephyr or ST code, tested on the PC).

## State

| | |
|---|---|
| Networks trained, quantized to int8, compiled for the NPU | done |
| Accuracy of the int8 networks with the board's own C code | measured on the PC, see below |
| Firmware for debugging and for booting from flash | builds |
| Tests of `core/` and of the packet with the PC receiver | pass |
| **Run on a real board** | **not done yet**: speed, camera image and Ethernet are untested |

## Build

Needs: Zephyr SDK, [ST Edge AI Core 4.0](https://www.st.com/en/development-tools/stedgeai-core.html)
and STM32CubeProgrammer.

```bash
mkdir ws && cd ws
git clone -b zephyr-npu https://github.com/MertEcevit-ops/Edge_AI_Licence_Plate_Detection.git plate-reader
python3 -m venv .venv && . .venv/bin/activate && pip install west
west init -l --mf zephyr_app/west.yml plate-reader && west update
pip install -r zephyr/scripts/requirements-base.txt
export STEDGEAI_CORE_DIR=/opt/ST/STEdgeAI/4.0
plate-reader/zephyr_app/build.sh dev      # or: flash
```

## Run

1. Plug in the MB1854 camera and the screen. Set BOOT1 (SW1) to H, BOOT0 (SW2) to L, power on.
2. `west flash-weights` (once, and after every change of the networks)
3. Either `west debug -d build/dev`, then `c`; or `west flash -d build/flash`, set BOOT1 to L and
   power-cycle: the board then starts by itself.
4. Console: ST-LINK serial port, 115200 baud. A confirmed plate prints `PLATE 34 ABC 123 ...`.

Yellow box: found, being read. Green box: confirmed by three equal readings. Red LED: error, see the console.

To collect plates on a PC in the same network:

```bash
python3 host_app/secure_alpr_receiver.py          # on the PC
build.sh dev -DCONFIG_PLATE_LINK_HOST='"192.168.1.50"'   # address of that PC
```

The default key is public in this repository. For real use set `CONFIG_PLATE_LINK_KEY` and `KEY` in the receiver.
The packet format authenticates the encrypted data, but not the header and the IV.
Without Ethernet: `-DCONFIG_PLATE_LINK=n`.

## Networks

| | finds plates (`plaka`) | reads a plate (`oku`) |
|---|---|---|
| Type | YOLOv8n, 1 class | 9-layer CNN, CTC output |
| Input | 480x288 RGB | 160x32 grey |
| Weights in flash | 3.0 MB | 0.55 MB |
| NPU memory | 1.27 MB of 1.75 MB | 55 KB |
| Runs on | NPU (92 of 94 steps; 2 use the CPU too) | NPU only |

The detector is cut before the box decoding. Its six raw maps keep separate int8 scales and
`core/detect.c` decodes only cells above the threshold.

### Accuracy

<!-- results -->
| Finding plates | float | int8 |
|---|---|---|
| mAP50, new cars (147 plates) | 99.6 % | 96.2 % |
| mAP50-95, new cars (147 plates) | 80.0 % | 76.3 % |
| found at threshold 0.45, new cars (147 plates) | 99.3 % | 99.3 % |
| mAP50, all test photos (186 plates) | 98.4 % | 95.2 % |
| mAP50-95, all test photos (186 plates) | 78.4 % | 74.9 % |
| found at threshold 0.45, all test photos (186 plates) | 97.3 % | 97.3 % |
| photos without a plate giving a false alarm | 1 of 500 | 2 of 500 |

| Finding + reading, one single frame (178 plates) | float reader | int8 reader |
|---|---|---|
| whole plate correct | 98.9 % | 98.9 % |
| no answer (not sure enough or impossible text) | 1.1 % | 1.1 % |
| wrong text | 0.0 % | 0.0 % |

The board reports a plate only after three equal readings, which should remove part of the wrong ones.
<!-- /results -->

Measured by `training/evaluate.py` on photos that were not used for training. "New cars" leaves out cars that
also appear in training photos. The photos are car advertisements: daylight, standing cars. Expect less at
night, in rain and with moving cars.

An earlier model of this project reported 99.4 % mAP50. That split was random although the photos come in
series of the same car, so the test contained cars from training. The two numbers cannot be compared.

### Train again

```bash
cd training
python prepare_data.py RAW OUT --coco COCO     # Kaggle: smaildurcan/turkish-license-plate-dataset (CC0)
python train_detector.py OUT/data.yaml
python label_plates.py RAW OCR OUT             # plate texts for the reader, by fast-plate-ocr
python train_reader.py OCR READER --fonts *.ttf
python quantize_detector.py best.pt OUT/images/train ONNX
python quantize_reader.py READER/oku.pt OCR ONNX
python evaluate.py OUT OCR ONNX --reader ONNX
cp ONNX/*_int8.onnx ../model && ../model/generate.sh
```

COCO val2017 photos without vehicles serve as examples of "no plate". No photo is stored in this repository.

## Tests (PC)

```bash
west build -b native_sim/native/64 plate-reader/zephyr_app/tests/core -d build/test
python plate-reader/zephyr_app/tests/check_receiver.py build/test/zephyr/zephyr.exe
```

## Licences

Own code: Apache-2.0. `model/*.c, *.h` are generated by ST Edge AI Core (SLA0044, only for ST devices).
The detector was trained with Ultralytics YOLOv8 (AGPL-3.0, also covers the trained weights according to Ultralytics).
