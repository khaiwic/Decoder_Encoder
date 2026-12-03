# HỆ THỐNG TRUYỀN THÔNG TIN TRÊN 3 ESP32-S3 SỬ DỤNG CẢM BIẾN SHT30

> **Tài liệu:** README tổng quan kiến trúc dự án (Phiên bản 3.0 — Đồng bộ mã nguồn thực tế).  
> **Môn học:** Lý thuyết Thông tin.  
> **Thành viên:** 03 thành viên (TX — CHANNEL — RX).  
> **Phần cứng:** 03 ESP32-S3, 01 cảm biến nhiệt độ/độ ẩm SHT30 (I²C), dây nối UART, máy tính thu log & Docker.  
---

## 1. Mục tiêu và Bài toán

### 1.1. Bài toán tổng thể
Thiết kế và hiện thực trên phần cứng hệ thống truyền dữ liệu đo **nhiệt độ và độ ẩm từ SHT30** qua ba khối độc lập:

1. **Khối 1 — Máy phát TX (`firmware/encoder`, Zephyr RTOS):** Đọc `128` mẫu từ SHT30 qua I²C → làm tròn thành **2 luồng 8-bit độc lập** (`temp[128]`, `humd[128]`) → nén nguồn **Canonical Huffman** → mã hóa kênh **Hamming(7,4)** dạng hệ thống $c = [a \mid p_1]$ → đóng gói frame 16B Big-Endian truyền qua `UART1`.
2. **Khối 2 — Kênh truyền (`firmware/ESP-Channel`, Arduino Core):** Nhận frame nhị phân từ `Serial1` → giữ nguyên `Header (16 B)`, `Codebook` và bit đệm → mô phỏng **BPSK + nhiễu trắng Gauss cộng (AWGN)** trên các bit payload có nghĩa → quyết định cứng và chuyển tiếp qua `Serial1 TX`.
3. **Khối 3 — Máy thu RX (`firmware/decoder`, Zephyr RTOS):** Giải mã **Hamming(7,4)** (tự sửa tối đa 1 bit lỗi/khối 7-bit) → tái tạo cây **Canonical Huffman** từ `Codebook` → khôi phục `temp_rx[128]`, `humd_rx[128]` kèm kiểm tra bit đệm cuối → ghép cặp theo chỉ số và thống kê `min / avg / max`.

### 1.2. Tiêu chí học thuật
- Phân biệt rõ **mã hóa nguồn** (loại bỏ dư thừa thống kê bằng Canonical Huffman) và **mã hóa kênh** (thêm bit chẵn lẻ có cấu trúc bằng Hamming(7,4) để chống nhiễu).
- Chứng minh bằng số liệu thực nghiệm sự khác biệt giữa **tỷ lệ nén Payload (`PayR`)** và **tỷ lệ nén toàn phần có kèm Codebook (`NetR`)**, cũng như hiện tượng trượt đồng bộ (Error Propagation) của Huffman khi mất khả năng sửa lỗi.
- Đối chiếu mô hình kênh **BPSK + AWGN** ($\mathrm{BER} = Q(1/\sigma)$) và khả năng sửa lỗi đơn của Hamming(7,4) trên dữ liệu SHT30 thật.

---

## 2. Kiến trúc hệ thống & Kết nối phần cứng

