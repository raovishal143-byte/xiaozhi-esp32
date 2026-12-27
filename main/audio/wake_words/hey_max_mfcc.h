#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Must match kws/features.py: periodic Hann, TensorFlow HTK mel filters, DCT-II,
// per-utterance CMVN, clipping and INT8 quantization.
bool heymax_mfcc_quantize(const int16_t *pcm, size_t sample_count,
                          float input_scale, int32_t input_zero_point,
                          int8_t *features, size_t feature_count);
#ifdef __cplusplus
}
#endif
