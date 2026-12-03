#include "factory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "control_panel.h"
#include "hamming74_decoder.h"
#include "huffman_decoder.h"
#include "logger.h"
#include "rx.h"

#define MAX_DECODED_SAMPLES 128U
#define HUFFMAN_RX_BUF_SIZE 1024U
#define LOG_STAGE_START_FMT "[LOG_STAGE_START] batch=%u stage=%s\n"
#define LOG_STAGE_END_FMT "[LOG_STAGE_END] batch=%u stage=%s\n"

typedef struct {
  uint8_t huffman_bits[HUFFMAN_RX_BUF_SIZE];
  uint8_t samples[MAX_DECODED_SAMPLES];
  huffman_dec_codebook_t codebook;
  hamming74_dec_metrics_t ham_metrics;
  huffman_dec_metrics_t huff_metrics;
  hamming74_dec_status_t ham_stat;
  huffman_dec_status_t huff_stat;
  uint32_t elapsed_ham_us;
  uint32_t elapsed_huff_us;
  bool ok;
} stream_dec_t;

typedef struct {
  rx_frame_t rx_temp;
  rx_frame_t rx_humd;
  stream_dec_t dec_temp;
  stream_dec_t dec_humd;
  uint32_t batch_id;
  bool has_temp;
  bool has_humd;
} factory_ctx_t;

static factory_ctx_t s_ctx;

static void handle_start_mode(void) {
  logger_init();
  if (control_panel_init() != CP_TRUE) {
    printk("[ERROR] Khong the khoi tao UART Console cho Control Panel!\n");
  }
  if (rx_init() != RX_OK) {
    printk("[ERROR] Khong the khoi tao UART1 RX (GPIO18)!\n");
  }
  logger_print_banner();
  logger_print_csv_header();
}

static bool decode_one_stream(const rx_frame_t *frame, stream_dec_t *dec, const char *label, const char *unit) {
  memset(dec, 0, sizeof(*dec));

  size_t huff_bits_len = 0U;
  uint32_t t0 = k_cycle_get_32();
  dec->ham_stat = hamming74_decode(frame->payload, frame->payload_bits, dec->huffman_bits, sizeof(dec->huffman_bits), &huff_bits_len, &dec->ham_metrics);
  dec->elapsed_ham_us = k_cyc_to_us_floor32(k_cycle_get_32() - t0);

  if (dec->ham_stat != HAMMING74_DEC_OK) {
    printk("[DECODER ERROR] Loi giai ma Hamming(7,4) luong %s (status=%d)\n", label, (int)dec->ham_stat);
    logger_log_decoder(s_ctx.batch_id, frame, &dec->ham_metrics, &dec->huff_metrics, dec->elapsed_ham_us, -1);
    return false;
  }

  logger_print_hamming_result(label, frame, &dec->ham_metrics, dec->elapsed_ham_us);

  uint32_t t1 = k_cycle_get_32();
  dec->huff_stat = huffman_deserialize_codebook(frame->codebook, frame->codebook_bytes, &dec->codebook);
  if (dec->huff_stat == HUFFMAN_DEC_OK) {
    dec->huff_stat = huffman_decode(&dec->codebook, dec->huffman_bits, huff_bits_len, dec->samples, frame->sample_count, &dec->huff_metrics);
  }
  dec->elapsed_huff_us = k_cyc_to_us_floor32(k_cycle_get_32() - t1);

  if (dec->huff_stat != HUFFMAN_DEC_OK) {
    printk("[DECODER ERROR] Loi giai ma Canonical Huffman luong %s (status=%d, decoded=%u/%u)\n",
           label, (int)dec->huff_stat, (unsigned)dec->huff_metrics.decoded_samples, (unsigned)frame->sample_count);
    logger_log_decoder(s_ctx.batch_id, frame, &dec->ham_metrics, &dec->huff_metrics, dec->elapsed_ham_us + dec->elapsed_huff_us, -1);
    return false;
  }

  logger_print_huffman_table(label, &dec->codebook, &dec->huff_metrics, dec->elapsed_huff_us);
  logger_print_stream_decoded(label, unit, s_ctx.batch_id, dec->samples, dec->huff_metrics.decoded_samples);
  logger_print_probability_table(label, dec->samples, dec->huff_metrics.decoded_samples);
  logger_log_decoder(s_ctx.batch_id, frame, &dec->ham_metrics, &dec->huff_metrics, dec->elapsed_ham_us + dec->elapsed_huff_us, 0);
  dec->ok = true;
  return true;
}

