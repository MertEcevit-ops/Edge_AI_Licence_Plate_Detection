# SPDX-License-Identifier: Apache-2.0
"""west flash-weights: needed once, and again after every change of the networks."""
import shutil, subprocess
from pathlib import Path
from west.commands import WestCommand

class FlashWeights(WestCommand):
    def __init__(self):
        super().__init__('flash-weights', 'write the network weights to the external flash', None)

    def do_add_parser(self, adder):
        return adder.add_parser(self.name, help=self.help)

    def do_run(self, args, unknown):
        cli = shutil.which('STM32_Programmer_CLI') or \
            Path.home() / 'STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI'
        loader = Path(cli).resolve().parent / 'ExternalLoader/MX66UW1G45G_STM32N6570-DK.stldr'
        model = Path(__file__).resolve().parent.parent / 'model'
        for n in ('detector', 'reader'):
            subprocess.check_call([str(cli), '-c', 'port=SWD', 'mode=HOTPLUG', 'ap=1', '-el', str(loader),
                                   '-w', str(model / f'{n}_weights.hex'), '-v'])
