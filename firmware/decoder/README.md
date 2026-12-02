# ESP32-S3 Huffman & Hamming(7,4) Decoder (Zephyr RTOS)

Ứng dụng Zephyr giải mã các frame UART sau kênh AWGN. Firmware đọc dữ liệu frame nhúng trong `src/fixed_uart_frames.h` (mặc định nhúng từ `results/lo2/input/log1.txt`), thực hiện giải mã Hamming(7,4) → Canonical Huffman → ghép cặp 128 mẫu `TEMP` & `HUMD` và xuất kết quả ra UART Console.

## Cấu trúc thư mục

- `src/`: mã nguồn decoder (`decoder_fixed_uart.c`, `fixed_uart_frames.h`)
- `sourcepy/`:
  - `embed_uart_log.py`: trích các frame `[TX_UART]` từ file log để tạo lại `src/fixed_uart_frames.h`
  - `organize_run.py`: lưu input log và output decoder theo từng thư mục `results/loN/`
- `results/`: lưu dữ liệu input/output các lượt chạy (`lo1`–`lo5`) và bảng tổng hợp `summary.csv`
- `CMakeLists.txt`, `prj.conf`, `.clangd`: cấu hình build Zephyr và IDE

## Chạy bằng Docker (từ thư mục gốc `Decoder_and_Encoder`)

```powershell
# 1. Nạp frame từ một log khác vào src/fixed_uart_frames.h (tùy chọn)
DECODER_INPUT=/workspace/firmware/decoder/results/lo3/input/log2.txt docker compose --profile decoder-embed run --rm decoder-embed

# 2. Build firmware Zephyr cho ESP32-S3 (kết quả tại build/decoder/zephyr/zephyr.bin)
docker compose --profile decoder run --rm decoder-build

# 3. Flash và xem Serial Monitor (cần gắn thiết bị USB vào WSL2/Linux)
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-flash run --rm decoder-flash
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-monitor run --rm decoder-monitor
```

## Build cục bộ trên máy (Zephyr terminal)

```powershell
# Cập nhật input (tùy chọn)
python firmware/decoder/sourcepy/embed_uart_log.py --input firmware/decoder/results/lo3/input/log2.txt

# Build firmware
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s firmware/decoder -d build/decoder

# Lưu log lượt chạy mới
python firmware/decoder/sourcepy/organize_run.py --input path/to/input.log --output path/to/decoder.log
```
