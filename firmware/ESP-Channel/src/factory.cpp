#include "factory.h"

#include <Arduino.h>
#include <esp_random.h>

#include "channel_core.h"
#include "control_panel.h"
#include "logger.h"

constexpr int FROM_TX_PIN = 16;
constexpr int TO_RX_PIN = 17;
constexpr uint32_t LINK_BAUD = 115200U;
constexpr uint32_t FRAME_TIMEOUT_MS = 2000U;
constexpr double DEFAULT_SIGMA = 0.5;

typedef enum {
  CH_STATE_WAIT_START = 0,
  CH_STATE_RUNNING
} ch_state_t;

static ch_state_t s_state = CH_STATE_WAIT_START;
static channel_frame_t s_frame;
static double s_noise_sigma = DEFAULT_SIGMA;
static uint32_t s_last_byte_ms = 0U;
static uint32_t s_batch_id = 0U;
static uint32_t s_forwarded_frames = 0U;
static uint64_t s_total_bits = 0U;
static uint64_t s_total_errors = 0U;

static void print_prompt(cp_menu_stage_t stage) {
  if (stage == CP_MENU_BOOT) {
    Serial.print("\n[CONTROL PANEL] Nhap lenh (START | SIGMA=... | SNR=...): ");
  } else {
    Serial.print("\n[CONTROL PANEL] Nhap lenh (SIGMA=... | SNR=... | STATS | RESET): ");
  }
}

static void handle_common_command(const cp_result_t *res, cp_menu_stage_t stage) {
  switch (res->cmd) {
  case CP_CMD_SET_SIGMA:
    s_noise_sigma = res->value;
    Serial.printf("[CONFIG] model=AWGN sigma=%.6f | SNR=%.2f dB | theory_BER=%.6f\n",
                  s_noise_sigma,
                  channel_sigma_to_snr_db(s_noise_sigma),
                  channel_ber_theory(s_noise_sigma));
    print_prompt(stage);
    break;

  case CP_CMD_SET_SNR:
    s_noise_sigma = channel_snr_db_to_sigma(res->value);
    Serial.printf("[CONFIG] model=AWGN SNR=%.2f dB -> sigma=%.6f | theory_BER=%.6f\n",
                  res->value,
                  s_noise_sigma,
                  channel_ber_theory(s_noise_sigma));
    print_prompt(stage);
    break;

  case CP_CMD_STATS:
    logger_print_stats(s_forwarded_frames, s_total_bits, s_total_errors, s_noise_sigma);
    print_prompt(stage);
    break;

  case CP_CMD_RESET:
    s_forwarded_frames = 0U;
    s_total_bits = 0U;
    s_total_errors = 0U;
    Serial.println("[STATS] Da dat lai bo dem thong ke BER ve 0.");
    print_prompt(stage);
    break;

  case CP_CMD_ERROR:
    Serial.printf("[STATE: ERROR] Lenh Serial \"%s\" KHONG HOP LE!\n", res->raw);
    control_panel_print_menu(stage);
    print_prompt(stage);
    break;

  default:
    break;
  }
}

static void process_and_forward_frame(void) {
  if (s_frame.info.stream == 0U || s_batch_id == 0U) {
    s_batch_id++;
  }

  Serial.printf("[LOG_STAGE_START] batch=%lu stage=channel\n", static_cast<unsigned long>(s_batch_id));
  logger_print_frame("RECEIVE_UART", "RX_UART",
                     "Da nhan goi tu Khoi 1 qua UART1 (RX=GPIO16, 115200bps)", &s_frame);

  uint32_t errors = channel_apply_awgn(s_frame.payload, s_frame.info.payload_bits, s_noise_sigma, esp_random);

  size_t h_sent = Serial1.write(s_frame.header, CHANNEL_HEADER_BYTES);
  size_t c_sent = Serial1.write(s_frame.codebook, s_frame.info.codebook_bytes);
  size_t p_sent = Serial1.write(s_frame.payload, s_frame.info.payload_bytes);
  Serial1.flush();

  if (h_sent != CHANNEL_HEADER_BYTES ||
      c_sent != s_frame.info.codebook_bytes ||
      p_sent != s_frame.info.payload_bytes) {
    Serial.println("[ERROR] UART1 khong gui du goi sang Khoi 3!");
    Serial.printf("[LOG_STAGE_END] batch=%lu stage=channel\n", static_cast<unsigned long>(s_batch_id));
    return;
  }

  s_forwarded_frames++;
  s_total_bits += s_frame.info.payload_bits;
  s_total_errors += errors;

  logger_print_frame("TRANSMIT_UART", "TX_UART",
                     "Da gui goi SAU KENH AWGN qua UART1 (TX=GPIO17, 115200bps)", &s_frame);
  logger_print_channel_metrics(s_batch_id, &s_frame, s_noise_sigma, errors);
  Serial.printf("[LOG_STAGE_END] batch=%lu stage=channel\n", static_cast<unsigned long>(s_batch_id));
}

void factory_init(void) {
  Serial.begin(115200);
  delay(200);
  Serial1.setRxBufferSize(8192);
  Serial1.begin(LINK_BAUD, SERIAL_8N1, FROM_TX_PIN, TO_RX_PIN);

  control_panel_init();
  channel_reset_frame(s_frame);
  s_state = CH_STATE_WAIT_START;

  logger_print_banner(s_noise_sigma, FROM_TX_PIN, TO_RX_PIN, LINK_BAUD);
  logger_print_csv_header();
  control_panel_print_menu(CP_MENU_BOOT);
  print_prompt(CP_MENU_BOOT);
}

void factory_loop(void) {
  cp_result_t res;

  if (s_state == CH_STATE_WAIT_START) {
    while (Serial1.available()) {
      Serial1.read();
    }

    cp_cmd_t cmd = control_panel_poll_line(CP_MENU_BOOT, &res);
    if (cmd == CP_CMD_START) {
      while (Serial1.available()) {
        Serial1.read();
      }
      channel_reset_frame(s_frame);
      s_state = CH_STATE_RUNNING;
      Serial.printf("\n[STATE: START] Kenh truyen AWGN DA THONG! (RX=GPIO%d -> AWGN -> TX=GPIO%d, %lubps)\n",
                    FROM_TX_PIN, TO_RX_PIN, static_cast<unsigned long>(LINK_BAUD));
      control_panel_print_menu(CP_MENU_RUNNING);
      print_prompt(CP_MENU_RUNNING);
    } else if (cmd != CP_CMD_NONE) {
      handle_common_command(&res, CP_MENU_BOOT);
    }

    delay(2);
    return;
  }

  cp_cmd_t cmd = control_panel_poll_line(CP_MENU_RUNNING, &res);
  if (cmd != CP_CMD_NONE) {
    handle_common_command(&res, CP_MENU_RUNNING);
  }

  if (s_frame.header_received > 0U && (millis() - s_last_byte_ms) > FRAME_TIMEOUT_MS) {
    channel_reset_frame(s_frame);
    Serial.println("\n[WARN] Goi thieu byte qua 2 giay: bo goi, tim lai header.");
    print_prompt(CP_MENU_RUNNING);
  }

  while (Serial1.available()) {
    uint8_t byte = static_cast<uint8_t>(Serial1.read());
    s_last_byte_ms = millis();
    if (channel_receive_byte(s_frame, byte)) {
      process_and_forward_frame();
      channel_reset_frame(s_frame);
      print_prompt(CP_MENU_RUNNING);
      break;
    }
  }

  delay(1);
}

