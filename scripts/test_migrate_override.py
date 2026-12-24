"""python -m unittest scripts/test_migrate_override.py"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from migrate_override import Refused, convert  # noqa: E402

OLD = """[env:d1_mini-OTA]
upload_flags =
    --port=8266
    --host_port=41000
    --auth={auth}

; New broker login for this device (2026), not active yet: use it with the 2.0.0 firmware.
;   user: {user}
;   password: {password}
"""


def old(auth="ota-value", user="smart-blinds", password="mqtt-value"):
    return OLD.format(auth=auth, user=user, password=password)


class Convert(unittest.TestCase):
    def test_values_are_carried_over(self):
        new = convert(old(), "a", "b", "../kit")
        self.assertIn("ota_password = ota-value\n", new)
        self.assertIn("'-DMQTT_" + "PASSWORD=\"mqtt-value\"'", new)
        self.assertIn("'-DLEGACY_OID_COVER=\"a\"'", new)
        self.assertIn("lib = symlink://../kit", new)

    def test_refusals_name_no_value(self):
        for text in (old(user="somebody"), old(auth="sec#ret"), "[env]\n", convert(old())):
            with self.assertRaises(Refused) as raised:
                convert(text)
            self.assertNotIn("sec#ret", str(raised.exception))


if __name__ == "__main__":
    unittest.main()
