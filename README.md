# Edge AI Licence Plate Reader on the STM32N6

A camera board that finds and reads Turkish licence plates **by itself**: no PC, no cloud. Two small
neural networks run on the NPU of the STM32N6, under Zephyr RTOS, at about 23 frames per second.

![Screen of the board: the plate is found and read. Plate hidden here for privacy.](docs/board_screen.png)

*Image read from the display memory of the running board. The plate is hidden here for privacy; on the board it is readable.*

## How it works

```mermaid
flowchart LR
    CAM[Camera<br/>IMX335] --> ISP[Image hardware<br/>DCMIPP]
    ISP -->|480x288 RGB| DET[NPU: detector<br/>where is a plate?]
    ISP -->|800x480| CROP[Cut out<br/>the plate]
    DET --> CROP
    CROP -->|160x32 grey| READ[NPU: reader<br/>what is written?]
    READ --> VOTE[Vote<br/>3 equal readings]
    VOTE --> LCD[Screen]
    VOTE --> UART[Serial console]
    VOTE -->|encrypted, optional| PC[PC receiver]
```

1. The camera hardware makes two images of the same moment: a small one for the network, a large one for the screen.
2. The **detector** (YOLOv8n, int8) finds the plates.
3. Each plate is cut from the large image, and the **reader** (a small CNN) turns it into text.
4. A text counts only after three frames agree and if it is a possible Turkish plate.
5. The result is drawn on the screen, printed on the console and, if wanted, sent encrypted to a PC.

## Results

| | | Measured |
|---|---|---|
| Speed | about 23 frames per second | on the board |
| Time to find plates | 27 ms on the NPU | on the board |
| Plates found, cars not seen in training | 99.3 % of 147 | on the PC |
| Found and read correctly from one single frame | 97.8 % of 178 | on the PC |
| The same with the camera tilted by 10° | 92.7 % | on the PC |
| False alarms on photos without a plate | 2 of 500 | on the PC |

"On the PC" means: the same int8 networks and the same C code as on the board, fed with test photos.

How these numbers were measured, and what they do not cover, is in [zephyr_app/README.md](zephyr_app/README.md#accuracy).

## Where to find what

| Folder | Content |
|---|---|
| **[zephyr_app/](zephyr_app/)** | **The current project.** Start here |
| `zephyr_app/src/` | Firmware. `main.c` reads from top to bottom in the order in which it runs |
| `zephyr_app/core/` | Plate logic in plain C, tested on the PC |
| `zephyr_app/model/` | Both networks: int8 ONNX, NPU code, weights for the flash |
| `zephyr_app/training/` | Python code for data, training, quantization and evaluation, plus the trained PyTorch models |
| `zephyr_app/tests/` | Unit tests |
| [host_app/](host_app/) | PC program that receives, checks and decrypts the results |
| [docs/first_version.md](docs/first_version.md) | The first version: FreeRTOS + STM32CubeIDE, plate reading on the PC (`Appli/`, `ELE529_project/`, `pythonSc_n_ONNX/`) |

## Try it

Hardware: STM32N6570-DK with its camera (MB1854) and screen. Build and flash steps are in
[zephyr_app/README.md](zephyr_app/README.md#build).

## Good to know

- Licence plates are personal data in many countries. Check the local rules before you record them.
- The encryption key in this repository is a public demo key. Change it before real use.
- The networks were trained on daylight photos of standing cars. Night, rain and fast cars are untested.

## Licences

New code in `zephyr_app/`: Apache-2.0. The generated NPU code is under ST's SLA0044 (ST devices only), and the
detector comes from Ultralytics YOLOv8 (AGPL-3.0). Details: [zephyr_app/README.md](zephyr_app/README.md#licences).
