"""Run with PlatformIO's Python to check the Olimex radio profiles."""

from pathlib import Path
import re
import shlex
import subprocess

from platformio.project.config import ProjectConfig


def check():
    root = Path(__file__).resolve().parents[2]
    config = ProjectConfig(str(root / "platformio.ini"), parse_extra=False)
    config.read(str(root / "variants/olimex_esp32_poe/platformio.ini"), parse_extra=False)

    def profile(target):
        flags = config.get("env:Olimex_ESP32_PoE_" + target, "build_flags")
        args = [arg for flag in flags if flag.startswith(("-D", "-I", "-include"))
                for arg in shlex.split(flag)]
        result = subprocess.check_output(["cc", "-E", "-dM", "-x", "c", *args, "-"],
                                         cwd=root, input="", text=True)
        return dict(re.findall(r"^#define (\w+) (.*)$", result, re.MULTILINE))

    def pins(macros):
        return tuple(macros.get(key) for key in (
            "P_LORA_DIO_0", "P_LORA_DIO_1", "P_LORA_BUSY", "P_LORA_RESET",
            "SX126X_RXEN", "PIN_BOARD_SDA", "PIN_BOARD_SCL"))

    split = (None, "33", "35", "RADIOLIB_NC", "32", None, None)
    wio = "SX1262_repeater"
    default = profile(wio)
    assert pins(default) == split and default["OLIMEX_WIO_RESET_GPIO"] == "0"
    assert (default["PIN_GPS_TX"], default["PIN_GPS_RX"]) == ("36", "4")

    for target in ("repeater", "SX1276_repeater", "SX1276_C1_repeater"):
        radio = profile(target)
        assert radio["RADIO_CLASS"] == "CustomSX1276" and radio["SX127X_FORCE_RFO"] == "1"
        expected = ("RADIOLIB_NC", None, None, None) if "C1" in target else ("16", None, "32", "33")
        assert pins(radio) == ("4", "36", None, *expected)

    uext = "${olimex_wio_wiring.uext}"
    config.set("olimex_wio_wiring", "repeater", uext)
    assert pins(profile(wio)) == (None, "36", "4", "16", None, "32", "33")
    config.set("olimex_wio_wiring", "repeater", uext + "\n-D OLIMEX_UEXT_FREE_I2C=1")
    radio = profile(wio)
    assert pins(radio) == (None, "36", "4", "RADIOLIB_NC", None, None, None)
    assert radio["RADIO_CLASS"] == "CustomSX1262" and radio["SX126X_DIO3_TCXO_VOLTAGE"] == "1.8"
    assert "OLIMEX_WIO_RESET_GPIO" not in radio and "PIN_GPS_TX" not in radio
    for target in ("companion", "companion_ble_ethernet", "companion_ethernet"):
        assert pins(profile(target)) == split


if __name__ == "__main__":
    check()
