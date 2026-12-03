#include "hamming74_decoder.h"

#include <string.h>

static const uint8_t s_chk_rows[HAMMING74_R] = {0x74U, 0x3AU, 0x69U};
static const uint8_t s_syndrome_mask[8] = {0x00U, 0x01U, 0x02U, 0x08U, 0x04U, 0x40U, 0x10U, 0x20U};
static const uint8_t s_syndrome_col[8] = {0U, 6U, 5U, 3U, 4U, 0U, 2U, 1U};

static uint8_t popcount7(uint8_t val) {
  uint8_t v = val & 0x7FU;
  uint8_t w = 0U;
  for (uint8_t i = 0U; i < HAMMING74_L; i++) {
    w += (uint8_t)((v >> i) & 1U);
  }
  return w;
}

static uint8_t calc_syndrome(uint8_t codeword7) {
  uint8_t s = 0U;
  uint8_t c = codeword7 & 0x7FU;
  for (uint8_t i = 0U; i < HAMMING74_R; i++) {
    uint8_t bit = popcount7(c & s_chk_rows[i]) & 1U;
    s |= (uint8_t)(bit << (2U - i));
  }
  return s;
}

hamming74_dec_status_t hamming74_decode(const uint8_t *in_buf, size_t in_bits_count, uint8_t *out_buf, size_t max_out_len, size_t *out_bits_count, hamming74_dec_metrics_t *metrics) {
  if (in_buf == NULL || out_buf == NULL) {
    return HAMMING74_DEC_ERR_PARAM;
  }
  if (in_bits_count == 0U || (in_bits_count % HAMMING74_L) != 0U) {
    return HAMMING74_DEC_ERR_LENGTH;
  }

  size_t total_blocks = in_bits_count / HAMMING74_L;
  size_t total_out_bits = total_blocks * HAMMING74_K;
  size_t total_out_bytes = (total_out_bits + 7U) / 8U;
  if (total_out_bytes > max_out_len) {
    return HAMMING74_DEC_ERR_OVERFLOW;
  }

  memset(out_buf, 0, total_out_bytes);
  if (metrics != NULL) {
    memset(metrics, 0, sizeof(*metrics));
  }

  size_t clean_blocks = 0U;
  size_t corrected_blocks = 0U;

  for (size_t blk = 0U; blk < total_blocks; blk++) {
    uint8_t cw = 0U;
    for (size_t b = 0U; b < HAMMING74_L; b++) {
      size_t bit_idx = (blk * HAMMING74_L) + b;
      uint8_t bit_val = (in_buf[bit_idx >> 3U] >> (7U - (bit_idx & 7U))) & 1U;
      cw = (uint8_t)((cw << 1U) | bit_val);
    }

    uint8_t s = calc_syndrome(cw);
    if (s == 0U) {
      clean_blocks++;
    } else {
      if (metrics != NULL && metrics->err_log_count < HAMMING74_MAX_ERR_LOG) {
        size_t idx = metrics->err_log_count++;
        metrics->err_block[idx] = (uint16_t)blk;
        metrics->err_syndrome[idx] = s;
        metrics->err_bit_pos[idx] = s_syndrome_col[s & 7U];
      }
      cw = (cw ^ s_syndrome_mask[s & 7U]) & 0x7FU;
      corrected_blocks++;
    }

    uint8_t nibble = (cw >> 3U) & 0x0FU;
    for (size_t b = 0U; b < HAMMING74_K; b++) {
      if (((nibble >> (3U - b)) & 1U) != 0U) {
        size_t out_bit_idx = (blk * HAMMING74_K) + b;
        out_buf[out_bit_idx >> 3U] |= (uint8_t)(1U << (7U - (out_bit_idx & 7U)));
      }
    }
  }

  if (out_bits_count != NULL) {
    *out_bits_count = total_out_bits;
  }
  if (metrics != NULL) {
    metrics->in_bits_count = in_bits_count;
    metrics->total_blocks = total_blocks;
    metrics->clean_blocks = clean_blocks;
    metrics->corrected_blocks = corrected_blocks;
    metrics->out_bits_count = total_out_bits;
    metrics->out_bytes_count = total_out_bytes;
  }

  return HAMMING74_DEC_OK;
}

