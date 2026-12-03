#include "control_panel.h"

#include <ctype.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>

#define CMD_BUF_SIZE 64U

static const struct device *const s_uart_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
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

static control_panel_t parse_command_string(const char *cmd, cp_menu_stage_t stage) {
  if (stage == CP_MENU_BOOT) {
    return (strcmp(cmd, "START") == 0) ? CP_CMD_START : CP_CMD_ERROR;
  }

  if (strcmp(cmd, "DECODER") == 0) {
    return CP_CMD_DECODER;
  }
  if (strcmp(cmd, "IDLE") == 0 || strcmp(cmd, "START") == 0) {
    return CP_CMD_IDLE;
  }
  return CP_CMD_ERROR;
}

control_panel_status_t control_panel_init(void) {
  if (!device_is_ready(s_uart_dev)) {
    return CP_FALSE;
  }

  uint8_t dummy;
  while (uart_poll_in(s_uart_dev, &dummy) == 0) {
  }
  s_cmd_idx = 0U;
  return CP_TRUE;
}

void control_panel_print_menu(cp_menu_stage_t stage) {
  printk("\n+--------------------------------------------------------------+\n");
  printk("|                 CONTROL PANEL - DANH SACH LENH               |\n");
  printk("+--------------------------------------------------------------+\n");
  if (stage == CP_MENU_BOOT) {
    printk("|  START   : Khoi dong va chuyen sang che do IDLE (nhan UART1) |\n");
  } else {
    printk("|  DECODER : Giai ma frame UART1 da nhan va xuat log           |\n");
    printk("|  IDLE    : Xoa bo dem cho va tiep tuc cho frame UART1        |\n");
  }
  printk("+--------------------------------------------------------------+\n");
}

control_panel_t control_panel_poll_line(cp_menu_stage_t stage, char *out_raw_cmd, size_t max_len) {
  uint8_t c;

  while (uart_poll_in(s_uart_dev, &c) == 0) {
    if (c == '\r' || c == '\n') {
      if (s_cmd_idx > 0U) {
        s_cmd_buf[s_cmd_idx] = '\0';
        s_cmd_idx = 0U;
        printk("\n");

        normalize_cmd(s_cmd_buf);
        if (out_raw_cmd != NULL && max_len > 0U) {
          strncpy(out_raw_cmd, s_cmd_buf, max_len - 1U);
          out_raw_cmd[max_len - 1U] = '\0';
        }
        return parse_command_string(s_cmd_buf, stage);
      }
    } else if (c == 0x08U || c == 0x7FU) {
      if (s_cmd_idx > 0U) {
        s_cmd_idx--;
        printk("\b \b");
      }
    } else if (s_cmd_idx < (CMD_BUF_SIZE - 1U)) {
      s_cmd_buf[s_cmd_idx++] = (char)c;
      printk("%c", c);
    }
  }

  return CP_CMD_NONE;
}