```text
 KHỐI 1: TX (firmware/encoder)        KHỐI 2: CHANNEL (ESP-Channel)       KHỐI 3: RX (firmware/decoder)
 ┌───────────────────────────┐        ┌───────────────────────────┐       ┌───────────────────────────┐
 │ SHT30 (I2C0: GPIO8/9)     │        │ Serial1 RX (GPIO16)       │       │ fixed_uart_frames.h       │
 │   └─► Temp[128], Humd[128]│        │   └─► Parser 0xAA 0x55    │       │   (từ log TX_UART)        │
 │ Canonical Huffman (LTTT05)│ UART1  │ Giữ Header/Codebook/Pad   │Serial1│ hamming74_decode()        │
 │ Hamming(7,4) c=[a|p1]     │───────►│ BPSK + AWGN (Box-Muller)  │──────►│ build_huffman_tree()      │
 │ Header 16B + Tx UART1     │ GPIO17 │ Đếm errors, BER -> TX     │ GPIO17│ huffman_decode()          │
 └───────────────────────────┘        └───────────────────────────┘       │ Ghép cặp & min/avg/max    │
               │                                    │                     └───────────────────────────┘
               ▼                                    ▼                                   │
   collect_logs.py (results/lo<N>/)     [RX_UART]/[TX_UART]/[CHANNEL]       [PAIRED_SAMPLES] / [BATCH]
```

### Đấu nối phần cứng

