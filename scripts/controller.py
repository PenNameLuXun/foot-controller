"""Build and verify the STM32F103C8 firmware through ST-LINK."""

import argparse
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "firmware"
ELF = BUILD / "foot-controller.elf"
DIAG_MAGIC = 0x464F4F34
DIAG_WORDS = 25
STATES = ("boot", "clock fault", "probing", "sampling", "I2C fault",
          "wrong identity", "data ready timeout", "USB fault", "watchdog fault")
ATTITUDE_STATES = ("invalid", "calibrating", "ready")
ATTITUDE_FAULTS = ("-", "configuration", "gyro saturation", "accel low", "accel timeout", "accel high")
IDENTIFY = """
halt
set read_failed [catch {
    set idcode [lindex [read_memory 0xE0042000 32 1] 0]
    set flash_kib [lindex [read_memory 0x1FFFF7E0 16 1] 0]
} message]
resume
if {$read_failed} { error $message }
echo [format {FOOT IDCODE 0x%08x FLASH_KIB %d} $idcode $flash_kib]
if {($idcode & 0xfff) != 0x410 || $flash_kib != 64} {
    error {Expected STM32F103 medium-density device with 64 KiB Flash}
}
"""


def locate(program, *local_paths):
    extension = ".exe" if os.name == "nt" else ""
    for directory in local_paths:
        candidate = ROOT / ".tools" / directory / (program + extension)
        if candidate.is_file():
            return str(candidate)
    installed = shutil.which(program)
    if installed:
        return installed
    raise RuntimeError(f"{program} is required. See README.md for setup.")


def build():
    compiler = locate("arm-none-eabi-gcc", "bin")
    ninja = locate("ninja", "ninja")
    env = os.environ.copy()
    env["PATH"] = str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
    cmake = locate("cmake")
    subprocess.run(
        [cmake, "-S", "firmware", "-B", str(BUILD), "-G", "Ninja",
         f"-DCMAKE_MAKE_PROGRAM={Path(ninja).as_posix()}",
         f"-DCMAKE_TOOLCHAIN_FILE={(ROOT / 'firmware/bsp/arm-none-eabi.cmake').as_posix()}",
         "-DCMAKE_BUILD_TYPE=RelWithDebInfo"],
        cwd=ROOT, env=env, check=True,
    )
    subprocess.run([cmake, "--build", str(BUILD)], cwd=ROOT, env=env, check=True)
    subprocess.run([locate("arm-none-eabi-size", "bin"), str(ELF)], check=True)


def openocd(commands):
    tool = locate("openocd", "xpack-openocd-0.12.0-7/bin")
    result = subprocess.run(
        [tool, "-f", "interface/stlink.cfg", "-f", "target/stm32f1x.cfg",
         "-c", "gdb port disabled; tcl port disabled; telnet port disabled; "
               "adapter speed 950; init",
         "-c", commands, "-c", "shutdown"],
        cwd=ROOT, capture_output=True, text=True, errors="replace", timeout=90,
    )
    output = result.stdout + result.stderr
    for line in output.splitlines():
        if not (line.startswith(("FOOT_SAMPLE ", "xPSR: ")) or
                "halted due to debug-request" in line):
            print(line)
    result.check_returncode()
    return output


def flash():
    if not ELF.is_file():
        raise RuntimeError("Build the firmware before flashing.")
    image = ELF.relative_to(ROOT).as_posix()
    output = openocd(IDENTIFY + f"""
reset init
flash write_image erase {image}
verify_image {image}
echo {{FOOT Flash verified}}
reset run
""")
    if "FOOT Flash verified" not in output:
        raise RuntimeError("OpenOCD did not confirm Flash verification.")


def symbol_address(symbol):
    if not ELF.is_file():
        raise RuntimeError("Build the matching firmware to resolve the SWD address.")
    nm = locate("arm-none-eabi-nm", "bin")
    symbols = subprocess.check_output([nm, "--defined-only", str(ELF)], text=True)
    match = re.search(rf"^([0-9a-fA-F]+) [Bb] {symbol}$", symbols, re.MULTILINE)
    if not match:
        raise RuntimeError(f"The firmware is missing the {symbol} symbol.")
    return int(match[1], 16)


