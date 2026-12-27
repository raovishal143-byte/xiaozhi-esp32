#include "hey_max_gemini.h"

#include "settings.h"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <mbedtls/base64.h>
#include <cJSON.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace HeyMaxGemini {
namespace {
constexpr char kTag[] = "HeyMaxGemini";
constexpr char kNvsNamespace[] = "heymax";
constexpr char kNvsKey[] = "gemini_key";
constexpr size_t kMaxPcmInputBytes = 20U * 16000U * sizeof(int16_t);
constexpr size_t kMaxTextResponseBytes = 32U * 1024U;
constexpr size_t kMaxTtsResponseBytes = 768U * 1024U;
constexpr char kGenerateUrl[] =
    "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.8-flash:generateContent";
constexpr char kTtsUrl[] =
    "https://generativelanguage.googleapis.com/v1beta/interactions";

struct HttpResponse {
    std::string body;
    size_t limit = 0;
    bool overflow = false;
};

esp_err_t OnHttpEvent(esp_http_client_event_t* event) {
    if (event == nullptr || event->user_data == nullptr) {
        return ESP_OK;
    }
    auto* response = static_cast<HttpResponse*>(event->user_data);
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data && event->data_len > 0) {
        const size_t length = static_cast<size_t>(event->data_len);
        if (length > response->limit -
                         std::min(response->body.size(), response->limit)) {
            response->overflow = true;
            return ESP_FAIL;
        }
        response->body.append(static_cast<const char*>(event->data), length);
    }
    return ESP_OK;
}

std::string ReadApiKey() {
    Settings settings(kNvsNamespace);
    return settings.GetString(kNvsKey);
}

bool HttpPost(const char* url, const std::string& api_key,
              const std::string& body, size_t response_limit,
              std::string& response, std::string& error) {
    if (api_key.empty()) {
        error = "Gemini API key is not configured";
        return false;
    }

    HttpResponse received;
    received.limit = response_limit;
    esp_http_client_config_t config = {};
    config.url = url;
    config.method = HTTP_METHOD_POST;
    config.timeout_ms = 45000;
    config.buffer_size = 4096;
    config.buffer_size_tx = 4096;
    config.event_handler = OnHttpEvent;
    config.user_data = &received;
    config.crt_bundle_attach = esp_crt_bundle_attach;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        error = "Unable to initialize secure Gemini connection";
        return false;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "x-goog-api-key", api_key.c_str());
    esp_http_client_set_post_field(client, body.data(), static_cast<int>(body.size()));

    const esp_err_t result = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (result != ESP_OK) {
        error = received.overflow ? "Gemini response exceeded the memory limit"
                                  : "Gemini network request failed";
        return false;
    }
    if (status < 200 || status >= 300) {
        // Do not include response body: it can contain user data or provider
        // diagnostics. The status code is sufficient for local troubleshooting.
        error = "Gemini returned HTTP " + std::to_string(status);
        return false;
    }
    response = std::move(received.body);
    return true;
}

bool Base64Encode(const uint8_t* input, size_t input_size, std::string& output) {
    const size_t capacity = 4 * ((input_size + 2) / 3) + 1;
    output.reserve(capacity + 1200);
    output.resize(capacity);
    size_t written = 0;
    const int rc = mbedtls_base64_encode(
        reinterpret_cast<unsigned char*>(output.data()), output.size(), &written,
        input, input_size);
    if (rc != 0) {
        output.clear();
        return false;
    }
    output.resize(written);
    return true;
}

bool Base64Decode(const std::string& input, std::vector<uint8_t>& output,
                  size_t maximum_bytes) {
    size_t required = 0;
    int rc = mbedtls_base64_decode(nullptr, 0, &required,
        reinterpret_cast<const unsigned char*>(input.data()), input.size());
    if (rc != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL && rc != 0) {
        return false;
    }
    if (required == 0 || required > maximum_bytes) {
        return false;
    }
    output.resize(required);
    size_t written = 0;
    rc = mbedtls_base64_decode(output.data(), output.size(), &written,
        reinterpret_cast<const unsigned char*>(input.data()), input.size());
    if (rc != 0) {
        output.clear();
        return false;
    }
    output.resize(written);
    return true;
}

cJSON* ParseJson(const std::string& body) {
    return cJSON_ParseWithLength(body.data(), body.size());
}
}  // namespace

