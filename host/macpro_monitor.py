#!/usr/bin/env python3
"""MacPro6,1 system monitor daemon streaming NDJSON telemetry over USB serial."""

from __future__ import annotations

import argparse
import glob
import json
import logging
import os
import re
import signal
import sys
import time
from pathlib import Path
from typing import Any

LOG = logging.getLogger("macpro_monitor")

DEFAULT_BAUD = 115200
DEFAULT_INTERVAL = 1.0
DEFAULT_MBPFAN_CONF = Path("/etc/mbpfan.conf")
DEFAULT_HWMON_ROOT = Path("/sys/class/hwmon")
DEFAULT_PLATFORM_ROOT = Path("/sys/devices/platform")
DEFAULT_CPU_ROOT = Path("/sys/devices/system/cpu")
DEFAULT_MEMINFO_PATH = Path("/proc/meminfo")
DEFAULT_PROC_STAT_PATH = Path("/proc/stat")
DEFAULT_UPTIME_PATH = Path("/proc/uptime")

MAX_RECONNECT_BACKOFF = 10.0
MIN_GPU_TEMP_C = 0.0
MAX_GPU_TEMP_C = 120.0
MIN_AMBIENT_TEMP_C = 0.0
MAX_AMBIENT_TEMP_C = 80.0
MIN_CPU_TEMP_C = 0.0
MAX_CPU_TEMP_C = 125.0


def _read_text(path: Path) -> str | None:
    try:
        return path.read_text(encoding="utf-8", errors="ignore").strip()
    except OSError:
        return None


def _read_int(path: Path) -> int | None:
    text = _read_text(path)
    if text is None:
        return None
    try:
        return int(text)
    except ValueError:
        return None


def filter_valid_temp(
    raw_millideg: int | float | None,
    min_c: float,
    max_c: float,
) -> float | None:
    """Convert millidegrees C to rounded degrees C, rejecting bogus readings.

    Values must be strictly greater than min_c (so 0 and negative bogus values
    like -127, -53, -44 from applesmc are discarded) and <= max_c.
    """
    if raw_millideg is None:
        return None
    temp_c = raw_millideg / 1000.0
    if temp_c <= min_c or temp_c > max_c:
        return None
    return round(temp_c, 1)


def parse_mbpfan_conf(path: Path | str = DEFAULT_MBPFAN_CONF) -> tuple[int | None, int | None]:
    """Parse min_fan1_speed and max_fan1_speed from mbpfan.conf."""
    text = _read_text(Path(path))
    if text is None:
        return None, None

    fmin: int | None = None
    fmax: int | None = None
    for line in text.splitlines():
        # Strip inline '#' or ';' comments.
        clean = re.split(r"[#;]", line, maxsplit=1)[0].strip()
        if not clean or "=" not in clean:
            continue
        key, value = clean.split("=", 1)
        key = key.strip().lower()
        value = value.strip()
        if key == "min_fan1_speed":
            try:
                fmin = int(value)
            except ValueError:
                pass
        elif key == "max_fan1_speed":
            try:
                fmax = int(value)
            except ValueError:
                pass
    return fmin, fmax


def discover_coretemp_dir(hwmon_root: Path | str = DEFAULT_HWMON_ROOT) -> Path | None:
    """Find the hwmon directory whose name is 'coretemp'."""
    root = Path(hwmon_root)
    if not root.is_dir():
        return None
    for entry in sorted(root.glob("hwmon*")):
        if _read_text(entry / "name") == "coretemp":
            return entry
    return None


def discover_applesmc_dir(platform_root: Path | str = DEFAULT_PLATFORM_ROOT) -> Path | None:
    """Find the applesmc platform directory (files live directly under it)."""
    root = Path(platform_root)
    if not root.is_dir():
        return None
    for entry in sorted(root.glob("applesmc.*")):
        if entry.is_dir():
            return entry
    return None


