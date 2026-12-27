#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "config.h"
#include "application.h"
#include "device_state.h"
#include "led/led.h"
#include <wifi_manager.h>

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_err.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>

namespace {
constexpr char kTag[] = "HeyMaxBoard";
std::atomic<bool> g_hey_max_internet_online{false};
constexpr int kBreathSteps = 300;
constexpr int kBreathStepMs = 10;
constexpr uint32_t kMinDuty = 5;
constexpr int kMinLevel = 36;
constexpr int kMaxLevel = 255;

class HeyMaxStatusLed final : public Led {
public:
    HeyMaxStatusLed() {
        gpio_config_t status_cfg = {};
        status_cfg.pin_bit_mask = 1ULL << HEY_MAX_STATUS_LED_GPIO;
        status_cfg.mode = GPIO_MODE_OUTPUT;
        status_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
        status_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        status_cfg.intr_type = GPIO_INTR_DISABLE;
        ESP_ERROR_CHECK(gpio_config(&status_cfg));
        ESP_ERROR_CHECK(gpio_set_level(HEY_MAX_STATUS_LED_GPIO, 0));

        ledc_timer_config_t timer_cfg = {};
        timer_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
        timer_cfg.duty_resolution = LEDC_TIMER_8_BIT;
        timer_cfg.timer_num = LEDC_TIMER_0;
        timer_cfg.freq_hz = 5000;
        timer_cfg.clk_cfg = LEDC_AUTO_CLK;
        ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));

        ConfigureBreathingChannel(HEY_MAX_BREATH_LED_1_GPIO, LEDC_CHANNEL_0);
        ConfigureBreathingChannel(HEY_MAX_BREATH_LED_2_GPIO, LEDC_CHANNEL_1);

        if (xTaskCreate(BreathingTask, "HeyMaxBreath", 2048, this, 1, nullptr) != pdPASS) {
            ESP_LOGE(kTag, "Failed to start synchronized breathing LED task");
        }
        if (xTaskCreate(InternetCheckTask, "HeyMaxInternet", 4096, this, 1,
                        &internet_task_) != pdPASS) {
            ESP_LOGE(kTag, "Failed to start internet reachability monitor");
        }
    }

    void OnStateChanged() override {
        // GPIO8 reports verified internet reachability, not merely an active
        // Wi-Fi association. Recheck immediately when the network state changes.
        if (!WifiManager::GetInstance().IsConnected()) {
            internet_online_.store(false);
            g_hey_max_internet_online.store(false);
            gpio_set_level(HEY_MAX_STATUS_LED_GPIO, 0);
        } else if (internet_task_ != nullptr) {
            xTaskNotifyGive(internet_task_);
        }
    }

private:
    // Handles/state shared by the Wi-Fi callback and the reachability worker.
    TaskHandle_t internet_task_ = nullptr;
    std::atomic<bool> internet_online_{false};

    static void ConfigureBreathingChannel(gpio_num_t pin, ledc_channel_t channel) {
        ledc_channel_config_t cfg = {};
        cfg.gpio_num = pin;
        cfg.speed_mode = LEDC_LOW_SPEED_MODE;
        cfg.channel = channel;
        cfg.intr_type = LEDC_INTR_DISABLE;
        cfg.timer_sel = LEDC_TIMER_0;
        cfg.duty = kMinDuty;
        cfg.hpoint = 0;
        ESP_ERROR_CHECK(ledc_channel_config(&cfg));
    }

    static void SetDuty(ledc_channel_t channel, uint32_t duty) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, duty);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, channel);
    }

    static void InternetCheckTask(void* arg) {
        auto* self = static_cast<HeyMaxStatusLed*>(arg);
        bool first_check = true;
        for (;;) {
            // Check immediately at boot, then wait for network events or a
            // periodic reachability refresh.
            if (!first_check) {
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(30000));
            }
            first_check = false;
            bool online = false;
            if (WifiManager::GetInstance().IsConnected()) {
                esp_http_client_config_t config = {};
                config.url = "https://www.google.com/generate_204";
                config.method = HTTP_METHOD_GET;
                config.timeout_ms = 5000;
                config.buffer_size = 512;
                config.buffer_size_tx = 512;
                config.crt_bundle_attach = esp_crt_bundle_attach;
                esp_http_client_handle_t client = esp_http_client_init(&config);
                if (client != nullptr) {
                    const esp_err_t result = esp_http_client_perform(client);
                    const int status = esp_http_client_get_status_code(client);
                    online = result == ESP_OK && status == 204;
                    esp_http_client_cleanup(client);
                }
            }
            self->internet_online_.store(online);
            g_hey_max_internet_online.store(online);
            gpio_set_level(HEY_MAX_STATUS_LED_GPIO, online ? 1 : 0);
        }
    }

    static void BreathingTask(void* arg) {
        (void)arg;
        int phase = 0;
        int direction = 1;
        for (;;) {
            const float t = static_cast<float>(phase) / kBreathSteps;
            const float eased = t * t * (3.0f - 2.0f * t);
            const int level = kMinLevel +
                static_cast<int>((kMaxLevel - kMinLevel) * eased + 0.5f);
            // Match Build #54's perceptual gamma curve (2%-100% PWM range).
            const uint32_t duty = static_cast<uint32_t>(
                (static_cast<int64_t>(level) * level + 254) / 255);
            SetDuty(LEDC_CHANNEL_0, duty);
            SetDuty(LEDC_CHANNEL_1, duty);

            phase += direction;
            if (phase >= kBreathSteps) {
                phase = kBreathSteps;
                direction = -1;
            } else if (phase <= 0) {
                phase = 0;
                direction = 1;
            }
            vTaskDelay(pdMS_TO_TICKS(kBreathStepMs));
        }
    }
};
}  // namespace

// Shared with Application so the startup audio is gated by the same verified
// internet check that drives the GPIO8 indicator.
bool HeyMaxInternetOnline() {
    return g_hey_max_internet_online.load();
}

class HeyMaxBoard final : public WifiBoard {
public:
    HeyMaxBoard() {
        (void)GetLed();
        ESP_LOGI(kTag, "Hey Max board initialized: INMP441 GPIO 11/12/13; MAX98357A GPIO 2/3/4");
    }

    Led* GetLed() override {
        static HeyMaxStatusLed led;
        return &led;
    }

    AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE,
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK,
            AUDIO_I2S_SPK_GPIO_LRCK,
            AUDIO_I2S_SPK_GPIO_DOUT,
            AUDIO_I2S_MIC_GPIO_SCK,
            AUDIO_I2S_MIC_GPIO_WS,
            AUDIO_I2S_MIC_GPIO_DIN);
        return &audio_codec;
    }
};

DECLARE_BOARD(HeyMaxBoard);
