#ifndef CONTROL_PANEL_H
#define CONTROL_PANEL_H

#include <stddef.h>

typedef enum {
  CP_CMD_NONE = 0,
  CP_CMD_START,
  CP_CMD_IDLE,
  CP_CMD_DECODER,
  CP_CMD_ERROR
} control_panel_t;

typedef enum {
  CP_TRUE = 0,
  CP_FALSE = 1
} control_panel_status_t;

typedef enum {
  CP_MENU_BOOT = 0,
  CP_MENU_IDLE
} cp_menu_stage_t;

control_panel_status_t control_panel_init(void);
void control_panel_print_menu(cp_menu_stage_t stage);
control_panel_t control_panel_poll_line(cp_menu_stage_t stage, char *out_raw_cmd, size_t max_len);

#endif

