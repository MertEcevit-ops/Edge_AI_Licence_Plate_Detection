#!/bin/bash
# int8 ONNX -> C code for the NPU + weights for the flash. Needs ST Edge AI Core 4.0.
set -e
cd "$(dirname "$0")"
: "${STEDGEAI_CORE_DIR:?set it to the ST Edge AI Core folder, e.g. /opt/ST/STEdgeAI/4.0}"
OBJCOPY=${OBJCOPY:-arm-none-eabi-objcopy}
gen() { # name, flash address (the same as in name.mpool)
	local tmp; tmp=$(mktemp -d)
	"$STEDGEAI_CORE_DIR"/Utilities/linux/stedgeai generate --target stm32n6 --model "$1_int8.onnx" --name "$1" \
		--st-neural-art "$1@neuralart.json" --no-inputs-allocation \
		--input-data-type uint8 --inputs-ch-position chlast --output-data-type int8 --outputs-ch-position chlast \
		--workspace "$tmp/ws" --output "$tmp/out" > "$tmp/log" 2>&1 || { tail -30 "$tmp/log"; exit 1; }
	cp "$tmp/out/$1".{c,h} "$tmp/out/$1_ecblobs.h" "$tmp/out/stai_$1".{c,h} .
	sed -i -E "s#$tmp/?##g; s#$PWD/?##g; s#$STEDGEAI_CORE_DIR#STEdgeAI#g" "$1".{c,h} stai_"$1".{c,h} # no local paths
	$OBJCOPY -I binary -O ihex --change-addresses "$2" "$tmp/out/$1_atonbuf.xSPI2.raw" "$1_weights.hex"
	grep -E 'npuRAM[3-6] .*\]: |octoFlash .*\]: +[0-9.]+ [kM]B|number of epochs|hybrid|pure (soft|hard)' "$tmp/out/$1_generate_report.txt" | tr -s ' ' | sort -u
	rm -r "$tmp"
}
gen detector 0x70800000
gen reader 0x70C00000