def discover_applesmc_temp_map(applesmc_dir: Path | None) -> dict[str, Path]:
    """Map applesmc temp*_label strings (e.g. 'TG0D', 'TA0P') to temp*_input paths."""
    mapping: dict[str, Path] = {}
    if applesmc_dir is None or not applesmc_dir.is_dir():
        return mapping
    for label_path in sorted(applesmc_dir.glob("temp*_label")):
        label = _read_text(label_path)
        if not label:
            continue
        input_path = label_path.with_name(label_path.name.replace("_label", "_input"))
        if input_path.exists():
            mapping[label] = input_path
    return mapping


def _natural_temp_key(path: Path) -> int:
    match = re.search(r"temp(\d+)_input$", path.name)
    return int(match.group(1)) if match else 0


def read_coretemp(
    coretemp_dir: Path | None,
) -> tuple[float | None, list[float]]:
    """Read package temperature and per-core temperatures from coretemp hwmon."""
    if coretemp_dir is None or not coretemp_dir.is_dir():
        return None, []

    pkg_temp: float | None = None
    core_temps: list[float] = []

    input_paths = sorted(coretemp_dir.glob("temp*_input"), key=_natural_temp_key)
    for input_path in input_paths:
        label_path = input_path.with_name(input_path.name.replace("_input", "_label"))
        label = _read_text(label_path) or ""
        temp_c = filter_valid_temp(_read_int(input_path), MIN_CPU_TEMP_C, MAX_CPU_TEMP_C)
        if temp_c is None:
            continue
        if label.startswith("Package"):
            pkg_temp = temp_c
        elif label.startswith("Core"):
            core_temps.append(temp_c)

    if pkg_temp is None and core_temps:
        pkg_temp = round(max(core_temps), 1)
    return pkg_temp, core_temps


def read_applesmc_temps(temp_map: dict[str, Path]) -> tuple[float | None, float | None]:
    """Read GPU temp (max of valid TG0D/TG1D) and ambient temp (TA0P)."""
    gpu_candidates: list[float] = []
    for key in ("TG0D", "TG1D"):
        path = temp_map.get(key)
        if path is None:
            continue
        temp_c = filter_valid_temp(_read_int(path), MIN_GPU_TEMP_C, MAX_GPU_TEMP_C)
        if temp_c is not None:
            gpu_candidates.append(temp_c)
    tg = max(gpu_candidates) if gpu_candidates else None

    ta: float | None = None
    ta_path = temp_map.get("TA0P")
    if ta_path is not None:
        ta = filter_valid_temp(_read_int(ta_path), MIN_AMBIENT_TEMP_C, MAX_AMBIENT_TEMP_C)

    return tg, ta


def read_fan(
    applesmc_dir: Path | None,
    mbpfan_conf: Path | str = DEFAULT_MBPFAN_CONF,
) -> tuple[int | None, int | None, int | None]:
    """Read fan1 RPM and min/max bounds (preferring mbpfan.conf over applesmc)."""
    if applesmc_dir is None or not applesmc_dir.is_dir():
        return None, None, None

    fan_rpm = _read_int(applesmc_dir / "fan1_input")
    smc_min = _read_int(applesmc_dir / "fan1_min")
    smc_max = _read_int(applesmc_dir / "fan1_max")
    cfg_min, cfg_max = parse_mbpfan_conf(mbpfan_conf)

    fmin = cfg_min if cfg_min is not None else smc_min
    fmax = cfg_max if cfg_max is not None else smc_max
    return fan_rpm, fmin, fmax


def read_cpu_freqs(
    cpu_root: Path | str = DEFAULT_CPU_ROOT,
) -> tuple[int | None, int | None, int | None]:
    """Read average current CPU frequency and min/max bounds in MHz."""
    root = Path(cpu_root)
    if not root.is_dir():
        return None, None, None

    cur_vals: list[int] = []
    min_vals: list[int] = []
    max_vals: list[int] = []

    for cur_path in sorted(root.glob("cpu[0-9]*/cpufreq/scaling_cur_freq")):
        val = _read_int(cur_path)
        if val is not None and val > 0:
            cur_vals.append(val)
    for min_path in sorted(root.glob("cpu[0-9]*/cpufreq/cpuinfo_min_freq")):
        val = _read_int(min_path)
        if val is not None and val > 0:
            min_vals.append(val)
    for max_path in sorted(root.glob("cpu[0-9]*/cpufreq/cpuinfo_max_freq")):
        val = _read_int(max_path)
        if val is not None and val > 0:
            max_vals.append(val)

    mhz = round(sum(cur_vals) / len(cur_vals) / 1000.0) if cur_vals else None
    mmin = round(min(min_vals) / 1000.0) if min_vals else None
    mmax = round(max(max_vals) / 1000.0) if max_vals else None
    return mhz, mmin, mmax


