#include "hey_max_wake_word.h"
#include "hey_max_mfcc.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include "tensorflow/lite/micro/schema/schema_generated.h"

#define TAG "HeyMaxWakeWord"
extern const uint8_t hey_max_model_start[] asm("_binary_model_int8_tflite_start");

HeyMaxWakeWord::~HeyMaxWakeWord() {
    shutting_down_ = true;
    enabled_ = false;
    TaskHandle_t worker = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        worker = task_;
        if (worker != nullptr) xTaskNotifyGive(worker);
    }
    // Wait until Worker has stopped touching this object before freeing its buffers.
    if (worker != nullptr && worker_done_ != nullptr) {
        xSemaphoreTake(worker_done_, portMAX_DELAY);
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        task_ = nullptr;
    }
    if (worker_done_ != nullptr) {
        vSemaphoreDelete(worker_done_);
        worker_done_ = nullptr;
    }
    delete interpreter_;
    if (arena_) heap_caps_free(arena_);
    if (ring_) heap_caps_free(ring_);
    if (window_) heap_caps_free(window_);
    if (resampled_) heap_caps_free(resampled_);
}

bool HeyMaxWakeWord::RegisterOperators() {
    return resolver_.AddAveragePool2D() == kTfLiteOk &&
           resolver_.AddConv2D() == kTfLiteOk &&
           resolver_.AddDepthwiseConv2D() == kTfLiteOk &&
           resolver_.AddShape() == kTfLiteOk &&
           resolver_.AddStridedSlice() == kTfLiteOk &&
           resolver_.AddPack() == kTfLiteOk &&
           resolver_.AddReshape() == kTfLiteOk &&
           resolver_.AddFullyConnected() == kTfLiteOk &&
           resolver_.AddSoftmax() == kTfLiteOk;
}

