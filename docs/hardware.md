# Hardware

Wemos D1 mini (ESP8266, 4 MB) and a stepper driver with STEP, DIR and ENABLE (A4988 in the drawing).

![Breadboard wiring](images/breadboard.png)

| Signal | Pin | Level |
|---|---|---|
| STEP | D1, GPIO5 | rising edge = one step |
| DIR | D2, GPIO4 | HIGH = opening |
| ENABLE | D3, GPIO0 | LOW = motor on; the board pulls it up, so the motor is off during a reset |
| LED | D4, GPIO2 | LOW = on |
| Button up / down | D6, GPIO12 / D7, GPIO13 | HIGH = pressed; needs an external pull-down |

There is **no end stop and no position sensor**. The position is a count of motor steps from a point
that you confirm by eye.
