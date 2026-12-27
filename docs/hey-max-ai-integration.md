# Hey Max AI Integration Track

This branch is the isolated AI integration line. The known-good foundation remains on
`hey-max-foundation`; do not merge or rewrite it until the integrated firmware passes
build and runtime checks.

## Hardware contract

- INMP441: DOUT/SD GPIO11, BCLK GPIO12, WS GPIO13; L/R tied to GND.
- MAX98357A: BCLK GPIO3, LRC GPIO4, DIN GPIO2.
- Status LED GPIO8.
- Synchronized breathing LEDs GPIO6 and GPIO7.
- ESP32-S3, 4 MB flash. PSRAM is configured as Octal in the current foundation;
  confirm the exact module's OPI capability before hardware flashing.

## Build #54 feature-parity checklist

The Build #54 source has been inspected and is the behavior reference. The following
features are in scope for the final Hey Max firmware:

- First-boot Wi-Fi access point and captive setup page; save hotspot credentials in NVS.
- Setup page accepts the user's Gemini API key; key stays on-device and must not be
  hard-coded, printed in logs, or included in artifacts.
- Automatic reconnection to the saved hotspot and internet-reachability checking.
- GPIO8 internet/status indication.
- GPIO6 and GPIO7 synchronized smooth breathing, approximately six seconds per cycle.
- Camaro startup PCM and Max intro PCM, each played once in the intended sequence.
- INMP441 capture and MAX98357A playback on the specified pins.
- Local offline "Hey Max" wake-word detection, followed by speech capture and Gemini.
- Text interaction first; natural Indian Hinglish response style and male speech
  output are target behaviors.
- Final delivery is one combined 4 MB flash image, not separate component BINs.

Music playback is explicitly excluded.

The current board implementation already defines the correct I2S pin mapping and the
two synchronized LED breathing channels. The Build #135 branch-validation workflow
compiled successfully and produced a combined 4 MB artifact. That artifact is a
foundation validation image only; it is not the completed Build #54 feature set.

## Verified inputs recovered

The previous training workflow artifact contains:
- INT8 TFLite model: 48,128 bytes.
- Input tensor: [1, 49, 10, 1], int8.
- Training sample rate: 44,100 Hz; one-second windows.
- MFCC metadata: 40 mel bands, 10 coefficients, 1024 FFT, 882-sample hop.
- Suggested score threshold: 0.5.
- Positive training and validation clips are synthetic TTS; no real user recordings
  were supplied.

The Build #54 experimental source contains a TFLite Micro loader, a C++ MFCC routine,
and Gemini request code. However, its own startup log says MFCC/live wake detection is
not yet integrated. Its legacy Gemini model identifier also requires verification
against currently supported Google models before reuse. The standalone prototype is
therefore a source reference, not a completed working assistant.

## Model delivery milestone (2026-12-27)

The trained INT8 model is now published as a versioned public release:
- Release: https://github.com/raovishal143-byte/Hey_Max/releases/tag/hey-max-wakeword-v1
- Asset: `model_int8.tflite` (48,128 bytes)
- SHA-256: `59b2a42cb318cd2638de614f42395734711a763269db6367f97c240d73b857b4`

The builder downloads this exact asset, verifies its SHA-256 and byte size, and places it in the Hey Max board directory. The main component CMake configuration embeds it into the application image for the Hey Max board. This is a model-delivery/linking milestone only: it does not mean that the TFLite interpreter is invoked or that live microphone wake-word detection works. The current firmware build must pass before even the binary-embedding step is considered compile-verified.

## Integration work still required

1. Reproduce the training pipeline exactly in firmware. Verify windowing, STFT
   magnitude/power convention, mel filter normalization, log transform, DCT,
   CMVN, clipping, peak normalization, and int8 quantization against reference
   vectors before connecting the model to live microphone audio.
2. Add a dedicated custom TFLite Micro wake detector to the audio-engine input
   path. The current XiaoZhi custom-wake-word path is ESP-SR MultiNet and does not
   load this INT8 model.
3. Resample the board's 16 kHz microphone stream to the model's 44.1 kHz input
   format, accumulate one-second windows, and implement a threshold/debounce
   policy without blocking audio capture.
4. Validate TFLite Micro dependency and operator resolver under ESP-IDF 6.0.2,
   including tensor-arena placement and internal RAM headroom.
5. Integrate Gemini HTTPS requests and robust response parsing using a currently
   supported model. Store the API key in device NVS only; do not expose it in source,
   logs, or build artifacts.
6. Add a reliable speech output path and select a supported male voice. Confirm
   whether the chosen Gemini API/model supports the required response modality;
   do not assume text-only generation will speak.
7. Restore Camaro startup/intro PCM assets and sequence without disrupting
   microphone initialization or the audio service.
8. Restore Wi-Fi captive provisioning and saved-credential reconnect behavior
   without regressing XiaoZhi network management.
9. Build the combined image and validate partition offsets, image size, checksums,
   model presence, and firmware strings. Hardware runtime tests remain mandatory.

## Acceptance gates

- Model frontend matches training reference vectors.
- Wake phrase works locally with multiple real speakers and normal background noise.
- No wake trigger on representative near-miss phrases.
- Gemini request succeeds with a key entered through the device setup flow.
- Assistant response is audible through MAX98357A; male voice and Hinglish behavior
  are checked on-device.
- Wi-Fi setup/reconnect, internet indicator, startup/intro audio, and LED behavior
  are checked on-device.
- One combined 4 MB BIN is generated and checksum-verified.

A successful compile alone does not pass the runtime acceptance gates.
