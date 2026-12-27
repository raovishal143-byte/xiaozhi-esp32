# Hey Max — ESP32-S3 Mini board

Custom XiaoZhi/JARVIS-derived board definition for the Hey Max hardware.

## I2S wiring

- INMP441 SD/DOUT: GPIO11
- INMP441 SCK/BCLK: GPIO12
- INMP441 WS: GPIO13
- INMP441 L/R: GND (left channel)
- MAX98357A BCLK: GPIO3
- MAX98357A LRC/WS: GPIO4
- MAX98357A DIN: GPIO2

## LEDs

- GPIO8: status indicator, controlled by assistant device state.
- GPIO6 and GPIO7: synchronized 6-second breathing animation.

GPIO2 is reserved for MAX98357A DIN and must not be used for an external LED.

The board configuration currently targets 4MB flash and Quad PSRAM. Confirm the exact module's flash and PSRAM configuration before flashing; the custom wake-word path may require external PSRAM.
