#pragma once

#include <stddef.h>

typedef enum {
  CP_CMD_NONE = 0,
  CP_CMD_START,
  CP_CMD_SET_SIGMA,
  CP_CMD_SET_SNR,
  CP_CMD_STATS,
  CP_CMD_RESET,
  CP_CMD_ERROR
} cp_cmd_t;

typedef enum {
  CP_MENU_BOOT = 0,
  CP_MENU_RUNNING
} cp_menu_stage_t;

typedef struct {
  cp_cmd_t cmd;
  double value;
  char raw[48];
} cp_result_t;

void control_panel_init(void);
void control_panel_print_menu(cp_menu_stage_t stage);
cp_cmd_t control_panel_poll_line(cp_menu_stage_t stage, cp_result_t *out);