bool SetApiKey(const std::string& key) {
    Settings settings(kNvsNamespace, true);
    if (key.empty()) {
        settings.EraseKey(kNvsKey);
        return true;
    }
    if (key.size() < 20 || key.size() > 255 ||
        key.find_first_of("\r\n") != std::string::npos) {
        return false;
    }
    settings.SetString(kNvsKey, key);
    return true;
}

bool HasApiKey() {
    return !ReadApiKey().empty();
}

bool AskFromPcm(const std::vector<int16_t>& pcm_16k, std::string& answer,
                std::string& error) {
    answer.clear();
    error.clear();
    const size_t pcm_bytes = pcm_16k.size() * sizeof(int16_t);
    if (pcm_bytes == 0 || pcm_bytes > kMaxPcmInputBytes) {
        error = "Microphone clip must be between 1 sample and 20 seconds";
        return false;
    }

    std::string encoded;
    if (!Base64Encode(reinterpret_cast<const uint8_t*>(pcm_16k.data()),
                      pcm_bytes, encoded)) {
        error = "Unable to encode microphone audio";
        return false;
    }

    // Gemini GenerateContent accepts inline PCM audio parts. The 20-second
    // firmware cap is intentionally much smaller than the provider limit.
    // Reuse the base64 buffer as the complete JSON body to avoid a second
    // ~850 KB allocation at the 20-second capture limit.
    encoded.insert(0,
        "{\"systemInstruction\":{\"parts\":[{\"text\":"
        "\"You are Max, a friendly concise voice assistant. Understand "
        "English and natural Indian Hinglish. Reply in natural Indian "
        "Hinglish when appropriate, in one or two short spoken sentences. "
        "Do not use markdown, lists, or emojis. Be helpful and direct.\"}]},"
        "\"contents\":[{\"role\":\"user\",\"parts\":["
        "{\"text\":\"Listen to this user recording and answer the request:\"},"
        "{\"inlineData\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"");
    encoded += "\"}}]}],\"generationConfig\":{\"temperature\":0.4,"
               "\"maxOutputTokens\":128}}";

    std::string response;
    if (!HttpPost(kGenerateUrl, ReadApiKey(), encoded, kMaxTextResponseBytes,
                  response, error)) {
        return false;
    }

    cJSON* root = ParseJson(response);
    if (root == nullptr) {
        error = "Gemini returned invalid JSON";
        return false;
    }
    cJSON* candidates = cJSON_GetObjectItemCaseSensitive(root, "candidates");
    cJSON* candidate = cJSON_IsArray(candidates) ? cJSON_GetArrayItem(candidates, 0) : nullptr;
    cJSON* content = candidate ? cJSON_GetObjectItemCaseSensitive(candidate, "content") : nullptr;
    cJSON* parts = content ? cJSON_GetObjectItemCaseSensitive(content, "parts") : nullptr;
    if (cJSON_IsArray(parts)) {
        const int count = cJSON_GetArraySize(parts);
        for (int i = 0; i < count; ++i) {
            cJSON* part = cJSON_GetArrayItem(parts, i);
            cJSON* text = part ? cJSON_GetObjectItemCaseSensitive(part, "text") : nullptr;
            if (cJSON_IsString(text) && text->valuestring) {
                if (!answer.empty()) answer += " ";
                answer += text->valuestring;
            }
        }
    }
    cJSON_Delete(root);
    if (answer.empty()) {
        error = "Gemini did not return a text answer";
        return false;
    }
    return true;
}

bool SynthesizeSpeech(const std::string& text, std::vector<int16_t>& pcm_24k,
                      std::string& error) {
    pcm_24k.clear();
    error.clear();
    if (text.empty() || text.size() > 1200) {
        error = "Speech text is empty or exceeds the safe length";
        return false;
    }

    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "model", "gemini-3.8-flash-lite-tts");
    cJSON* input = cJSON_AddArrayToObject(root, "input");
    cJSON* user_input = cJSON_CreateObject();
    cJSON_AddStringToObject(user_input, "type", "user_input");
    cJSON* content = cJSON_AddArrayToObject(user_input, "content");
    cJSON* text_item = cJSON_CreateObject();
    cJSON_AddStringToObject(text_item, "type", "text");
    cJSON_AddStringToObject(text_item, "text", text.c_str());
    cJSON* annotations = cJSON_AddArrayToObject(text_item, "annotations");
    cJSON* metadata = cJSON_CreateObject();
    cJSON_AddStringToObject(metadata, "type", "speech_metadata");
    cJSON_AddStringToObject(metadata, "style",
        "Friendly, confident, warm male voice; conversational pace; "
        "natural Indian English and Hinglish pronunciation.");
    cJSON_AddItemToArray(annotations, metadata);
    cJSON_AddItemToArray(content, text_item);
    cJSON_AddItemToArray(input, user_input);

    cJSON* response_format = cJSON_AddObjectToObject(root, "response_format");
    cJSON_AddStringToObject(response_format, "type", "audio");
    cJSON_AddStringToObject(response_format, "mime_type", "audio/l16");
    cJSON_AddNumberToObject(response_format, "sample_rate", 24000);

    cJSON* generation = cJSON_AddObjectToObject(root, "generation_config");
    cJSON* speech = cJSON_AddArrayToObject(generation, "speech_config");
    cJSON* voice = cJSON_CreateObject();
    cJSON_AddStringToObject(voice, "voice", "Puck");
    cJSON_AddItemToArray(speech, voice);

    char* serialized = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (serialized == nullptr) {
        error = "Unable to prepare Gemini speech request";
        return false;
    }
    std::string body(serialized);
    cJSON_free(serialized);

    std::string response;
    if (!HttpPost(kTtsUrl, ReadApiKey(), body, kMaxTtsResponseBytes, response, error)) {
        return false;
    }

    root = ParseJson(response);
    if (root == nullptr) {
        error = "Gemini TTS returned invalid JSON";
        return false;
    }

    // Interactions REST exposes generated audio as a data field inside the
    // final audio step. Accept the SDK convenience shape as well.
    cJSON* audio_data = nullptr;
    cJSON* output_audio = cJSON_GetObjectItemCaseSensitive(root, "output_audio");
    if (cJSON_IsObject(output_audio)) {
        audio_data = cJSON_GetObjectItemCaseSensitive(output_audio, "data");
    }
    cJSON* steps = cJSON_GetObjectItemCaseSensitive(root, "steps");
    if (audio_data == nullptr && cJSON_IsArray(steps)) {
        for (int i = cJSON_GetArraySize(steps) - 1; i >= 0 && audio_data == nullptr; --i) {
            cJSON* step = cJSON_GetArrayItem(steps, i);
            cJSON* items = step ? cJSON_GetObjectItemCaseSensitive(step, "content") : nullptr;
            if (!cJSON_IsArray(items)) continue;
            for (int j = cJSON_GetArraySize(items) - 1; j >= 0; --j) {
                cJSON* item = cJSON_GetArrayItem(items, j);
                cJSON* type = item ? cJSON_GetObjectItemCaseSensitive(item, "type") : nullptr;
                cJSON* data = item ? cJSON_GetObjectItemCaseSensitive(item, "data") : nullptr;
                if (cJSON_IsString(type) && type->valuestring &&
                    std::strcmp(type->valuestring, "audio") == 0 && cJSON_IsString(data)) {
                    audio_data = data;
                    break;
                }
            }
        }
    }

    bool decoded = false;
    if (cJSON_IsString(audio_data) && audio_data->valuestring) {
        const std::string encoded_audio(audio_data->valuestring);
        size_t decoded_size = 0;
        const int size_rc = mbedtls_base64_decode(
            nullptr, 0, &decoded_size,
            reinterpret_cast<const unsigned char*>(encoded_audio.data()),
            encoded_audio.size());
        if ((size_rc == MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL || size_rc == 0) &&
            decoded_size >= 2 && decoded_size <= kMaxTtsResponseBytes &&
            (decoded_size & 1U) == 0) {
            pcm_24k.resize(decoded_size / sizeof(int16_t));
            size_t written = 0;
            const int decode_rc = mbedtls_base64_decode(
                reinterpret_cast<unsigned char*>(pcm_24k.data()), decoded_size,
                &written,
                reinterpret_cast<const unsigned char*>(encoded_audio.data()),
                encoded_audio.size());
            decoded = decode_rc == 0 && written == decoded_size;
            if (!decoded) pcm_24k.clear();
        }
    }
    cJSON_Delete(root);
    if (!decoded) {
        error = "Gemini TTS audio payload was missing or invalid";
        return false;
    }
    return true;
}
}  // namespace HeyMaxGemini
