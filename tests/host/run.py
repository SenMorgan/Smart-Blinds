"""Build and run host tests of the firmware. Needs g++ in PATH and libraries downloaded
by PlatformIO (pio pkg install -e d1_mini). Usage: python tests/host/run.py"""
import json
import pathlib
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STEPPER = ROOT / ".pio/libdeps/d1_mini/AccelStepper/src"

# unique_id and entity id of every entity must never change: Home Assistant would create
# duplicates and lose the history
ENTITIES = {
    "cover": ("cover", "bedroom_cover", "cover.bedroom"),
    "correct_up": ("button", "smart_blinds_correct_up", "button.bedroom_blinds_correct_up"),
    "correct_down": ("button", "smart_blinds_correct_down", "button.bedroom_blinds_correct_down"),
    "correct_step": ("number", "smart_blinds_correct_step", "number.bedroom_blinds_correct_step"),
    "uptime": ("sensor", "smart_blinds_uptime", "sensor.bedroom_blinds_uptime"),
    "rssi": ("sensor", "smart_blinds_rssi", "sensor.bedroom_blinds_rssi"),
}
TOPICS = {
    "cover": {"cmd_t": "blinds/set", "set_pos_t": "blinds/set_position", "pos_t": "blinds/position", "stat_t": "blinds/state"},
    "correct_up": {"cmd_t": "blinds/set"},
    "correct_down": {"cmd_t": "blinds/set"},
    "correct_step": {"cmd_t": "blinds/correct_step/set", "stat_t": "blinds/correct_step"},
    "uptime": {"stat_t": "blinds/uptime"},
    "rssi": {"stat_t": "blinds/rssi"},
}


def check_discovery(text):
    """Returns a list of problems in the published discovery payload"""
    try:
        config = json.loads(text)
    except ValueError as error:
        return [f"invalid JSON: {error}"]
    components = config["cmps"]
    entities = {key: (c["p"], c["uniq_id"], c["default_entity_id"]) for key, c in components.items()}
    topics = {key: {k: v for k, v in c.items() if k.endswith("_t")} for key, c in components.items()}
    problems = []
    if config["dev"]["ids"] != ["smart_blinds"]:
        problems.append("device id changed")
    if config["avty_t"] != "blinds/availability":
        problems.append("wrong availability topic")
    if entities != ENTITIES:
        problems.append(f"entities changed: {entities}")
    if topics != TOPICS:
        problems.append(f"wrong topics: {topics}")
    return problems


with tempfile.TemporaryDirectory() as tmp:
    exe = pathlib.Path(tmp) / "test_firmware.exe"
    includes = [HERE / "stub", STEPPER, ROOT / "lib/defs", ROOT / "lib/ha_discovery"]
    subprocess.run(["g++", "-std=gnu++17", "-O2", "-w", "-static", "-DARDUINO=10805",
                    *[f"-I{path}" for path in includes],
                    str(HERE / "test_firmware.cpp"), str(STEPPER / "AccelStepper.cpp"),
                    "-o", str(exe)], check=True)
    count = int(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout)

    def run(index):
        return subprocess.run([str(exe), str(index)], capture_output=True, text=True, timeout=60)

    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(run, range(count)))
    problems = check_discovery(run("discovery").stdout)

for result in results:
    print(result.stdout, end="")
    if result.returncode not in (0, 1):
        print(f"  FAIL crashed with code {result.returncode}")
print("discovery payload")
for problem in problems:
    print("  FAIL", problem)
if not problems:
    print("  ok   valid JSON, ids and topics")
failed = sum(result.returncode != 0 for result in results) + bool(problems)
count += 1
print(f"\n{count - failed} of {count} scenarios passed")
sys.exit(failed != 0)
