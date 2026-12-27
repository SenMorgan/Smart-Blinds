# Troubleshooting

- **Unreachable:** disconnect the motor supply, connect USB, `pio run -e d1_mini -t upload`. Settings and position survive.
- **`storage_status` is `defaults`:** enter the four numbers again, then do the reference.
- **`storage_status` is `error`:** the flash could not be written. The device refuses to move, since a
  power cut would leave a wrong position; look at the serial log (115200 baud).
- Serial log: `pio device monitor`, with the motor supply disconnected.
