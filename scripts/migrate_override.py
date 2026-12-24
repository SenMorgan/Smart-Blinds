"""Converts the 1.x platformio_override.ini to the 2.0 layout, once.

    python scripts/migrate_override.py [--cover-id ID] [--id-prefix PREFIX] [--kit-folder PATH]

The file holds credentials, so this script never prints a value: only names and True/False.
The original is copied to .rollback/ first. What it does:
  --auth of [env:d1_mini-OTA]  -> [override] ota_password (the same value: 1.x checks an upload
                                  against the password it has stored, so a rollback needs it)
  the commented "New broker login for this device" pair -> the active MQTT_PASSWORD
WiFi and the broker address were typed into the 1.x access point and are not in the file: they are
left empty, and the build stops with the name of the setting until the owner fills them in.
"""

import argparse
import re
import shutil
import sys
from pathlib import Path

SLUG = "smart-blinds"
MARKER = "New broker login for this device"
UNSAFE = re.compile(r"""[\s'"$%\\;#]""")          # does not survive PlatformIO, a shell and C


class Refused(Exception):
    """The file cannot be converted safely. Carries names only."""


def convert(text, cover_id=None, id_prefix=None, kit_folder=None):
    if re.search(r"^\[override\]", text, re.M):
        raise Refused("the file has the 2.0 layout already")
    auth = re.search(r"^\s*--auth[=](\S+)\s*$", text, re.M)
    login = re.search(rf"^;.*{MARKER}.*\n;\s*user:\s*(\S+)\s*\n;\s*password:\s*(\S+)\s*$", text, re.M)
    if not auth:
        raise Refused("no --auth value")
    if not login:
        raise Refused(f"no commented block '{MARKER}' with 'user:' and 'password:'")
    if login.group(1) != SLUG:
        raise Refused(f"the user of the new broker login is not {SLUG}")
    for name, value in (("--auth", auth.group(1)), ("password", login.group(2))):
        if UNSAFE.search(value):
            raise Refused(f"{name} has a character that cannot be carried over")
    lines = ["[override]",
             f"ota_password = {auth.group(1)}",
             f"ota_host = {SLUG}.local",
             "build_flags =",
             "    '-DWIFI_SSID=\"\"'",
             "    '-DWIFI_PASSWORD=\"\"'",
             "    '-DMQTT_HOST=\"\"'",
             "    -DMQTT_PORT=1883",
             f"    '-DMQTT_PASSWORD=\"{login.group(2)}\"'"]
    if cover_id:
        lines.append(f"    '-DLEGACY_OID_COVER=\"{cover_id}\"'")
    if id_prefix:
        lines.append(f"    '-DLEGACY_OID_PREFIX=\"{id_prefix}\"'")
    if kit_folder:
        lines += ["", "; Until the kit tag is on GitHub", "[kit]", f"lib = symlink://{kit_folder}"]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cover-id")
    parser.add_argument("--id-prefix")
    parser.add_argument("--kit-folder")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    path = root / "platformio_override.ini"
    backup = root / ".rollback" / "platformio_override.1.x.ini"
    text = path.read_text(encoding="utf-8")
    try:
        converted = convert(text, args.cover_id, args.id_prefix, args.kit_folder)
    except Refused as reason:
        sys.exit(f"refused, nothing changed: {reason}")
    backup.parent.mkdir(exist_ok=True)
    if not backup.exists():
        shutil.copyfile(path, backup)
    path.write_text(converted, encoding="utf-8", newline="\n")
    print("converted; still empty: WIFI_SSID, WIFI_PASSWORD, MQTT_HOST")


if __name__ == "__main__":
    main()