static void handle_decoder_mode(void) {
  if (!s_ctx.has_temp && !s_ctx.has_humd) {
    printk("\n[WARN] Chua nhan duoc frame UART1 nao! Hay truyen du lieu tu Khoi 1/2 truoc.\n");
    return;
  }

  s_ctx.batch_id++;

  printk(LOG_STAGE_START_FMT, (unsigned)s_ctx.batch_id, "receive_uart");
  if (s_ctx.has_temp) {
    rx_print_received_bits(&s_ctx.rx_temp);
  }
  if (s_ctx.has_humd) {
    rx_print_received_bits(&s_ctx.rx_humd);
  }
  printk(LOG_STAGE_END_FMT, (unsigned)s_ctx.batch_id, "receive_uart");

  printk(LOG_STAGE_START_FMT, (unsigned)s_ctx.batch_id, "decoder");
  printk("\n[STATE: DECODER] Thuc thi DECODER (Hamming 7,4 + Canonical Huffman) cho Lo #%u...\n", (unsigned)s_ctx.batch_id);

  bool ok_temp = s_ctx.has_temp ? decode_one_stream(&s_ctx.rx_temp, &s_ctx.dec_temp, "TEMP", "C") : false;
  bool ok_humd = s_ctx.has_humd ? decode_one_stream(&s_ctx.rx_humd, &s_ctx.dec_humd, "HUMD", "%RH") : false;

  if (ok_temp && ok_humd) {
    logger_print_batch_summary(s_ctx.batch_id, s_ctx.dec_temp.samples, s_ctx.dec_temp.huff_metrics.decoded_samples, s_ctx.dec_humd.samples, s_ctx.dec_humd.huff_metrics.decoded_samples);
  }

  printk(LOG_STAGE_END_FMT, (unsigned)s_ctx.batch_id, "decoder");

  s_ctx.has_temp = false;
  s_ctx.has_humd = false;
}

static void print_idle_prompt(void) {
  printk("\n[STATE: IDLE] He thong dang o che do cho & lang nghe UART1 (RX=GPIO18, 115200bps).\n");
  control_panel_print_menu(CP_MENU_IDLE);
  printk("\n[CONTROL PANEL] Nhap lenh (DECODER | IDLE): ");
}

static void wait_for_start_command(void) {
  char raw_cmd[64] = {0};

  control_panel_print_menu(CP_MENU_BOOT);
  printk("\n[CONTROL PANEL] Nhap lenh (START): ");

  while (1) {
    control_panel_t cmd = control_panel_poll_line(CP_MENU_BOOT, raw_cmd, sizeof(raw_cmd));
    if (cmd == CP_CMD_START) {
      return;
    }
    if (cmd == CP_CMD_ERROR) {
      printk("\n[STATE: ERROR] Lenh Serial \"%s\" KHONG HOP LE! Hay nhap START.\n", raw_cmd);
      control_panel_print_menu(CP_MENU_BOOT);
      printk("\n[CONTROL PANEL] Nhap lenh (START): ");
    }
    k_msleep(10);
  }
}

void factory_run(void) {
  rx_frame_t rx_tmp;
  char raw_cmd[64] = {0};

  handle_start_mode();
  wait_for_start_command();
  rx_reset();
  print_idle_prompt();

  while (1) {
    if (rx_poll_frame(&rx_tmp)) {
      if (rx_tmp.stream == DECODER_STREAM_TEMP) {
        s_ctx.rx_temp = rx_tmp;
        s_ctx.has_temp = true;
      } else {
        s_ctx.rx_humd = rx_tmp;
        s_ctx.has_humd = true;
      }
      printk("\n[RX_UART] Da nhan frame %s (Seq=%u, %uB) -> Go DECODER de giai ma.\n",
             logger_stream_to_str(rx_tmp.stream), (unsigned)rx_tmp.seq_id,
             (unsigned)(RX_FRAME_HEADER_SIZE + rx_tmp.codebook_bytes + rx_tmp.payload_bytes));
      printk("[CONTROL PANEL] Nhap lenh (DECODER | IDLE): ");
    }

    control_panel_t cmd = control_panel_poll_line(CP_MENU_IDLE, raw_cmd, sizeof(raw_cmd));
    if (cmd == CP_CMD_DECODER) {
      handle_decoder_mode();
      print_idle_prompt();
    } else if (cmd == CP_CMD_IDLE) {
      s_ctx.has_temp = false;
      s_ctx.has_humd = false;
      rx_reset();
      print_idle_prompt();
    } else if (cmd == CP_CMD_ERROR) {
      printk("\n[STATE: ERROR] Lenh Serial \"%s\" KHONG HOP LE!\n", raw_cmd);
      control_panel_print_menu(CP_MENU_IDLE);
      printk("\n[CONTROL PANEL] Nhap lenh (DECODER | IDLE): ");
    }

    k_msleep(2);
  }
}

