#include "logger.h"

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

typedef struct {
  uint8_t symbol;
  uint16_t count;
} prob_entry_t;

static uint32_t s_sequence_id = 0U;
static uint16_t s_prob_freq[HUFFMAN_MAX_SYMBOLS];
static prob_entry_t s_prob_items[HUFFMAN_MAX_SYMBOLS];

static void print_bits_u32(uint32_t val, uint8_t width) {
  for (int b = (int)width - 1; b >= 0; b--) {
    printk("%u", (unsigned)((val >> (uint32_t)b) & 1U));
  }
}

void logger_init(void) { k_msleep(50); }

void logger_print_banner(void) {
  printk("\n");
  printk("========================================================================\n");
  printk("       HE THONG TRUYEN TIN ESP32-S3 - KHOI 3: MAY THU (RX DECODER)      \n");
  printk("       Mon hoc: Ly thuyet thong tin | UART1 RX=GPIO18 (115200 bps)      \n");
  printk("========================================================================\n");
  printk(" Che do hoat dong:\n");
  printk("   [DECODER] Hamming(7,4) + Canonical Huffman doc lap Temp & Humd       \n");
  printk("------------------------------------------------------------------------\n");
}

void logger_print_csv_header(void) {
  printk("%s seq_id,batch_id,frame_seq,stream,samples,codebook_bytes,payload_bits,ham_blocks,clean_blocks,corrected_blocks,huff_bits_used,padding_bits,decode_us,status\n", LOGGER_CSV_TAG_HEADER);
}

const char *logger_stream_to_str(uint8_t stream) {
  switch (stream) {
  case DECODER_STREAM_TEMP:
    return "TEMP";
  case DECODER_STREAM_HUMD:
    return "HUMD";
  default:
    return "UNKNOWN";
  }
}

void logger_print_hamming_result(const char *label, const rx_frame_t *frame, const hamming74_dec_metrics_t *ham, uint32_t elapsed_us) {
  if (frame == NULL || ham == NULL) {
    return;
  }

  printk("\n[HAMMING(7,4) DECODER - %s] Seq=%u | Khoi=%u | Sach=%u | Da sua=%u | Bit ra=%u | Thoi gian=%u us\n",
         label, (unsigned)frame->seq_id, (unsigned)ham->total_blocks,
         (unsigned)ham->clean_blocks, (unsigned)ham->corrected_blocks,
         (unsigned)ham->out_bits_count, (unsigned)elapsed_us);

  if (ham->err_log_count > 0U) {
    printk("  Vi tri loi da sua (toi da %u dong):\n", (unsigned)HAMMING74_MAX_ERR_LOG);
    for (size_t i = 0U; i < ham->err_log_count; i++) {
      printk("    - Block #%u: syndrome=0b", (unsigned)ham->err_block[i]);
      print_bits_u32(ham->err_syndrome[i], 3U);
      printk(" | sua bit col=%u\n", (unsigned)ham->err_bit_pos[i]);
    }
  }
}

void logger_print_huffman_table(const char *label, const huffman_dec_codebook_t *book, const huffman_dec_metrics_t *huff, uint32_t elapsed_us) {
  if (book == NULL || huff == NULL) {
    return;
  }

  printk("\n[CANONICAL HUFFMAN DECODER - %s] K=%u | Mau=%u/%u | Bit dung=%u | Dem=%u | Thoi gian=%u us\n",
         label, (unsigned)book->used_symbols_count, (unsigned)huff->decoded_samples,
         (unsigned)huff->expected_samples, (unsigned)huff->bits_consumed,
         (unsigned)huff->padding_bits, (unsigned)elapsed_us);
  printk("  | STT | Gia tri |  Hex | 8-bit goc | l_i | Tu ma Huffman                    |\n");
  printk("  |-----|---------|------|-----------|-----|----------------------------------|\n");

  for (uint16_t i = 0U; i < book->used_symbols_count; i++) {
    uint8_t sym = book->entries[i].symbol;
    uint8_t len = book->entries[i].len;
    printk("  | %3u |   %3u   | 0x%02X |  ", (unsigned)(i + 1U), (unsigned)sym, sym);
    print_bits_u32(sym, 8U);
    printk(" | %3u | ", (unsigned)len);
    print_bits_u32(book->entries[i].code, len);
    for (uint8_t pad = len; pad < 32U; pad++) {
      printk(" ");
    }
    printk(" |\n");
  }
}

void logger_print_stream_decoded(const char *label, const char *unit, uint32_t batch_id, const uint8_t *data, size_t count) {
  if (data == NULL || count == 0U) {
    return;
  }

  printk("\n[DU LIEU KHOI PHUC %s (%s) - LO #%u] (%u mau 8-bit)\n", label, unit, (unsigned)batch_id, (unsigned)count);
  for (size_t i = 0U; i < count; i++) {
    if ((i % 16U) == 0U) {
      size_t end_idx = (i + 15U < count) ? (i + 15U) : (count - 1U);
      printk("  [%3u..%3u]: ", (unsigned)i, (unsigned)end_idx);
    }
    printk("%3u", (unsigned)data[i]);
    if (((i + 1U) % 16U) == 0U || (i + 1U) == count) {
      printk("\n");
    } else {
      printk(" ");
    }
  }
}

