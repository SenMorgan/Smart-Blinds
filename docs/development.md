# Development

    pio test -e native                    # logic and whole-device scenarios, needs gcc
    pio run -e d1_mini

`lib/` holds everything that decides, without Arduino code; `src/` is the hardware. See [CLAUDE.md](../CLAUDE.md).

## Hardware checklist after a new firmware
1. *Correct zero up* moves the blind up by about 1 %, *down* moves it down.
2. Open and close five times: smooth, and the closed position has not crept.
3. `STOP` from Home Assistant and from either wall button; a further press starts again.
4. `250` and `abc` on the position topic, `open` on the command topic: nothing moves.
5. A retained `OPEN`, then a broker restart: nothing moves, the retained message is gone.
6. Power cut during a movement: `unknown`, `OPEN` does nothing, the reference procedure repairs it.
7. Power cut at rest: position and numbers unchanged.
8. Reset button during a movement: the motor lets go, the cover is `unknown`, the reference repairs it.
9. Broker off for 10 minutes, then WiFi off for 5: the wall buttons work, clean recovery.
10. Many messages to `smart-blinds/x/set` during a movement: the sound stays even. The serial log shows the
    longest pause of the program while moving.
11. Restart Home Assistant: all entities come back.
12. Update with the same version; with a wrong password (refused, nothing moves); started during a
    movement (waits or times out).
13. 24 hours: no unexplained reconnects.
