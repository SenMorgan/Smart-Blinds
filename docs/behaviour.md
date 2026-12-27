# Behaviour

- **No movement starts by itself**: not after a power cut, a restart, a reconnect or a failed update.
  Retained commands are deleted at every connect, and for 3 s after it only `STOP` is obeyed.
- Wall buttons: a press of 0.1 s starts a movement; while the blind moves, a press of either button always
  stops it, also a short tap (from about 30 ms) and while the other one is held or stuck. Two buttons at
  once start nothing. To turn round, press once to stop and once more to go. If the *other* button is held for 0.1 s
  within 1 s of a start by a button, the blind turns round by itself; a shorter tap only stops it.
  A switch with two positions and no middle works too: a flip starts the blind, the next one stops it. A flip back
  within 1 s of the start turns the blind round. So if the switch already stands on the side you want, flip it away and
  back at once. The buttons and the switch work without WiFi and without the broker. A press while the
  device waits for a broker that does not answer is carried out up to 2 s later; an older one is dropped.
- A power cut at rest keeps the position. A reset or crash while the motor is on (a movement and
  the 2 s after it) makes it unknown: the motor may have slipped. A movement is never continued.
- If the program hangs during a movement, the motor starts to slow down after a quarter of a second and stops.
- The motor is held for 2 s after a movement, then switched off.
- Updates wait until the blind stands still and the motor is off.
- After three crashes in a row, each within a minute, the device starts in safe mode for 10 minutes: only
  WiFi and updates, the LED blinks fast, buttons and motor are off.
