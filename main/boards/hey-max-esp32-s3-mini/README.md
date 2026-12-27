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

- GPIO8: internet reachability indicator (HTTPS check against Google's 204 endpoint).
- GPIO6 and GPIO7: synchronized 6-second smoothstep breathing animation with Build #54's perceptual gamma curve (approximately 2%-100% brightness).

GPIO2 is reserved for MAX98357A DIN and must not be used for an external LED.

## Boot sounds and voice assistant

The builder downloads the Camaro startup and Max intro MP3 files from the
Hey_Max project and converts them to 24 kHz mono signed-16 PCM. Both sounds are
embedded in the firmware and played sequentially at boot.

The offline Hey Max wake-word detector runs locally. When a Google Gemini API
key is configured, the wake word starts local microphone capture (maximum
20 seconds, approximately 1.2 seconds of silence after speech), sends the
recording to Gemini over HTTPS, and plays the generated 24 kHz TTS response
through the MAX98357A.

## First-time setup

1. Power the board with no saved Wi-Fi network; it starts the HeyMax setup AP.
2. Open the captive portal at `http://192.168.4.1`.
3. In the Advanced tab, enter the Google AI Studio API key under **Hey Max AI**.
4. Configure Wi-Fi and save. The API key is stored in local NVS and is never
   included in the firmware source or build artifact.

Music playback is intentionally not included.

## Memory configuration

The build is pinned to 4MB flash and Octal (OPI) PSRAM at 80MHz to match the resolved ESP-IDF configuration used by the successful foundation build. Confirm the exact module marking before flashing: ESP32-S3 modules vary in flash/PSRAM size and interface. The current partition layout reserves 3MB for the factory app and 1MB for generated assets.
