"""What the phone says about itself over USB while its Windows runs: model, Windows version, battery.

    python tools/mtp_info.py

Windows lists the phone as a portable device (MTP). This reads the device's own properties through the
Windows Portable Devices API. Needs comtypes (in .venv: `.venv/Scripts/python -m pip install comtypes`).
No driver, no administrator prompt.

The serial number is one of the properties. It is never read here, and the device's instance ID (which
holds it) is used to open the device and never printed.

Only Microsoft-VID (`VID_045E`) devices are opened: the co-attached Nokia Lumia 830 (`VID_0421`), which
another project's agents use, can also show up as a portable device and must never be touched.
"""
import subprocess
import sys

import comtypes
import comtypes.client as cc

cc.GetModule("portabledeviceapi.dll")
cc.GetModule("portabledevicetypes.dll")
from comtypes.gen import PortableDeviceApiLib as api          # noqa: E402
from comtypes.gen import PortableDeviceTypesLib as types      # noqa: E402

WPD_INTERFACE = "{6ac27878-a6fa-4155-ba85-f98f491d4f33}"
DEVICE = comtypes.GUID("{26D4979A-E643-4626-9E2B-736DC0C92FDC}")       # WPD_DEVICE_* properties
STRINGS = {"firmware version": 3, "protocol": 6, "manufacturer": 7, "model": 8, "friendly name": 12}
NUMBERS = {"battery level, percent": 4, "power source (0 battery, 1 external)": 5}


def key(pid: int):
    k = api._tagpropertykey()
    k.fmtid, k.pid = DEVICE, pid
    return k


def device_paths() -> list[str]:
    """The interface path of each present 950 XL portable device (VID_045E only). Built from the instance ID."""
    out = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         "(Get-PnpDevice -Class WPD -PresentOnly | Where-Object InstanceId -like 'USB\\VID_045E&*').InstanceId"],
        capture_output=True, text=True).stdout
    return ["\\\\?\\" + line.strip().replace("\\", "#") + "#" + WPD_INTERFACE
            for line in out.splitlines() if line.strip()]


def main() -> int:
    paths = device_paths()
    if not paths:
        print("no 950 XL portable device on USB: is the phone connected, and its Windows running?")
        return 1
    for path in paths:
        client = cc.CreateObject(types.PortableDeviceValues, interface=api.IPortableDeviceValues)
        dev = cc.CreateObject(api.PortableDevice, interface=api.IPortableDevice)
        dev.Open(path, client)
        try:
            values = dev.Content().Properties().GetValues("DEVICE", None)
            for name, pid in STRINGS.items():
                try:
                    print(f"{name}: {values.GetStringValue(key(pid))}")
                except comtypes.COMError:
                    print(f"{name}: not given")
            for name, pid in NUMBERS.items():
                try:
                    print(f"{name}: {values.GetUnsignedIntegerValue(key(pid))}")
                except comtypes.COMError:
                    print(f"{name}: not given")
        finally:
            dev.Close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