def parse_meminfo_text(text: str) -> dict[str, float | None]:
    """Parse /proc/meminfo text into GB usage metrics and percentage."""
    values_kb: dict[str, int] = {}
    for line in text.splitlines():
        parts = line.split(":")
        if len(parts) != 2:
            continue
        key = parts[0].strip()
        num_parts = parts[1].strip().split()
        if not num_parts:
            continue
        try:
            values_kb[key] = int(num_parts[0])
        except ValueError:
            continue

    mem_total_kb = values_kb.get("MemTotal")
    mem_avail_kb = values_kb.get("MemAvailable")
    if mem_avail_kb is None:
        mem_free_kb = values_kb.get("MemFree", 0)
        buffers_kb = values_kb.get("Buffers", 0)
        cached_kb = values_kb.get("Cached", 0)
        if mem_total_kb is not None:
            mem_avail_kb = mem_free_kb + buffers_kb + cached_kb

    gib = 1024.0 * 1024.0
    result: dict[str, float | None] = {
        "mu": None,
        "mt": None,
        "mp": None,
        "su": None,
        "st": None,
    }
    if mem_total_kb is not None and mem_total_kb > 0 and mem_avail_kb is not None:
        mem_used_kb = max(0, mem_total_kb - mem_avail_kb)
        result["mu"] = round(mem_used_kb / gib, 1)
        result["mt"] = round(mem_total_kb / gib, 1)
        result["mp"] = round((mem_used_kb / mem_total_kb) * 100.0, 1)

    swap_total_kb = values_kb.get("SwapTotal")
    swap_free_kb = values_kb.get("SwapFree")
    if swap_total_kb is not None and swap_free_kb is not None:
        swap_used_kb = max(0, swap_total_kb - swap_free_kb)
        result["su"] = round(swap_used_kb / gib, 1)
        result["st"] = round(swap_total_kb / gib, 1)

    return result


def read_meminfo(path: Path | str = DEFAULT_MEMINFO_PATH) -> dict[str, float | None]:
    text = _read_text(Path(path))
    if text is None:
        return {"mu": None, "mt": None, "mp": None, "su": None, "st": None}
    return parse_meminfo_text(text)


def read_uptime(path: Path | str = DEFAULT_UPTIME_PATH) -> int | None:
    text = _read_text(Path(path))
    if not text:
        return None
    try:
        return int(float(text.split()[0]))
    except (ValueError, IndexError):
        return None


class CpuUsageTracker:
    """Computes CPU utilization percentage from /proc/stat deltas."""

    def __init__(self, proc_stat_path: Path | str = DEFAULT_PROC_STAT_PATH) -> None:
        self.proc_stat_path = Path(proc_stat_path)
        self._prev: tuple[int, int] | None = None

    def _read_totals(self) -> tuple[int, int] | None:
        text = _read_text(self.proc_stat_path)
        if not text:
            return None
        first_line = text.splitlines()[0]
        parts = first_line.split()
        if len(parts) < 5 or parts[0] != "cpu":
            return None
        try:
            values = [int(v) for v in parts[1:]]
        except ValueError:
            return None
        idle = values[3] + (values[4] if len(values) > 4 else 0)
        total = sum(values)
        return total, idle

    def prime(self) -> None:
        self._prev = self._read_totals()

    def sample(self) -> float | None:
        cur = self._read_totals()
        if cur is None:
            return None
        if self._prev is None:
            self._prev = cur
            return 0.0
        total_delta = cur[0] - self._prev[0]
        idle_delta = cur[1] - self._prev[1]
        self._prev = cur
        if total_delta <= 0:
            return 0.0
        busy_pct = (1.0 - (idle_delta / total_delta)) * 100.0
        return round(max(0.0, min(100.0, busy_pct)), 1)


