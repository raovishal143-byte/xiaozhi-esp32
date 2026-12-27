#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"

class HeyMaxWakeWord {
public:
    HeyMaxWakeWord() = default;
    ~HeyMaxWakeWord();
    bool Initialize();
    void Start();
    void Stop();
    void Feed(const std::vector<int16_t>& samples, size_t channels);
    void OnDetected(std::function<void(const char*)> callback);
private:
    static constexpr size_t kInputRate = 16000;
    static constexpr size_t kModelRate = 44100;
    static constexpr size_t kWindowSamples = 16000;
    static constexpr size_t kRingSamples = 32000;
    static constexpr size_t kFeatureCount = 49 * 10;
    static constexpr size_t kArenaBytes = 128 * 1024;
    static constexpr float kDetectionThreshold = 0.50f; // training metadata default
    tflite::MicroMutableOpResolver<9> resolver_;
    tflite::MicroInterpreter* interpreter_ = nullptr;
    TfLiteTensor* input_ = nullptr;
    TfLiteTensor* output_ = nullptr;
    uint8_t* arena_ = nullptr;
    int16_t* ring_ = nullptr;
    int16_t* window_ = nullptr;
    int16_t* resampled_ = nullptr;
    size_t window_count_ = 0;
    uint64_t write_count_ = 0;
    uint64_t read_count_ = 0;
    std::mutex mutex_;
    std::atomic<bool> enabled_{false};
    std::atomic<bool> shutting_down_{false};
    TaskHandle_t task_ = nullptr;
    SemaphoreHandle_t worker_done_ = nullptr;
    std::function<void(const char*)> callback_;
    bool RegisterOperators();
    bool RunInference();
    void Worker();
    void ResetStream();
};
