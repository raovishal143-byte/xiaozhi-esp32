#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace HeyMaxGemini {

// API keys are stored only in the local NVS namespace "heymax".
// These functions never log or return the key to diagnostics.
bool SetApiKey(const std::string& key);
bool HasApiKey();

// Sends bounded 16 kHz mono signed-16 PCM to Gemini and returns a short
// natural Indian-English/Hinglish answer. Audio remains in RAM only.
bool AskFromPcm(const std::vector<int16_t>& pcm_16k, std::string& answer,
                std::string& error);

// Converts the answer to 24 kHz mono signed-16 PCM using Gemini TTS.
// Puck is the selected upbeat male-presenting prebuilt voice.
bool SynthesizeSpeech(const std::string& text, std::vector<int16_t>& pcm_24k,
                      std::string& error);

}  // namespace HeyMaxGemini
