"""The unknown position: an empty position and the state "None" must give "unknown", not an old state.

Home Assistant accepts "None" on the state topic but not on the position topic."""

import logging

COVER = "cover.smart_blinds_cover"
STATE = "smart-blinds/cover/state"
POSITION = "smart-blinds/cover/position"


async def _announce(device):
    await device.discover()
    await device.publish("smart-blinds/availability", "online", retain=True)


async def _cover(device, position, state):
    await device.publish(POSITION, position)
    await device.publish(STATE, state)


def _complaints(caplog):
    return [r.getMessage() for r in caplog.records if r.levelno >= logging.WARNING and "mqtt" in r.name]


async def test_position_then_stopped(ha_device):
    await _announce(ha_device)
    await _cover(ha_device, "50", "stopped")
    assert ha_device.state(COVER) == "open"
    assert ha_device.attributes(COVER)["current_position"] == 50
    await _cover(ha_device, "0", "stopped")
    assert ha_device.state(COVER) == "closed"


async def test_unknown_from_the_start(ha_device, caplog):
    await _announce(ha_device)
    await _cover(ha_device, "", "None")
    assert ha_device.state(COVER) == "unknown"
    assert ha_device.attributes(COVER).get("current_position") is None
    assert not _complaints(caplog)


async def test_known_becomes_unknown_and_known_again(ha_device, caplog):
    await _announce(ha_device)
    for position, known in (("50", "open"), ("0", "closed"), ("100", "open")):
        await _cover(ha_device, position, "stopped")
        assert ha_device.state(COVER) == known
        await _cover(ha_device, "", "None")
        assert ha_device.state(COVER) == "unknown"
    assert not _complaints(caplog)


async def test_commands_reach_the_device_while_unknown(ha_device):
    """The correction buttons are needed then; the firmware refuses the cover commands itself."""
    await _announce(ha_device)
    await _cover(ha_device, "", "None")
    await ha_device.publish(STATE, "closing")
    assert ha_device.state(COVER) == "closing"
    await ha_device.publish(STATE, "None")
    assert ha_device.state(COVER) == "unknown"
    await ha_device.call("button.press", "button.smart_blinds_set_closed")
    assert ha_device.published("smart-blinds/set_closed/set") == [("PRESS", 0, False)]