| Giao thức kết nối | Input_Pin | Output_Pin | Thông số |
| :--- | :--- | :--- | :--- |
| **I²C0 (SHT30 → ESP #1)** | SHT30 `VCC / GND / SDA / SCL` | ESP #1 `3V3 / GND / GPIO8 / GPIO9` | `100 kHz`, địa chỉ `0x44`, pull-up nội |
| **UART Khối 1 → Khối 2** | ESP #1 `GPIO17 (UART1 TX)` | ESP #2 `GPIO16 (Serial1 RX)` | `115200 bps, 8N1, 3.3 V`, chung `GND` |
| **UART Khối 2 → Khối 3 / USB-TTL** | ESP #2 `GPIO17 (Serial1 TX)` | RX của ESP #3 (hoặc `RXD` USB-TTL) | `115200 bps, 8N1, 3.3 V`, chung `GND` |

---

## 3. Đặc tả dữ liệu SHT30 & Chuẩn giao thức Frame UART

### 3.1. Chuyển đổi dữ liệu SHT30 tại Khối 1
- Phát lệnh đo Single-Shot `0x2400`, đọc đủ `6 byte` I²C (`T_MSB, T_LSB, CRC_T, RH_MSB, RH_LSB, CRC_RH`); firmware bỏ qua 2 byte CRC-8 của cảm biến và chỉ kiểm tra lỗi giao tiếp I²C.
- Quy đổi sang nhiệt độ ($^\circ\text{C}$) và độ ẩm ($\%\text{RH}$) theo công thức Sensirion, sau đó làm tròn nửa lên `(uint8_t)(val + 0.5f)` và kẹp giá trị thành **2 luồng 8-bit độc lập** (`1 byte/mẫu`):

$$T_{\text{°C}} = -45 + 175 \cdot \frac{T_{\text{raw}}}{65535} \;\longrightarrow\; \text{temp}[i] \in [0, 255]$$

$$RH_{\%} = 100 \cdot \frac{RH_{\text{raw}}}{65535} \;\longrightarrow\; \text{humd}[i] \in [0, 100]$$

- Mỗi lô gồm $N = 128$ mẫu (chu kỳ `1000 ms`), tổng dung lượng gốc của một lô là `128 B (TEMP) + 128 B (HUMD) = 256 B`.

### 3.2. Cấu trúc Frame UART thống nhất (`[Header 16B] + [Codebook] + [Payload]`)
Tất cả các trường nhiều byte dùng **Big-Endian**; mọi bitstream (`Huffman`, `Hamming(7,4)`) đóng gói **MSB-first**; không chèn thêm trường CRC trên frame UART. Một lô gửi đúng **2 frame** (`stream = 0` cho `TEMP`, `stream = 1` cho `HUMD`):

| Offset | Kích thước | Trường | Giá trị / Ý nghĩa |
| :---: | :---: | :--- | :--- |
| `0..1` | 2 B | `magic` | `0xAA`, `0x55` |
| `2` | 1 B | `mode` | `0` = `ENCODER` (Canonical Huffman + Hamming 7,4) |
| `3` | 1 B | `stream` | `0` = `TEMP`, `1` = `HUMD` |
| `4..5` | 2 B | `seq_id` | Số thứ tự frame (`uint16_t` BE) |
| `6..7` | 2 B | `sample_count` | `128` (`uint16_t` BE) |
| `8..9` | 2 B | `codebook_bytes` | `2 + 2*K` byte (`uint16_t` BE) |
| `10..13` | 4 B | `payload_bits` | Số bit Hamming hợp lệ (`uint32_t` BE, bội của `7`) |
| `14..15` | 2 B | `payload_bytes` | `ceil(payload_bits / 8)` (`uint16_t` BE) |

- **Codebook (`2 + 2*K` byte):** `2 byte` đầu (`uint16_t` BE) ghi `K = used_symbols_count`, theo sau bởi `K` cặp `(symbol, len)` sắp tăng dần theo `(len, symbol)`.
- **Vùng tác động nhiễu tại Khối 2:** Chỉ tác động lên `payload_bits` bit đầu tiên của `Payload`; `Header (16B)`, `Codebook` và các bit đệm căn byte cuối cùng luôn được giữ nguyên.

---

## 4. Cơ sở thuật toán & Công thức đánh giá

### 4.1. Canonical Huffman
- Entropy nguồn $H(X) = -\sum_{i=1}^{K} p(x_i)\log_2 p(x_i)$, độ dài mã trung bình $\bar{l} = \sum_{i=1}^{K} p(x_i) l_i$, hiệu suất $\eta = H(X) / \bar{l}$, thỏa mãn $H(X) \le \bar{l} < H(X) + 1$.
- Tái tạo bảng mã ở cả TX và RX từ cặp `(symbol, len)`: mã đầu tiên bằng `0` (trường hợp đặc biệt $K = 1$ dùng mã 1-bit `0`); các mã sau tính theo `cur_code = (cur_code + 1) << (len_i - len_{i-1})`.

### 4.2. Mã khối tuyến tính Hamming(7,4)
- Dạng hệ thống $c = [a \mid p_1]$ với $l = 7$, $k = 4$ ($M = 16$), $r = 3$, tỷ số mã $R = k/l = 4/7 \approx 0.5714$, $d_{\min} = 3$ (phát hiện $2$ lỗi, sửa $1$ lỗi/từ mã 7-bit):
  - Ma trận sinh $G = [I_4 \mid P]$ (`0x45, 0x27, 0x16, 0x0B`).
  - Ma trận kiểm tra $H = [P^T \mid I_3]$ (`0x74, 0x3A, 0x69`), thỏa mãn $G \cdot H^T = 0 \pmod 2$.
- Xác suất một từ mã 7-bit chịu $\ge 2$ lỗi độc lập (vượt ngưỡng sửa lỗi đơn):

$$P_{\ge 2} = 1 - (1 - p)^7 - 7p(1 - p)^6$$

### 4.3. Mô phỏng Kênh BPSK + AWGN 
- Ánh xạ từng bit payload `0 -> -1.0`, `1 -> +1.0`; cộng nhiễu Gauss $n \sim \mathcal{N}(0, \sigma^2)$ sinh bằng biến đổi **Box–Muller** (`esp_random()` trên ESP32-S3); quyết định cứng $y \ge 0 \Rightarrow 1$, $y < 0 \Rightarrow 0$.
- BER lý thuyết trước giải mã:

$$\mathrm{BER}_{\text{th}}(\sigma) = Q\!\left(\frac{1}{\sigma}\right) = \frac{1}{2}\operatorname{erfc}\!\left(\frac{1}{\sqrt{2}\,\sigma}\right) \quad \Longrightarrow \quad \sigma \in \{0,\; 0.3,\; 0.5,\; 1.0\} \leftrightarrow \{0\%,\; 0.043\%,\; 2.275\%,\; 15.866\%\}$$

---

## 5. Phân công nhiệm vụ & Sản phẩm thực tế

| Khối | Thành viên |Mã sinh viên| Thư mục & Thành phần chính | Trạng thái |
| :--- | :--- | :--- | :--- | :--- |
| **Khối 1 — TX** | Dương Quang Khải |B24DCDT152| `firmware/encoder/`| Hoàn thiện |
| **Khối 2 — CHANNEL** | Nguyễn Quang Trung |B24DCDT273| `firmware/ESP-Channel/`| Hoàn thiện |
| **Khối 3 — RX** | Trần Hải Nam |B24DCDT210| `firmware/decoder/`| Hoàn thiện |

---

## 6. Kết quả thực nghiệm tiêu biểu

### 6.1. Kết quả nén & mã hóa tại Khối 1 (`firmware/encoder/results/lo1/`)
- **Luồng `TEMP` (`128 B`):** `K = 1` (`25°C`, `H(T) = 0.0000`) → `128 bit` Huffman (`16 B`) + `4 B` Codebook → `224 bit` Hamming (`28 B`) → tổng frame `48 B` (`155 us`).
- **Luồng `HUMD` (`128 B`):** `K = 4` (`53, 54, 55, 56`, `H(RH) = 1.7239`, $\bar{l} = 1.7734$, $\eta = 97.21\%$, `PayR = 4.51x`, `NetR = 3.28x`) → `227 bit` Huffman (`29 B`) + `10 B` Codebook → `399 bit` Hamming (`50 B`) → tổng frame `76 B` (`128 us`).
- **Tổng cả lô qua UART1:** `48 + 76 = 124 byte` (`~10.8 ms` ở `115200 bps`), tổng thời gian mã hóa `283 us`.

### 6.2. Kết quả giải mã sau kênh AWGN tại Khối 3 (`firmware/decoder/results/summary.csv`)
- `lo1` (`channel_result.txt`): `RECOVERED_WITH_CODEBOOK` — khôi phục `128/128` mẫu `TEMP`.
- `lo2` (`log1.txt`): `PARTIAL` — `TEMP` đủ `128/128`; `HUMD` dừng ở `126/128` (minh họa rõ lỗi trượt đồng bộ Huffman khi kênh gây $\ge 2$ bit lỗi trên một khối Hamming).
- `lo3` (`log2.txt`): `OK` — cả `TEMP` và `HUMD` giải mã thành công `128/128`, in bảng ghép cặp `[PAIRED_SAMPLES]`.
- `lo4` (`log3.txt`): `HUMD_PADDING_ERROR` — `HUMD` đọc đủ `128` ký hiệu nhưng kiểm tra bit đệm cuối thất bại.
- `lo5` (`log4.txt`): `EMPTY` — xử lý an toàn khi file input rỗng.

---

## 7. Cấu trúc thư mục thực tế của Repository (`Decoder_and_Encoder`)

```text
Decoder_and_Encoder/
├── .gitignore                        # Loại trừ build/, .pio/, .cache/, __pycache__/
├── .dockerignore
├── .clang-format                     # LLVM style, ColumnLimit: 0
├── .vscode/tasks.json                # Build task Zephyr cho encoder & decoder
├── Dockerfile                        # Multi-stage: zephyr-builder, log-collector, arduino-builder
├── docker-compose.yml                # 12 service dùng YAML anchors (x-zephyr, x-arduino)
├── Tutorial.md                       # Hướng dẫn build, flash, Serial & Docker chi tiết 3 module
├── Documents/
│   ├── Order_decoder.md              # Đặc tả giao thức & yêu cầu mở rộng live UART1 cho RX
│   ├── Report/                       # Kết quả báo cáo & sơ đồ
│   └── drive-download-.../           # Giáo trình LTTT01..LTTT06
├── Notebook/
│   ├── README.md                     # Tài liệu tổng quan dự án (file này)
│   ├── README_Module_1.md            # Chi tiết Khối 1 (TX Encoder)
│   ├── README_Module_2.md            # Chi tiết Khối 2 (ESP-Channel AWGN)
│   ├── README_Module_3.md            # Chi tiết Khối 3 (RX Decoder)
│   ├── Huffman_Description.md        # Đặc tả thuật toán Canonical Huffman
│   └── CRC_8.md                      # Ghi chú tham khảo lịch sử
└── firmware/
    ├── encoder/                      # Khối 1 (Zephyr RTOS) + sourcepy/collect_logs.py + results/lo1..lo4
    ├── ESP-Channel/                  # Khối 2 (Arduino Core / PlatformIO) + test/channel_core_test.cpp
    └── decoder/                      # Khối 3 (Zephyr RTOS) + sourcepy/ + results/lo1..lo5
```

---

## 8. Checklist nghiệm thu & Kịch bản Demo

### Checklist trạng thái
- [x] Khối 1 đọc SHT30 128 mẫu tách 2 luồng 8-bit, chạy Canonical Huffman + Hamming(7,4) và phát chuẩn frame 16B qua `UART1`.
- [x] Khối 2 nhận `Serial1` (`0xAA 0x55`), mô phỏng BPSK + AWGN với `sigma=0..10`, có unit test C++ đối chiếu log thực tế (`channel_core_test.cpp`).
- [x] Khối 3 giải mã Hamming(7,4) + Canonical Huffman, ghép cặp 128 mẫu và ghi nhận đủ các ca `OK`, `PARTIAL`, `HUMD_PADDING_ERROR`, `EMPTY`.
- [x] Hoàn thiện môi trường Docker (`zephyr-builder`, `arduino-builder`, `log-collector`) và tài liệu hướng dẫn [Tutorial.md](file:///C:/Users/ADMIN/Documents/Decoder_and_Encoder/Tutorial.md).
- [ ] Tích hợp nhận UART1 trực tiếp thời gian thực trên `firmware/decoder` để demo nối dây 3 ESP32-S3 liên hoàn không qua trung gian file log.
- [ ] Bổ sung bộ đồ thị tổng hợp BER theo nhiều mức $\sigma$ cho báo cáo cuối kỳ.

### Kịch bản demo 5–8 phút
1. **Giới thiệu phần cứng & giao thức:** SHT30 I²C tại Khối 1, dây UART `GPIO17 -> GPIO16` sang Khối 2, cấu trúc frame 16B `0xAA 0x55` không CRC.
2. **Chạy Khối 1 (`collect_logs.py`):** Gõ `COLLECT` (thu 128 mẫu) → `ENCODER` (xem Entropy, Canonical Huffman, Hamming `G/H`, `[CSV_DATA]`) → `TRANSMIT_UART` (phát 2 frame sang Khối 2).
3. **Thử kênh AWGN trên Khối 2:** Thử lần lượt `sigma=0` (`errors=0`), `sigma=0.3` / `0.5` (có lỗi đơn rải rác), `sigma=1` (lỗi dày hơn) và xem `stats`.
4. **Giải mã & phân tích tại Khối 3:** Chạy `embed_uart_log.py` / `decoder` trên các log thu được (`lo2` vs `lo3`) để chỉ ra khả năng tự sửa 1 lỗi/khối của Hamming(7,4) và hiện tượng mất đồng bộ Huffman khi nhiễu vượt ngưỡng.

---

## 9. Tài liệu tham khảo kỹ thuật
- **Sensirion — Datasheet SHT3x-DIS:** <https://sensirion.com/media/documents/213E6A3B/63A5A569/Datasheet_SHT3x_DIS.pdf>
- **Giáo trình môn học (`Documents/drive-download-20260815T074908Z-1-001/`):** `LTTT05SCodeVer2022a.pdf` (Source Coding / Huffman) và `LTTT06CCodeBlkCodeVer2022a.pdf` (Linear Block Codes / Hamming).
- **Box–Muller & BER BPSK trong AWGN:** <https://mathworld.wolfram.com/Box-MullerTransformation.html> · <https://www.mathworks.com/help/comm/ug/analytical-expressions-used-in-berawgn-function-and-bit-error-rate-analysis-app.html>
