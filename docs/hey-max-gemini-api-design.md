# Hey Max Gemini API implementation notes

Updated against Google's current Gemini API model documentation (checked 2026-12-27).

## Text conversation

- Use `gemini-3.5-flash-lite` as the initial low-latency text model.
- Endpoint family: Gemini Developer API `generateContent`.
- Send the API key in the `x-goog-api-key` header; never put it in the URL or logs.
- Keep conversation history bounded on-device and trim old turns to control memory and token use.
- Set a concise system instruction for natural Indian Hinglish; do not force every response into Hindi if the user speaks English.
- Parse response JSON defensively and cap response buffers. Treat HTTP 401/403 as key/project/eligibility errors, 429 as quota, and 5xx as transient service errors.

## Speech output

- Candidate model: `gemini-3.8-flash-lite-tts` using `generateContent`.
- Male voice candidate: `Achird` (Google describes it as friendly and male); `Algieba` is a smooth male alternative.
- Request audio output, then decode the returned audio payload and convert/resample to the MAX98357A playback format.
- Confirm the exact model availability and free-tier quota on the user's Google AI Studio project before treating it as guaranteed free. Free-tier quotas and account eligibility can vary.
- TTS is a separate model call; a text-only response from `gemini-3.5-flash-lite` does not itself produce spoken audio.

## Device security and reliability

- API key is entered through the local Hey Max setup page and stored in NVS only.
- Do not hard-code, log, print, upload, or include the key in firmware artifacts.
- Use HTTPS certificate validation; do not disable TLS verification.
- Bound request, response, and audio buffers; handle timeouts and Wi-Fi loss without blocking microphone capture.
- Never silently switch to a paid model or paid cloud service.

## Current implementation state

This document records the model selection and integration contract. It is not evidence that the Gemini client or TTS playback has already been integrated. Runtime tests with the user's own API key are still required.
