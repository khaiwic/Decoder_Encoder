#include "control_panel.h"

#include <Arduino.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CMD_BUF_SIZE 48U

static char s_cmd_buf[CMD_BUF_SIZE];
static size_t s_cmd_idx = 0U;

static void normalize_cmd(char *str) {
  char *start = str;
  while (*start && isspace((unsigned char)*start)) {
    start++;
  }

  size_t len = strlen(start);
  if (start != str) {
    memmove(str, start, len + 1U);
  }

  while (len > 0U && isspace((unsigned char)str[len - 1U])) {
    str[--len] = '\0';
  }

  for (size_t i = 0U; i < len; i++) {
    str[i] = (char)toupper((unsigned char)str[i]);
  }
}

static cp_cmd_t parse_command(const char *cmd, cp_menu_stage_t stage, double *out_val) {
  if (strncmp(cmd, "SIGMA=", 6) == 0) {
    char *end = nullptr;
    double val = strtod(cmd + 6, &end);
    if (end != cmd + 6 && *end == '\0' && isfinite(val) && val >= 0.0 && val <= 10.0) {
      *out_val = val;
      return CP_CMD_SET_SIGMA;
    }
    return CP_CMD_ERROR;
  }

  if (strncmp(cmd, "SNR=", 4) == 0) {
    char *end = nullptr;
    double val = strtod(cmd + 4, &end);
    if (end != cmd + 4 && *end == '\0' && isfinite(val) && val >= -10.0 && val <= 30.0) {
      *out_val = val;
      return CP_CMD_SET_SNR;
    }
    return CP_CMD_ERROR;
  }

  if (stage == CP_MENU_BOOT) {
    return (strcmp(cmd, "START") == 0) ? CP_CMD_START : CP_CMD_ERROR;
  }

  if (strcmp(cmd, "STATS") == 0) {
    return CP_CMD_STATS;
  }
  if (strcmp(cmd, "RESET") == 0) {
    return CP_CMD_RESET;
  }
  return CP_CMD_ERROR;
}

void control_panel_init(void) {
  while (Serial.available()) {
    Serial.read();
  }
  s_cmd_idx = 0U;
}

void control_panel_print_menu(cp_menu_stage_t stage) {
  Serial.println("\n+--------------------------------------------------------------+");
  Serial.println("|              CONTROL PANEL - KENH TRUYEN AWGN                |");
  Serial.println("+--------------------------------------------------------------+");
  if (stage == CP_MENU_BOOT) {
    Serial.println("|  START       : Mo thong kenh (RX=GPIO16 -> AWGN -> TX=GPIO17)|");
    Serial.println("|  SIGMA=<0..10>  : Cai dat do lech chuan nhieu (mac dinh 0.5) |");
    Serial.println("|  SNR=<-10..30>  : Cai dat ty so Eb/N0 (dB)                  |");
  } else {
    Serial.println("|  SIGMA=<0..10>  : Doi do lech chuan nhieu (vd: SIGMA=0.5)    |");
    Serial.println("|  SNR=<-10..30>  : Doi Eb/N0 theo dB (vd: SNR=3.0)            |");
    Serial.println("|  STATS          : Xem tong frame, bit, bit loi & BER         |");
    Serial.println("|  RESET          : Xoa bo dem thong ke BER                    |");
    Serial.println("|  [Nhan nut RST tren mach neu muon ngat kenh]                 |");
  }
  Serial.println("+--------------------------------------------------------------+");
}

cp_cmd_t control_panel_poll_line(cp_menu_stage_t stage, cp_result_t *out) {
  for (unsigned i = 0U; i < 64U && Serial.available(); i++) {
    uint8_t c = (uint8_t)Serial.read();
    if (c == '\r' || c == '\n') {
      if (s_cmd_idx > 0U) {
        s_cmd_buf[s_cmd_idx] = '\0';
        s_cmd_idx = 0U;
        Serial.println();

        normalize_cmd(s_cmd_buf);
        double val = 0.0;
        cp_cmd_t cmd = parse_command(s_cmd_buf, stage, &val);
        if (out != nullptr) {
          out->cmd = cmd;
          out->value = val;
          strncpy(out->raw, s_cmd_buf, sizeof(out->raw) - 1U);
          out->raw[sizeof(out->raw) - 1U] = '\0';
        }
        return cmd;
      }
    } else if (c == 0x08U || c == 0x7FU) {
      if (s_cmd_idx > 0U) {
        s_cmd_idx--;
        Serial.print("\b \b");
      }
    } else if (s_cmd_idx < (CMD_BUF_SIZE - 1U)) {
      s_cmd_buf[s_cmd_idx++] = (char)c;
      Serial.write(c);
    }
  }
  return CP_CMD_NONE;
}

