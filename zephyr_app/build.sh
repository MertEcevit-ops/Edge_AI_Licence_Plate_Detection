#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# ./build.sh dev    image for the debugger (west debug), lost at power off
# ./build.sh flash  MCUboot + image for the external flash, starts by itself
# Run inside the west workspace (see README.md); extra arguments go to CMake.
set -e
APP=$(cd "$(dirname "$0")" && pwd)
export STEDGEAI_CORE_DIR=${STEDGEAI_CORE_DIR:-/opt/ST/STEdgeAI/4.0}
PATH=$PATH:$HOME/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin
# Without ST's signing tool the build only warns, but the boot ROM refuses the result.
command -v STM32_SigningTool_CLI > /dev/null || { echo "STM32CubeProgrammer is not in PATH"; exit 1; }
mode=${1:-dev}; shift || true
case $mode in
dev)   west build -p auto -b stm32n6570_dk "$APP" -d build/dev -- "$@" ;;
flash) west build -p auto -b stm32n6570_dk --sysbuild "$APP" -d build/flash -- \
	-DSB_CONFIG_BOOTLOADER_MCUBOOT=y -DSB_CONFIG_MCUBOOT_MODE_RAM_LOAD=y "$@" ;;
*)     echo "usage: $0 dev|flash [-DCONFIG_...]"; exit 1 ;;
esac