void logger_print_probability_table(const char *label, const uint8_t *data, size_t len) {
  if (data == NULL || len == 0U) {
    return;
  }

  memset(s_prob_freq, 0, sizeof(s_prob_freq));
  for (size_t i = 0U; i < len; i++) {
    s_prob_freq[data[i]]++;
  }

  size_t count = 0U;
  for (size_t sym = 0U; sym < HUFFMAN_MAX_SYMBOLS; sym++) {
    if (s_prob_freq[sym] > 0U) {
      s_prob_items[count].symbol = (uint8_t)sym;
      s_prob_items[count].count = s_prob_freq[sym];
      count++;
    }
  }

  for (size_t i = 1U; i < count; i++) {
    prob_entry_t key = s_prob_items[i];
    size_t j = i;
    while (j > 0U && (s_prob_items[j - 1U].count > key.count || (s_prob_items[j - 1U].count == key.count && s_prob_items[j - 1U].symbol > key.symbol))) {
      s_prob_items[j] = s_prob_items[j - 1U];
      j--;
    }
    s_prob_items[j] = key;
  }

  printk("\n[BANG PHAN BO XAC SUAT %s - TANG DAN] (Tong: %u mau, %u ky hieu)\n", label, (unsigned)len, (unsigned)count);
  printk("  | STT | Gia tri |  Hex | 8-bit goc | Tan suat | Xac suat p(x) |\n");
  printk("  |-----|---------|------|-----------|----------|---------------|\n");
  for (size_t i = 0U; i < count; i++) {
    double prob = (double)s_prob_items[i].count / (double)len;
    printk("  | %3u |   %3u   | 0x%02X |  ", (unsigned)(i + 1U), (unsigned)s_prob_items[i].symbol, s_prob_items[i].symbol);
    print_bits_u32(s_prob_items[i].symbol, 8U);
    printk(" |   %4u   |    %.4f     |\n", (unsigned)s_prob_items[i].count, prob);
  }
}

void logger_print_batch_summary(uint32_t batch_id, const uint8_t *temp, size_t temp_count, const uint8_t *humd, size_t humd_count) {
  if (temp == NULL || humd == NULL || temp_count == 0U || temp_count != humd_count) {
    return;
  }

  uint8_t t_min = 255U, t_max = 0U, h_min = 255U, h_max = 0U;
  uint32_t t_sum = 0U, h_sum = 0U;

  printk("\n[PAIRED_SAMPLES] index | temp_C | humd_RH\n");
  for (size_t i = 0U; i < temp_count; i++) {
    uint8_t tv = temp[i];
    uint8_t hv = humd[i];
    if (tv < t_min) {
      t_min = tv;
    }
    if (tv > t_max) {
      t_max = tv;
    }
    if (hv < h_min) {
      h_min = hv;
    }
    if (hv > h_max) {
      h_max = hv;
    }
    t_sum += tv;
    h_sum += hv;
    printk("%03u | %3u | %3u\n", (unsigned)(i + 1U), (unsigned)tv, (unsigned)hv);
  }

  double t_avg = (double)t_sum / (double)temp_count;
  double h_avg = (double)h_sum / (double)humd_count;
  printk("\n[BATCH #%u] samples=%u | TEMP min/avg/max=%u/%.2f/%u C | HUMD min/avg/max=%u/%.2f/%u %%RH\n",
         (unsigned)batch_id, (unsigned)temp_count,
         (unsigned)t_min, t_avg, (unsigned)t_max,
         (unsigned)h_min, h_avg, (unsigned)h_max);
}

void logger_log_decoder(uint32_t batch_id, const rx_frame_t *frame, const hamming74_dec_metrics_t *ham, const huffman_dec_metrics_t *huff, uint32_t elapsed_us, int status) {
  if (frame == NULL || ham == NULL || huff == NULL) {
    return;
  }

  s_sequence_id++;
  printk("%s %u,%u,%u,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%s\n",
         LOGGER_CSV_TAG_DATA,
         (unsigned)s_sequence_id,
         (unsigned)batch_id,
         (unsigned)frame->seq_id,
         logger_stream_to_str(frame->stream),
         (unsigned)huff->decoded_samples,
         (unsigned)frame->codebook_bytes,
         (unsigned)frame->payload_bits,
         (unsigned)ham->total_blocks,
         (unsigned)ham->clean_blocks,
         (unsigned)ham->corrected_blocks,
         (unsigned)huff->bits_consumed,
         (unsigned)huff->padding_bits,
         (unsigned)elapsed_us,
         (status == 0) ? "OK" : "ERR");
}

