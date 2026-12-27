# Hey Max Gemini API implementation notes

Updated against Google's Gemini Developer API documentation on 2026-12-27.

## API contract

Use the Gemini Developer API with the user's AI Studio API key. Send the key in
the `x-goog-api-key` HTTP header. Never put it in a URL, source file, build
log, diagnostic output, or firmware artifact.

Google's current documentation identifies the Interactions API as the default
interface for new integrations. Use the REST endpoint:

`POST https://generativelanguage.googleapis.com/v1beta/interactions`

The legacy `generateContent` API remains available, but new device code should
prefer Interactions where the required input/output modality is supported.

## Speech understanding

- Use `POST https://generativelanguage.googleapis.com/v1beta/models/gemini-3.8-flash:generateContent`.
- Send the 16 kHz mono PCM clip as base64 `inlineData` with MIME type
  `audio/pcm;rate=16000`, alongside a concise text instruction. This is the
  documented multimodal `generateContent` request shape.
- Keep the prompt concise and bounded. Max should understand English and natural
  Indian Hinglish, and reply in one or two concise sentences unless the user
  asks for detail.
- Cap capture at 20 seconds and stop after approximately 1.2 seconds of
  sustained silence. Keep the PCM buffer in PSRAM; avoid a second full-size
  base64 copy where possible, and stream the JSON request body if supported by
  the ESP HTTP client.
- Keep conversation history short and bounded in PSRAM/heap.
- Treat HTTP 401/403 as authentication or project-eligibility errors, 429 as
  quota/rate limiting, and 5xx/timeouts as transient errors. Do not silently
  switch to a paid service or another provider.

## Speech output (TTS)

Use Gemini 3.8 Flash-Lite TTS as the low-latency/cost-conscious candidate:

- Model: `gemini-3.8-flash-lite-tts`
- Endpoint: `POST https://generativelanguage.googleapis.com/v1beta/interactions`
- API version: `v1beta` (Gemini TTS is not available through the v1 endpoint).
- Request `response_format` as audio with `mime_type: audio/l16` and
  `sample_rate: 24000` to receive headerless 24 kHz, mono, signed 16-bit
  little-endian PCM suitable for the MAX98357A output path.
- Request a single prebuilt male voice. Initial candidate: `Achird`; verify
  voice availability and perceived output during device testing.
- The TTS request is text-only input and audio-only output. Do not send the
  microphone recording to the TTS model.
- Decode the base64 audio response incrementally or into a strictly bounded
  buffer; never allocate based on an untrusted, unlimited response size.

The TTS REST body follows the documented structure:
`model`, `input[].type=user_input`, `input[].content[].type=text`,
`input[].content[].annotations[].type=speech_metadata`,
`response_format={type:audio,mime_type:audio/l16,sample_rate:24000}`, and
`generation_config.speech_config=[{voice:Achird}]`.

## Device security and reliability

- API key is entered through the local Hey Max setup page and stored in NVS
  only. Do not hard-code, log, print, upload, or include the key in artifacts.
- The setup page must use POST over the local provisioning AP and must never
  echo the submitted key back to the browser or logs.
- Use HTTPS certificate validation with the ESP certificate bundle; do not
  disable TLS verification.
- Bound microphone capture, JSON request, response and PCM buffers. Enforce
  request timeouts and keep network work out of the real-time microphone task.
- Avoid logging response bodies because they can contain user content.
- Never silently switch to a paid model or paid cloud service. Free-tier
  eligibility and quotas depend on the user's Google AI Studio project and
  must be verified with the user's own key during device testing.

## Current implementation state

This document records the corrected API contract, not proof that the Gemini
client, audio-input path, or TTS playback has been integrated. Runtime tests
with the user's own API key are still required.