class MetricsCollector:
    """Collects all MacPro6,1 telemetry metrics with dynamic sysfs discovery."""

    def __init__(
        self,
        hwmon_root: Path | str = DEFAULT_HWMON_ROOT,
        platform_root: Path | str = DEFAULT_PLATFORM_ROOT,
        cpu_root: Path | str = DEFAULT_CPU_ROOT,
        mbpfan_conf: Path | str = DEFAULT_MBPFAN_CONF,
        meminfo_path: Path | str = DEFAULT_MEMINFO_PATH,
        proc_stat_path: Path | str = DEFAULT_PROC_STAT_PATH,
        uptime_path: Path | str = DEFAULT_UPTIME_PATH,
    ) -> None:
        self.hwmon_root = Path(hwmon_root)
        self.platform_root = Path(platform_root)
        self.cpu_root = Path(cpu_root)
        self.mbpfan_conf = Path(mbpfan_conf)
        self.meminfo_path = Path(meminfo_path)
        self.uptime_path = Path(uptime_path)
        self.cpu_tracker = CpuUsageTracker(proc_stat_path)

        self.coretemp_dir = discover_coretemp_dir(self.hwmon_root)
        self.applesmc_dir = discover_applesmc_dir(self.platform_root)
        self.applesmc_temp_map = discover_applesmc_temp_map(self.applesmc_dir)
        self.cpu_tracker.prime()

    def collect(self) -> dict[str, Any]:
        """Collect a single telemetry dictionary matching the NDJSON schema."""
        pkg_temp, core_temps = read_coretemp(self.coretemp_dir)
        tg, ta = read_applesmc_temps(self.applesmc_temp_map)
        fan_rpm, fmin, fmax = read_fan(self.applesmc_dir, self.mbpfan_conf)
        cpu_pct = self.cpu_tracker.sample()
        mhz, mmin, mmax = read_cpu_freqs(self.cpu_root)
        mem = read_meminfo(self.meminfo_path)
        up = read_uptime(self.uptime_path)

        raw: dict[str, Any] = {
            "t": pkg_temp,
            "tc": core_temps if core_temps else None,
            "tg": tg,
            "ta": ta,
            "f": fan_rpm,
            "fmin": fmin,
            "fmax": fmax,
            "cpu": cpu_pct,
            "mhz": mhz,
            "mmin": mmin,
            "mmax": mmax,
            "mu": mem["mu"],
            "mt": mem["mt"],
            "mp": mem["mp"],
            "su": mem["su"],
            "st": mem["st"],
            "up": up,
        }
        return {k: v for k, v in raw.items() if v is not None}


_DEFAULT_COLLECTOR: MetricsCollector | None = None


def collect_metrics(prime_wait: float = 0.0) -> dict[str, Any]:
    """Convenience function returning one metrics sample dict."""
    global _DEFAULT_COLLECTOR
    if _DEFAULT_COLLECTOR is None:
        _DEFAULT_COLLECTOR = MetricsCollector()
        if prime_wait > 0:
            time.sleep(prime_wait)
    return _DEFAULT_COLLECTOR.collect()


def encode_ndjson(payload: dict[str, Any]) -> str:
    """Serialize a telemetry dict as compact NDJSON terminated with newline."""
    return json.dumps(payload, separators=(",", ":")) + "\n"


def find_serial_port(explicit_port: str | None = None) -> str | None:
    """Auto-detect ESP32-S3 USB serial device path."""
    if explicit_port:
        return explicit_port
    patterns = (
        "/dev/serial/by-id/usb-Espressif_*",
        "/dev/ttyACM*",
        "/dev/ttyUSB*",
    )
    for pattern in patterns:
        matches = sorted(glob.glob(pattern))
        if matches:
            return matches[0]
    return None


