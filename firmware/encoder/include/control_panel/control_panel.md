# Readme control_panel

## Cac che do cua control_panel: `control_panel_t`

- **IDLE**
- **START**
- **COLLECT**
- **ENCODER**
- **TRANSMIT_UART**
- **ERROR**

## Tinh trang cua control_panel: `control_panel_status_t`

- **CP_TRUE**
- **CP_FALSE**
- **CP_LAG**

## Functions

- `control_panel_init(void)`
- `control_panel_print_menu(cp_menu_stage_t stage)`
- `read_serial_line(cp_menu_stage_t stage, char *out_raw_cmd, size_t max_len)`


- `control_panel_init(void)`
- `control_panel_print_menu(cp_menu_stage_t stage)`
- `read_serial_line(cp_menu_stage_t stage, char *out_raw_cmd, size_t max_len)`