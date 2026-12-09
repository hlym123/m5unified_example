"""Run the unmodified PV61522 panel on a host with a scripted SPI bus and BUSY pin."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import shutil
import subprocess
import sys

here = Path(__file__).resolve().parent
root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else here.parents[2] / "M5GFX"
source = root / "src/lgfx/v1"
with TemporaryDirectory() as temp:
    build = Path(temp)
    panel = build / "panel"
    panel.mkdir()
    for name in ("Panel_HasBuffer", "Panel_PV61522"):
        for ext in ("hpp", "inl"):
            shutil.copyfile(source / "panel" / (name + "." + ext), panel / (name + "." + ext))
    shutil.copyfile(here / "io.hpp", panel / "Panel_Device.hpp")
    (build / "misc").symlink_to(source / "misc")
    for path in ("Bus.hpp", "platforms/common.hpp", "freertos/FreeRTOS.h", "freertos/semphr.h", "esp_log.h"):
        file = build / path
        file.parent.mkdir(exist_ok=True)
        file.touch()
    exe = build / "check"
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++14", "-O2", "-I" + str(build),
                    "-I" + str(root / "src"), str(here / "panel.cpp"), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
