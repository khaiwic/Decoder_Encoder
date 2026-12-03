#include "huffman_decoder.h"

#include <string.h>

huffman_dec_status_t huffman_deserialize_codebook(const uint8_t *buf, size_t len, huffman_dec_codebook_t *book) {
  if (buf == NULL || book == NULL || len < 4U) {
    return HUFFMAN_DEC_ERR_PARAM;
  }

  uint16_t k = (uint16_t)(((uint16_t)buf[0] << 8U) | (uint16_t)buf[1]);
  if (k == 0U || k > HUFFMAN_MAX_SYMBOLS || len != (2U + ((size_t)k * 2U))) {
    return HUFFMAN_DEC_ERR_CODEBOOK;
  }

  memset(book, 0, sizeof(*book));
  book->used_symbols_count = k;

  uint8_t prev_len = 0U;
  for (uint16_t i = 0U; i < k; i++) {
    uint8_t sym = buf[2U + (i * 2U)];
    uint8_t clen = buf[2U + (i * 2U) + 1U];
    if (clen == 0U || clen > HUFFMAN_MAX_CODE_LEN || clen < prev_len) {
      return HUFFMAN_DEC_ERR_CODEBOOK;
    }
    book->entries[i].symbol = sym;
    book->entries[i].len = clen;
    book->len_count[clen]++;
    if (book->len_count[clen] == 1U) {
      book->first_idx[clen] = i;
    }
    prev_len = clen;
  }
  book->max_len = prev_len;

  uint32_t cur_code = 0U;
  uint8_t code_prev_len = book->entries[0].len;
  book->entries[0].code = 0U;
  book->first_code[code_prev_len] = 0U;

  for (uint16_t i = 1U; i < k; i++) {
    uint8_t cur_len = book->entries[i].len;
    cur_code = (cur_code + 1U) << (cur_len - code_prev_len);
    book->entries[i].code = cur_code;
    if (cur_len != code_prev_len) {
      book->first_code[cur_len] = cur_code;
      code_prev_len = cur_len;
    }
  }

  return HUFFMAN_DEC_OK;
}

huffman_dec_status_t huffman_decode(const huffman_dec_codebook_t *book, const uint8_t *in_bits, size_t in_bits_count, uint8_t *out_data, size_t expected_samples, huffman_dec_metrics_t *metrics) {
  if (book == NULL || in_bits == NULL || out_data == NULL || expected_samples == 0U) {
    return HUFFMAN_DEC_ERR_PARAM;
  }

  size_t decoded = 0U;
  uint32_t code_acc = 0U;
  uint8_t cur_len = 0U;

  for (size_t bit_idx = 0U; bit_idx < in_bits_count; bit_idx++) {
    uint8_t bit = (in_bits[bit_idx >> 3U] >> (7U - (bit_idx & 7U))) & 1U;
    code_acc = (code_acc << 1U) | (uint32_t)bit;
    cur_len++;

    if (cur_len > book->max_len) {
      if (metrics != NULL) {
        metrics->expected_samples = expected_samples;
        metrics->decoded_samples = decoded;
        metrics->bits_consumed = bit_idx + 1U;
        metrics->padding_bits = in_bits_count - (bit_idx + 1U);
      }
      return HUFFMAN_DEC_ERR_DESYNC;
    }

    uint16_t cnt = book->len_count[cur_len];
    if (cnt > 0U) {
      uint32_t fc = book->first_code[cur_len];
      if (code_acc >= fc && (code_acc - fc) < (uint32_t)cnt) {
        uint16_t idx = (uint16_t)(book->first_idx[cur_len] + (code_acc - fc));
        out_data[decoded++] = book->entries[idx].symbol;
        code_acc = 0U;
        cur_len = 0U;

        if (decoded == expected_samples) {
          if (metrics != NULL) {
            metrics->expected_samples = expected_samples;
            metrics->decoded_samples = decoded;
            metrics->bits_consumed = bit_idx + 1U;
            metrics->padding_bits = in_bits_count - (bit_idx + 1U);
          }
          return HUFFMAN_DEC_OK;
        }
      }
    }
  }

  if (metrics != NULL) {
    metrics->expected_samples = expected_samples;
    metrics->decoded_samples = decoded;
    metrics->bits_consumed = in_bits_count;
    metrics->padding_bits = 0U;
  }
  return HUFFMAN_DEC_ERR_DESYNC;
}