def _run_stdout_loop(collector: MetricsCollector, interval: float, stop_flag: dict[str, bool]) -> int:
    while not stop_flag["stop"]:
        start = time.monotonic()
        line = encode_ndjson(collector.collect())
        sys.stdout.write(line)
        sys.stdout.flush()
        elapsed = time.monotonic() - start
        remaining = interval - elapsed
        if remaining > 0 and not stop_flag["stop"]:
            time.sleep(remaining)
    return 0


def _run_serial_loop(
    collector: MetricsCollector,
    explicit_port: str | None,
    baud: int,
    interval: float,
    stop_flag: dict[str, bool],
) -> int:
    import serial  # type: ignore[import-untyped]
    from serial import SerialException  # type: ignore[import-untyped]

    ser: serial.Serial | None = None
    backoff = 1.0

    try:
        while not stop_flag["stop"]:
            if ser is None:
                port = find_serial_port(explicit_port)
                if not port:
                    LOG.warning("No serial device found; retrying in %.1fs", backoff)
                    time.sleep(backoff)
                    backoff = min(backoff * 2.0, MAX_RECONNECT_BACKOFF)
                    continue
                try:
                    ser = serial.Serial(port=port, baudrate=baud, timeout=1, write_timeout=2)
                    LOG.info("Connected to %s at %d baud", port, baud)
                    backoff = 1.0
                except (SerialException, OSError) as exc:
                    LOG.warning("Failed to open %s: %s (retry in %.1fs)", port, exc, backoff)
                    ser = None
                    time.sleep(backoff)
                    backoff = min(backoff * 2.0, MAX_RECONNECT_BACKOFF)
                    continue

            start = time.monotonic()
            payload = collector.collect()
            line = encode_ndjson(payload)
            LOG.debug("TX: %s", line.rstrip("\n"))

            try:
                ser.write(line.encode("utf-8"))
                ser.flush()
            except (SerialException, OSError) as exc:
                LOG.warning("Serial write failed (%s); reconnecting in %.1fs", exc, backoff)
                try:
                    ser.close()
                except (SerialException, OSError):
                    pass
                ser = None
                time.sleep(backoff)
                backoff = min(backoff * 2.0, MAX_RECONNECT_BACKOFF)
                continue

            elapsed = time.monotonic() - start
            remaining = interval - elapsed
            if remaining > 0 and not stop_flag["stop"]:
                time.sleep(remaining)
    finally:
        if ser is not None:
            try:
                ser.close()
            except (SerialException, OSError):
                pass
    return 0


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Send MacPro6,1 telemetry as NDJSON to an ESP32-S3 USB serial display."
    )
    parser.add_argument("--port", help="Serial device path (default: auto-detect Espressif USB)")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help=f"Baud rate (default: {DEFAULT_BAUD})")
    parser.add_argument(
        "--interval",
        type=float,
        default=DEFAULT_INTERVAL,
        help=f"Sampling interval in seconds (default: {DEFAULT_INTERVAL})",
    )
    parser.add_argument("--once", action="store_true", help="Print a single JSON sample and exit")
    parser.add_argument("--stdout", action="store_true", help="Loop printing JSON to stdout without serial")
    parser.add_argument("--verbose", action="store_true", help="Enable debug logging")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_arg_parser().parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(message)s",
        stream=sys.stderr,
    )

    if args.interval <= 0:
        LOG.error("--interval must be > 0")
        return 2

    if args.once:
        payload = collect_metrics(prime_wait=0.1)
        sys.stdout.write(encode_ndjson(payload))
        sys.stdout.flush()
        return 0

    stop_flag = {"stop": False}

    def _handle_signal(signum: int, _frame: Any) -> None:
        LOG.info("Received signal %d, exiting", signum)
        stop_flag["stop"] = True

    signal.signal(signal.SIGINT, _handle_signal)
    signal.signal(signal.SIGTERM, _handle_signal)

    collector = MetricsCollector()
    if args.stdout:
        return _run_stdout_loop(collector, args.interval, stop_flag)
    return _run_serial_loop(collector, args.port, args.baud, args.interval, stop_flag)


if __name__ == "__main__":
    raise SystemExit(main())