bool HeyMaxWakeWord::Initialize() {
    if (interpreter_) return true;
    const tflite::Model* model = tflite::GetModel(hey_max_model_start);
    if (!model || model->version() != TFLITE_SCHEMA_VERSION) {
        ESP_LOGE(TAG, "Embedded Hey Max model schema mismatch");
        return false;
    }
    if (!RegisterOperators()) {
        ESP_LOGE(TAG, "Failed to register TFLite Micro operators");
        return false;
    }
    arena_ = static_cast<uint8_t*>(heap_caps_malloc(kArenaBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!arena_) arena_ = static_cast<uint8_t*>(heap_caps_malloc(kArenaBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    ring_ = static_cast<int16_t*>(heap_caps_malloc(kRingSamples*sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    window_ = static_cast<int16_t*>(heap_caps_malloc(kWindowSamples*sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    resampled_ = static_cast<int16_t*>(heap_caps_malloc(kModelRate*sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!arena_ || !ring_ || !window_ || !resampled_) {
        ESP_LOGE(TAG, "Wake-word memory allocation failed");
        return false;
    }
    interpreter_ = new (std::nothrow) tflite::MicroInterpreter(model, resolver_, arena_, kArenaBytes);
    if (!interpreter_ || interpreter_->AllocateTensors() != kTfLiteOk) {
        ESP_LOGE(TAG, "TFLite Micro AllocateTensors failed");
        return false;
    }
    input_ = interpreter_->input(0);
    output_ = interpreter_->output(0);
    if (!input_ || !output_ || input_->type != kTfLiteInt8 ||
        input_->dims->size != 4 || input_->dims->data[0] != 1 ||
        input_->dims->data[1] != 49 || input_->dims->data[2] != 10 ||
        input_->dims->data[3] != 1 || input_->bytes != kFeatureCount ||
        output_->type != kTfLiteInt8 || output_->bytes < 2 ||
        input_->params.scale <= 0 || output_->params.scale <= 0) {
        ESP_LOGE(TAG, "Unexpected model tensor shape, type or quantization");
        return false;
    }
    worker_done_ = xSemaphoreCreateBinary();
    if (worker_done_ == nullptr) {
        ESP_LOGE(TAG, "Could not create wake-word worker completion semaphore");
        return false;
    }
    if (xTaskCreate([](void* arg) {
            auto* self = static_cast<HeyMaxWakeWord*>(arg);
            self->Worker();
            xSemaphoreGive(self->worker_done_);
            vTaskDelete(nullptr);
        }, "heymax_kws", 8192, this, 4, &task_) != pdPASS) {
        ESP_LOGE(TAG, "Could not create wake-word worker");
        task_ = nullptr;
        vSemaphoreDelete(worker_done_);
        worker_done_ = nullptr;
        return false;
    }
    ESP_LOGI(TAG, "Hey Max TFLite model ready: [1,49,10,1], arena=%u, input_scale=%.8f, input_zp=%ld",
             unsigned(kArenaBytes), input_->params.scale, long(input_->params.zero_point));
    return true;
}

void HeyMaxWakeWord::OnDetected(std::function<void(const char*)> callback) {
    callback_ = std::move(callback);
}

void HeyMaxWakeWord::ResetStream() {
    std::lock_guard<std::mutex> lock(mutex_);
    write_count_ = read_count_ = 0;
    window_count_ = 0;
}

void HeyMaxWakeWord::Start() {
    ResetStream();
    enabled_ = true;
}

void HeyMaxWakeWord::Stop() {
    enabled_ = false;
    ResetStream();
}

void HeyMaxWakeWord::Feed(const std::vector<int16_t>& samples, size_t channels) {
    if (!enabled_ || !ring_ || channels == 0) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (channels == 1) {
            for (int16_t sample : samples) ring_[write_count_++ % kRingSamples] = sample;
        } else {
            for (size_t i=0; i+channels<=samples.size(); i+=channels)
                ring_[write_count_++ % kRingSamples] = samples[i];
        }
        if (write_count_ - read_count_ > kRingSamples)
            read_count_ = write_count_ - kRingSamples;
        // Keep task-handle use serialized with destructor shutdown.
        if (!shutting_down_ && task_ != nullptr) xTaskNotifyGive(task_);
    }
}

bool HeyMaxWakeWord::RunInference() {
    // Linear interpolation from the live 16 kHz stream to the model's 44.1 kHz input.
    for (size_t i=0; i<kModelRate; ++i) {
        const float position = float(i) * float(kInputRate) / float(kModelRate);
        const size_t left = size_t(position);
        const size_t right = std::min(left + 1, kInputRate - 1);
        const float fraction = position - float(left);
        const float value = float(window_[left]) * (1.0f-fraction) +
                            float(window_[right]) * fraction;
        resampled_[i] = int16_t(std::max(-32768.0f, std::min(32767.0f, value)));
    }
    int8_t features[kFeatureCount];
    if (!heymax_mfcc_quantize(resampled_, kModelRate, input_->params.scale,
                              input_->params.zero_point, features, kFeatureCount)) {
        ESP_LOGE(TAG, "MFCC extraction failed");
        return false;
    }
    std::memcpy(input_->data.int8, features, kFeatureCount);
    if (interpreter_->Invoke() != kTfLiteOk) {
        ESP_LOGE(TAG, "TFLite Micro inference failed");
        return false;
    }
    const float score = (float(output_->data.int8[1]) -
                         float(output_->params.zero_point)) * output_->params.scale;
    ESP_LOGI(TAG, "Hey Max wake score: %.3f", score);
    if (score >= kDetectionThreshold) {
        enabled_ = false;
        ESP_LOGI(TAG, "Offline wake phrase detected");
        if (callback_) callback_("Hey Max");
        return true;
    }
    return false;
}

void HeyMaxWakeWord::Worker() {
    while (!shutting_down_) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        if (!enabled_) continue;
        bool have_window = false;
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (write_count_ - read_count_ > kRingSamples) {
                    read_count_ = write_count_ - kRingSamples;
                    window_count_ = 0;
                }
                const size_t available = size_t(write_count_ - read_count_);
                const size_t needed = kWindowSamples - window_count_;
                const size_t take = std::min(available, needed);
                for (size_t i=0; i<take; ++i)
                    window_[window_count_+i] = ring_[(read_count_+i) % kRingSamples];
                read_count_ += take;
                window_count_ += take;
                have_window = (window_count_ == kWindowSamples);
            }
            if (!have_window) break;
            if (RunInference()) break;
            // 50% overlap gives a new decision every 0.5 seconds.
            // Protect window_count_ and window_ against concurrent Start/Stop resets.
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!enabled_) {
                    window_count_ = 0;
                    break;
                }
                std::memmove(window_, window_ + kWindowSamples/2,
                             (kWindowSamples/2)*sizeof(int16_t));
                window_count_ = kWindowSamples/2;
            }
            have_window = false;
        }
    }
}
