# Module 1 — Máy Phát TX Encoder (`firmware/encoder`)

> **Nền tảng:** ESP32-S3, Zephyr RTOS.  
> **Vai trò:** Thu thập `128` mẫu nhiệt độ & độ ẩm từ cảm biến SHT30 → tách thành 2 luồng số nguyên 8-bit (`Temp[128]`, `Humd[128]`) → nén **Canonical Huffman** (`LTTT05`) → mã hóa kênh **Hamming(7,4)** dạng hệ thống (`LTTT06`) → đóng gói frame 16-byte Big-Endian truyền qua `UART1`.

---

## 1. Kiến trúc luồng xử lý

```text
SHT30 (I2C0: GPIO8/GPIO9, 0x44)
   │  Đọc 128 mẫu (chu kỳ 1000 ms, 6 byte/mẫu, không dùng CRC-8)
   ▼
Tách 2 mảng 8-bit tĩnh: temp[128] ([0..255] °C) & humd[128] ([0..100] %RH)
   │  Làm tròn nửa lên: (uint8_t)(val + 0.5f)
   ├──► Luồng TEMP (128 B) ──► Canonical Huffman ──► Hamming(7,4) ──► Frame Seq=1 (stream=0)
   │                                                                          │
   └──► Luồng HUMD (128 B) ──► Canonical Huffman ──► Hamming(7,4) ──► Frame Seq=2 (stream=1)
                                                                              ▼
                                                                 UART1 TX (GPIO17, 115200 bps)
```

---

## 2. Kết nối phần cứng (`firmware/encoder/app.overlay`)

| Giao tiếp | Chân ESP32-S3 #1 | Chân đối tác | Thông số |
| :--- | :---: | :--- | :--- |
| **I²C0 — SHT30** | `GPIO8` (`SDA`), `GPIO9` (`SCL`), `3V3`, `GND` | `SDA`, `SCL`, `VCC`, `GND` | `100 kHz`, địa chỉ `0x44`, pull-up nội bật |
| **UART1 — sang Khối 2** | `GPIO17` (`TX`), `GPIO18` (`RX`), `GND` | `GPIO16` (`RX` Khối 2), `GND` chung | `115200 bps, 8N1, 3.3 V` |
| **Console USB** | `zephyr,console` | PC Serial / `collect_logs.py` | In bảng log, `[CSV_DATA]`, nhận lệnh điều khiển |

---

## 3. Tổ chức mã nguồn (`firmware/encoder/`)

- `src/main.c`: Chỉ gọi `factory_run()`.
- `src/factory.c` & `src/factory.h`: State machine (`START`, `IDLE`, `COLLECT`, `ENCODER`, `TRANSMIT_UART`), dùng vùng nhớ tĩnh `static s_ctx` (BSS), đo thời gian bằng `k_cycle_get_32()`, phát marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.
- `include/sht30_driver/`: Giao tiếp `0x2400` Single-Shot, bỏ qua 2 byte CRC-8 của SHT30 (chỉ giữ kiểm tra lỗi I²C `i2c_errors`).
- `include/huffman_encoder/`: Xây dựng cây Huffman theo tần suất tăng dần (`LTTT05`), chuẩn hóa thành **Canonical Huffman**, tuần tự hóa `Codebook` dài `2 + 2*K` byte (`K` uint16 BE + `K` cặp `(symbol, len)`). Trường hợp chỉ có `K = 1` ký hiệu vẫn gán mã 1-bit `0`.
- `include/hamming74_encoder/`: Mã khối tuyến tính Hamming(7,4) dạng hệ thống $c = [a \mid p_1]$ theo `LTTT06`:
  - Tham số: $l = 7$, $k = 4$ ($M = 16$), $r = l - k = 3$, tỷ số mã $R = k/l = 4/7 \approx 0.5714$, $d_{\min} = 3$ (phát hiện tối đa $2$ bit lỗi, sửa tối đa $1$ bit lỗi).
  - Ma trận sinh $G = [I_4 \mid P]$ (`0x45, 0x27, 0x16, 0x0B`), ma trận kiểm tra $H = [P^T \mid I_3]$ (`0x74, 0x3A, 0x69`), tự kiểm chứng $G \cdot H^T = 0 \pmod 2$.
- `include/control_panel/`: Menu 2 bước qua Serial Console:
  - Ở `IDLE`: chỉ nhận `COLLECT` hoặc `ENCODER`.
  - Sau khi chạy `ENCODER`: chỉ nhận `IDLE` hoặc `TRANSMIT_UART`.
- `include/tx/`: Đóng gói frame gửi qua `uart1` (`uart_poll_out()`) và in chuỗi bit `0`/`1` đã truyền bằng `tx_print_sent_bits()`.
- `include/logger/`: In ma trận 128 mẫu, bảng phân bố xác suất tăng dần, bảng mã Canonical Huffman, các thông số & minh họa 4 khối Hamming(7,4) đầu tiên, và 23 cột `[CSV_DATA]` (chế độ duy nhất `ENCODER`, không CRC-32).

---

## 4. Định dạng Frame UART (`tx.h` / `tx.c`, Big-Endian, MSB-first)

Mỗi frame gồm `[Header 16B] + [Codebook] + [Payload]`:

| Offset | Kích thước | Trường | Ý nghĩa |
| :---: | :---: | :--- | :--- |
| `0..1` | 2 B | `magic` | `0xAA`, `0x55` |
| `2` | 1 B | `mode` | `0` = `ENCODER` |
| `3` | 1 B | `stream` | `0` = `TEMP`, `1` = `HUMD` |
| `4..5` | 2 B | `seq_id` | Số thứ tự frame (`uint16_t` BE) |
| `6..7` | 2 B | `sample_count` | `128` (`uint16_t` BE) |
| `8..9` | 2 B | `codebook_bytes` | `2 + 2*K` byte (`uint16_t` BE) |
| `10..13` | 4 B | `payload_bits` | Số bit Hamming hợp lệ (bội của `7`, `uint32_t` BE) |
| `14..15` | 2 B | `payload_bytes` | `ceil(payload_bits / 8)` (`uint16_t` BE) |

---

## 5. Kết quả thực nghiệm mẫu (`firmware/encoder/results/lo1/`)

- `TEMP`: 1 ký hiệu (`25°C`, `H(T) = 0.0000`) → `128 bit` Huffman (`16 B`) + `4 B` Codebook → `32` khối Hamming (`224 bit = 28 B`) → tổng frame `48 B` (`155 us`).
- `HUMD`: 4 ký hiệu (`53, 54, 55, 56`, `H(RH) = 1.7239`, $\bar{l} = 1.7734$, hiệu suất $\eta = 97.21\%$, `PayR = 4.51x`, `NetR = 3.28x`) → `227 bit` Huffman (`29 B`) + `10 B` Codebook → `57` khối Hamming (`399 bit = 50 B`, dư `1` bit đệm cuối) → tổng frame `76 B` (`128 us`).
- Cả lô `lo1` truyền qua UART1 tổng cộng `48 + 76 = 124 byte` (`~10.8 ms` ở `115200 bps`).

---
