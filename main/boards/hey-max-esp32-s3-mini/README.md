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
- GPIO6 and GPIO7: synchronized 6-second smoothstep breathing animation with Build #54's perceptual gamma curve (approximately 2%-100% brightness).

GPIO2 is reserved for MAX98357A DIN and must not be used for an external LED.

## Memory configuration

The build is pinned to 4MB flash and Octal (OPI) PSRAM at 80MHz to match the resolved ESP-IDF configuration used by the successful foundation build. Confirm the exact module marking before flashing: ESP32-S3 modules vary in flash/PSRAM size and interface. The current partition layout reserves 3MB for the factory app and 1MB for generated assets.