def collect(count):
    address = symbol_address("foot_diagnostics")
    output = openocd(IDENTIFY + f"""
set addr 0x{address:08x}
for {{set i 0}} {{$i < {count}}} {{incr i}} {{
    set coherent 0
    for {{set retry 0}} {{$retry < 30}} {{incr retry}} {{
        halt
        set read_failed [catch {{read_memory $addr 32 {DIAG_WORDS}}} words]
        resume
        if {{$read_failed}} {{ error $words }}
        set seq [lindex $words 0]
        if {{($seq & 1) == 0}} {{
            echo "FOOT_SAMPLE $words"
            set coherent 1
            break
        }}
        sleep 2
    }}
    if {{!$coherent}} {{ error {{No coherent SWD diagnostics snapshot}} }}
    if {{$i + 1 < {count}}} {{ sleep 250 }}
}}
""")
    samples = []
    for line in output.splitlines():
        if not line.startswith("FOOT_SAMPLE "):
            continue
        values = [int(word, 0) for word in line.split()[1:]]
        if len(values) != DIAG_WORDS or values[1] != DIAG_MAGIC:
            raise RuntimeError("SRAM does not contain the expected firmware diagnostics.")
        for index in (*range(8, 14), 16, 17):
            values[index] = (values[index] + 2**31) % 2**32 - 2**31
        samples.append(values)
    if len(samples) != count:
        raise RuntimeError(f"Received {len(samples)} of {count} SWD snapshots.")
    return samples


def display(samples):
    for _, _, state, tick, identity, error, count, faults, *data in samples:
        label = STATES[state] if state < len(STATES) else f"unknown {state}"
        attitude = ATTITUDE_STATES[data[7]] if data[7] < len(ATTITUDE_STATES) else "unknown"
        angles = (
            f" pitch={data[8] / 1000:+.2f} deg roll={data[9] / 1000:+.2f} deg"
            if data[7] == 2 else ""
        )
        keys = "".join(key for bit, key in enumerate("WASD") if data[10] & (1 << bit))
        usb = "armed" if data[12] else "waiting for center" if data[11] else "offline"
        fault = ATTITUDE_FAULTS[data[13]] if data[13] < len(ATTITUDE_FAULTS) else "unknown"
        print(f"{tick:>8} ms  {label:<18} WHO_AM_I=0x{identity:02X}  "
              f"I2C=0x{error:02X}  samples={count} faults={faults}  "
              f"accel={tuple(data[:3])} gyro={tuple(data[3:6])} "
              f"SYSCLK={data[6]}  attitude={attitude}{angles}  USB={usb} keys={keys or '-'} "
              f"last attitude fault={fault} ACK={data[15]}/{data[16]}")


def request_level():
    address = symbol_address("foot_request_level")
    marker = symbol_address("foot_diagnostics") + 4
    openocd(IDENTIFY + f"""
halt
set write_failed [catch {{
    set magic [lindex [read_memory 0x{marker:08x} 32 1] 0]
    if {{$magic != 0x{DIAG_MAGIC:08x}}} {{
        error {{The target firmware does not match this calibration command}}
    }}
    mww 0x{address:08x} 1
}} message]
resume
if {{$write_failed}} {{ error $message }}
echo {{FOOT Level calibration requested}}
""")


def verify(samples):
    for row in samples:
        if row[2] != 3 or row[4] != 0x68 or row[5] != 0 or row[14] != 72_000_000:
            raise RuntimeError("Expected sampling with WHO_AM_I=0x68 at 72 MHz.")
        if not 0.8 <= math.hypot(*row[8:11]) / 16384 <= 1.2:
            raise RuntimeError("Acceleration magnitude is outside the stationary 0.8-1.2 g range.")
        if any(abs(value) * 1000 >= 10 * row[22] for value in row[11:14]):
            raise RuntimeError("Gyroscope reports at least 10 degrees/s. Keep the board still.")
    if len({row[7] for row in samples}) != 1:
        raise RuntimeError("Sensor fault count changed during sampling.")
    for before, after in zip(samples, samples[1:]):
        elapsed_ms = (after[3] - before[3]) % 2**32
        acquired = (after[6] - before[6]) % 2**32
        if elapsed_ms == 0 or not 180 <= acquired * 1000 / elapsed_ms <= 220:
            raise RuntimeError("Observed rate is outside the 180-220 Hz acceptance window.")
    rate = 1000 * ((samples[-1][6] - samples[0][6]) % 2**32) / (
        (samples[-1][3] - samples[0][3]) % 2**32)
    print(f"Stationary check passed across {len(samples)} snapshots, {rate:.1f} samples/s.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("build")
    commands.add_parser("probe")
    commands.add_parser("calibrate-level")
    flash_parser = commands.add_parser("flash")
    flash_parser.add_argument("--confirmed-single-supply", action="store_true", required=True,
                              help="Confirm the Blue Pill has exactly one power source.")
    for command in ("sample", "verify"):
        subparser = commands.add_parser(command)
        subparser.add_argument("--count", type=int, choices=range(2, 121), default=12,
                               metavar="2-120")
    args = parser.parse_args()

    if args.command == "build":
        build()
    elif args.command == "probe":
        openocd(IDENTIFY)
    elif args.command == "flash":
        flash()
    elif args.command == "calibrate-level":
        request_level()
    else:
        samples = collect(args.count)
        display(samples)
        if args.command == "verify":
            verify(samples)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
