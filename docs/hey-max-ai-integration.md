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

## User-approved behavior

- Wake phrase: "Hey Max", detected locally on-device.
- Gemini API using the user's own free-tier API key; never hard-code the key in
  source or publish it in a firmware artifact.
- Text interaction first; natural Indian Hinglish response style and male speech
  output are target behaviors.
- No music playback feature.
- Camaro startup sound and intro sequence should be restored after AI integration.
- Final delivery must be one combined 4 MB flash image, not separate component BINs.

## Verified inputs recovered

The previous training workflow artifact contains:
- INT8 TFLite model: 48,128 bytes.
- Input tensor: [1, 49, 10, 1], int8.
- Training sample rate: 44,100 Hz; one-second windows.
- MFCC metadata: 40 mel bands, 10 coefficients, 1024 FFT, 882-sample hop.
- Suggested score threshold: 0.5.
- Positive training and validation clips are synthetic TTS; no real user recordings
  were supplied.

The previous standalone prototype has a TFLite Micro loader and an MFCC routine,
but its startup log explicitly says MFCC frontend integration is still the next
step. Therefore the existence of the model and loader is not proof that wake-word
detection works. Do not reuse that prototype as a completed detector.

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
5. Integrate Gemini HTTPS requests and robust response parsing. Store the API key
   in device NVS only; do not expose it in source, logs, or build artifacts.
6. Add a reliable speech output path and select a supported male voice. Confirm
   whether the chosen Gemini API/model supports the required response modality;
   do not assume text-only generation will speak.
7. Restore Camaro startup/intro PCM assets and sequence without disrupting
   microphone initialization or the audio service.
8. Build the combined image and validate partition offsets, image size, checksums,
   model presence, and firmware strings. Hardware runtime tests remain mandatory.

## Acceptance gates

- Model frontend matches training reference vectors.
- Wake phrase works locally with multiple real speakers and normal background noise.
- No wake trigger on representative near-miss phrases.
- Gemini request succeeds with a key entered through the device setup flow.
- Assistant response is audible through MAX98357A; male voice and Hinglish behavior
  are checked on-device.
- Startup/intro audio and LED behavior are checked on-device.
- One combined 4 MB BIN is generated and checksum-verified.

A successful compile alone does not pass the runtime acceptance gates.
