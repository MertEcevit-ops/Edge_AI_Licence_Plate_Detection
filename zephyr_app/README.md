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

## Reading the code

Start with `src/main.c`. It goes from top to bottom in the order in which the program runs, one function per step:

| Step in `main.c` | What happens | Details in |
|---|---|---|
| `start_everything()` | display, NPU, camera, watchdog | |
| 1. `camera_get()` | two images of the same moment | `src/camera.c` |
| 2. `find_plates()` | detector network, boxes linked over time | `src/npu.c`, `core/detect.c`, `core/track.c` |
| 3. `read_plates()` | cut the plate, reader network, vote | `core/image.c`, `src/npu.c`, `core/plate_text.c` |
| 4. `draw_plates()` | boxes and text | `core/image.c`, `core/font.h` |
| 5. `show()` | camera buffer goes to the display without a copy | |
| 6. `print_status()` | speed on the console | |
| `report()`, once per plate | console line, encrypted packet | `src/link.c`, `core/packet.c` |

All numbers that can be changed are in `src/app_config.h`. `core/` is plain C without Zephyr or ST code, so it
is also tested on the PC, and `training/evaluate.py` uses the same files to measure the networks.

## State

| | |
|---|---|
| Camera, detector, reader and screen on a real board | work; about 23 frames per second, 100 s watched without a stop |
| Reader trained for tilted plates, and `main.c` in its present order | tested on the PC and built, **not yet run on the board** |
| Accuracy | measured on the PC with the board's own C code, see below |
| Tests of `core/` and of the packet with the PC receiver | pass |
| Ethernet, and starting from flash without a debugger | **not tested on the board yet** |

Known: loading the program again without a power cycle can leave the camera or the PSRAM without a start.
Unplug the board for a moment first.

## Build

Needs: Zephyr SDK, [ST Edge AI Core 4.0](https://www.st.com/en/development-tools/stedgeai-core.html)
and STM32CubeProgrammer.

```bash
mkdir ws && cd ws
git clone https://github.com/MertEcevit-ops/Edge_AI_Licence_Plate_Detection.git plate-reader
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

| | finds plates (`detector`) | reads a plate (`reader`) |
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
| whole plate correct | 97.8 % | 97.8 % |
| no answer (not sure enough or impossible text) | 1.1 % | 1.1 % |
| wrong text | 1.1 % | 1.1 % |

| Tilt of the camera (int8, one single frame) | correct | no answer | wrong |
|---|---|---|---|
| -15° | 83.7 % | 2.2 % | 14.0 % |
| -10° | 92.7 % | 2.2 % | 5.1 % |
| -5° | 96.1 % | 2.2 % | 1.7 % |
| 0° | 97.8 % | 1.1 % | 1.1 % |
| 5° | 94.9 % | 2.2 % | 2.8 % |
| 10° | 94.9 % | 1.7 % | 3.4 % |
| 15° | 87.1 % | 1.7 % | 11.2 % |

The board reports a plate only after three equal readings, which should remove part of the wrong ones.
<!-- /results -->

Measured by `training/evaluate.py` on photos that were not used for training. "New cars" leaves out cars that
also appear in training photos. The photos are car advertisements: daylight, standing cars. Expect less at
night, in rain and with moving cars.

An earlier model of this project reported 99.4 % mAP50. That split was random although the photos come in
series of the same car, so the test contained cars from training. The two numbers cannot be compared.

### Files

| File | Content |
|---|---|
| `training/checkpoints/detector.pt`, `reader.pt` | trained PyTorch models, the starting point for more training |
| `model/*_int8.onnx` | the same networks in int8 |
| `model/*_weights.hex` | weights for the external flash (`west flash-weights`) |
| `model/*.c, *.h` | code for the NPU, made by `model/generate.sh` |

### Train again

```bash
cd training
pip install -r requirements.txt               # and PyTorch for your GPU
python prepare_data.py RAW OUT --coco COCO     # Kaggle: smaildurcan/turkish-license-plate-dataset (CC0)
python train_detector.py OUT/data.yaml
python label_plates.py RAW OCR OUT             # plate texts for the reader, by fast-plate-ocr
python train_reader.py OCR READER --fonts *.ttf
python quantize_detector.py best.pt OUT/images/train ONNX
python quantize_reader.py READER/reader.pt OCR ONNX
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
