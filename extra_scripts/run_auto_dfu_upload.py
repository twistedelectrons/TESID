#!/usr/bin/env python3

from __future__ import annotations

import glob
import subprocess
import sys
import time
from pathlib import Path

import serial
from serial.tools import list_ports


DFU_VID = 0x0483
DFU_PID = 0xDF11
DFU_ADDRESS = "0x08000000:leave"
SERIAL_BAUD = 115200
DFU_TRIGGER = b"dfu\n"


def parse_hex(value: str) -> int:
    return int(value, 16)


def list_candidate_serial_ports(app_vid: int, app_pid: int) -> list[str]:
    matches = []
    for port in list_ports.comports():
        if (port.vid, port.pid) == (app_vid, app_pid):
            matches.append(port.device)

    if matches:
        return sorted(matches)

    usb_modem_ports = sorted(
        port.device for port in list_ports.comports() if "usbmodem" in port.device.lower()
    )
    if usb_modem_ports:
        return usb_modem_ports

    usb_modem_ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if usb_modem_ports:
        return usb_modem_ports

    return []


def dfu_present(dfu_util: str) -> bool:
    result = subprocess.run(
        [dfu_util, "-l"],
        capture_output=True,
        text=True,
        check=False,
    )
    combined_output = f"{result.stdout}\n{result.stderr}"
    return f"{DFU_VID:04x}:{DFU_PID:04x}" in combined_output.lower()


def trigger_running_firmware(app_vid: int, app_pid: int) -> bool:
    candidates = list_candidate_serial_ports(app_vid, app_pid)
    if not candidates:
        print("No matching USB CDC device is visible yet.", flush=True)
        return False

    for device in candidates:
        try:
            print(f"Trying USB CDC trigger on {device}...", flush=True)
            with serial.Serial(device, SERIAL_BAUD, timeout=0.25, write_timeout=0.5) as port:
                port.dtr = True
                time.sleep(0.15)
                port.reset_input_buffer()
                port.write(DFU_TRIGGER)
                port.flush()
            return True
        except (serial.SerialException, OSError) as exc:
            print(f"Skipping {device}: {exc}", flush=True)

    return False


def wait_for_dfu_device(dfu_util: str, timeout_seconds: float) -> bool:
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        if dfu_present(dfu_util):
            return True
        time.sleep(0.25)
    return False


def upload_with_dfu(dfu_util: str, firmware_path: str) -> int:
    command = [
        dfu_util,
        "-d",
        f"{DFU_VID:04x}:{DFU_PID:04x}",
        "-a",
        "0",
        "-s",
        DFU_ADDRESS,
        "-D",
        firmware_path,
    ]
    print("Uploading over STM32 ROM DFU...", flush=True)
    result = subprocess.run(command, text=True, capture_output=True, check=False)
    if result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)

    combined_output = f"{result.stdout}\n{result.stderr}"
    if result.returncode == 0:
        return 0

    if "Download done." in combined_output and "get_status" in combined_output:
        print(
            "dfu-util reported a post-download status error after :leave; "
            "the image download completed, so treating this as success.",
            flush=True,
        )
        return 0

    return result.returncode


def main() -> int:
    if len(sys.argv) != 5:
        print(
            "usage: run_auto_dfu_upload.py <dfu-util> <firmware.bin> <app_vid> <app_pid>",
            file=sys.stderr,
        )
        return 2

    dfu_util = str(Path(sys.argv[1]).expanduser())
    firmware_path = str(Path(sys.argv[2]).expanduser())
    app_vid = parse_hex(sys.argv[3])
    app_pid = parse_hex(sys.argv[4])

    if not Path(firmware_path).is_file():
        print(f"Firmware image not found: {firmware_path}", file=sys.stderr)
        return 2

    if dfu_present(dfu_util):
        return upload_with_dfu(dfu_util, firmware_path)

    triggered = trigger_running_firmware(app_vid, app_pid)
    if triggered and wait_for_dfu_device(dfu_util, 8.0):
        return upload_with_dfu(dfu_util, firmware_path)

    if wait_for_dfu_device(dfu_util, 1.0):
        return upload_with_dfu(dfu_util, firmware_path)

    print(
        "Automatic DFU handoff did not appear. Use the one-shot fallback: hold BOOT, "
        "tap RST, release BOOT after about 1 second, then run the upload again.",
        file=sys.stderr,
    )
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
