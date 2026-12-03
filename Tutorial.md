# Hướng dẫn Xây dựng, Nạp Firmware và Vận hành Hệ thống 3 Khối ESP32-S3

Tài liệu này tổng hợp hướng dẫn chi tiết cho từng module trong `firmware/`:
1. **Khối 1 — TX Encoder (`firmware/encoder`)**: Zephyr RTOS (`esp32s3_devkitc/esp32s3/procpu`)
2. **Khối 2 — Kênh truyền AWGN (`firmware/ESP-Channel`)**: Arduino Core / PlatformIO (`esp32-s3-devkitm-1` / `esp32-s3-devkitc-1`)
3. **Khối 3 — RX Decoder (`firmware/decoder`)**: Zephyr RTOS (`esp32s3_devkitc/esp32s3/procpu`)

---

## Phần 0 — Tổng quan hệ thống, Chuẩn bị Container & Tìm cổng Serial

### 1. Sơ đồ tổng quan & Đấu nối UART liên khối (`115200 bps, 8N1, 3.3V`)

| Khối | Thư mục | Nền tảng | Board mặc định | Vai trò chính |
| :--- | :--- | :--- | :--- | :--- |
| **Khối 1 (TX)** | `firmware/encoder` | Zephyr RTOS | `esp32s3_devkitc/esp32s3/procpu` | Đọc 128 mẫu SHT30, mã hóa Canonical Huffman + Hamming(7,4), phát frame qua UART1 |
| **Khối 2 (Channel)** | `firmware/ESP-Channel` | Arduino Core (PlatformIO) | `esp32-s3-devkitm-1` | Nhận frame nhị phân qua Serial1, mô phỏng BPSK + AWGN trên payload, chuyển tiếp |
| **Khối 3 (RX)** | `firmware/decoder` | Zephyr RTOS | `esp32s3_devkitc/esp32s3/procpu` | Nhận frame qua UART1 (`GPIO18`), sửa lỗi Hamming(7,4) → giải mã Canonical Huffman theo lệnh `START` → `IDLE` → `DECODER` |

Đấu nối dây UART liên thông giữa 3 khối:

```text
ESP Khối 1 (Encoder)              ESP Khối 2 (ESP-Channel)          ESP Khối 3 (Decoder)
GPIO17 (UART1 TX) --------------> GPIO16 (Serial1 RX)
                                  GPIO17 (Serial1 TX) ------------> GPIO18 (UART1 RX)
GND ----------------------------  GND ----------------------------- GND
```

> **Lưu ý an toàn:** Luôn nối chung `GND` giữa các board; chỉ dùng mức logic **3.3 V** trên các chân GPIO ESP32-S3.

---

### 2. Tìm thiết bị Serial (`/dev/ttyACM*` / `/dev/ttyUSB*`)

Chạy trên máy host Linux hoặc bên trong container (`zephyr-dev-shell` / `esp-channel-shell`) để kiểm tra cổng USB của các board ESP32-S3:

```bash
ls -l /dev/ttyACM* /dev/ttyUSB*
ls -l /dev/serial/by-path/
dmesg | grep -E "ttyACM|ttyUSB" | tail -n 10
```

---

### 3. Khởi chạy & Thao tác Docker Container trên Antigravity IDE / Linux

| Vị trí terminal | Dấu nhắc điển hình | Lệnh chạy được |
| :--- | :--- | :--- |
| **Máy Host** (Terminal IDE) | `user@host:~/Decoder_Encoder-main$` | `docker`, `docker compose`, `lsusb`, `dmesg` |
| **Container Zephyr** (Khối 1 & 3) | `root@<id>:/workspace#` | `west build`, `west flash`, `west espressif monitor`, `ls /dev/ttyACM*` |
| **Container PlatformIO** (Khối 2) | `root@<id>:/workspace/firmware/ESP-Channel#` | `pio run`, `pio device monitor`, `ls /dev/ttyACM*` |

> **Lưu ý quan trọng:** Luôn chạy các lệnh `docker compose ...` ở **terminal máy host** (mở trong Antigravity IDE bằng ``Ctrl + ` ``), **không** chạy lồng bên trong container đang mở.

- **Khởi chạy container Zephyr (`zephyr-dev-shell`) cho Khối 1 & Khối 3** (đã gắn sẵn `/workspace` và `/dev:/dev`, `privileged: true`):

```bash
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash

# Dừng container khi xong việc:
docker compose --profile dev down
```

- **Khởi chạy container PlatformIO / Arduino (`esp-channel-shell`) cho Khối 2 (`firmware/ESP-Channel`):**

```bash
docker compose --profile channel-dev up -d channel-shell
docker exec -it esp-channel-shell bash

# Dừng container khi xong việc:
docker compose --profile channel-dev down
```

- **Thao tác trên Antigravity IDE / VS Code:**
  - **Cách 1 (khuyên dùng):** Mở terminal tích hợp (``Ctrl + ` ``) và chạy các lệnh Docker ở trên.
  - **Cách 2 (Attach toàn bộ IDE vào container):** Cài extension **Dev Containers**, khởi chạy `dev-shell` (hoặc `channel-shell`), nhấn `Ctrl + Shift + P` → **Dev Containers: Attach to Running Container...** → chọn `/zephyr-dev-shell` (hoặc `/esp-channel-shell`) → mở thư mục `/workspace`.

- **Xử lý nhanh sự cố hay gặp:**
  - **Lỗi `ninja: error: loading 'build.ninja': No such file or directory`:** Thường xảy ra khi `build/encoder` hoặc `build/decoder` bị lỗi CMake giữa chừng rồi chạy lại với `-p auto`. Khắc phục bằng cách build sạch với `-p always` (`west build -p always ...`) hoặc xóa thư mục build bên trong container (`rm -rf /workspace/build/encoder`).
  - **Quyền `root` trên thư mục `build/` (Linux host):** Container chạy với quyền `root` nên `build/encoder` và `build/decoder` sẽ thuộc sở hữu `root:root`. Nếu cần xóa từ máy host, dùng `sudo rm -rf build/encoder` (hoặc xóa trực tiếp bên trong container).
  - **Phân biệt chữ hoa/thường trên Linux/Docker:** Tên thư mục/file (ví dụ `firmware/encoder/include/tx`) phải khớp chính xác chữ hoa/thường như khai báo trong `CMakeLists.txt`.
  - **Lỗi `could not find build configuration` khi chạy `west espressif monitor`:** Khác với `west build -d` hay `west flash -d`, lệnh `west espressif monitor` **không** hỗ trợ cờ `-d <thư mục build>` (`-d` là cờ bật address decoding). Cần `cd` vào đúng thư mục `build/encoder` hoặc `build/decoder` rồi mới chạy `west espressif monitor -p /dev/ttyACM0 -b 115200`.
  - Luôn nhấn `Ctrl + C` tắt Serial Monitor / `collect_logs.py` **trước** khi rút cáp USB để tránh Linux nhảy sang `/dev/ttyACM1`.
  - Nếu gặp `Permission denied` với `/dev/ttyACM0` trên Linux host: `sudo chmod 666 /dev/ttyACM0` (hoặc `sudo usermod -aG dialout $USER`).
  - Nếu `esptool` kẹt ở `Connecting....`, giữ nút **BOOT**, bấm nhả **RST/EN**, rồi thả **BOOT** trước khi flash lại.

---

## Phần 1 — Tutorial Module 1: Khối Phát TX Encoder (`firmware/encoder`)

### 1. Đấu nối phần cứng

Theo [app.overlay](firmware/encoder/app.overlay):

#### Cảm biến SHT30 qua I²C (`i2c0`, 100 kHz, địa chỉ `0x44`)

| Chân SHT30 | Chân ESP32-S3 | Ghi chú |
| :---: | :---: | :--- |
| **VCC / VIN** | **3V3** | Nguồn 3.3 V |
| **GND** | **GND** | Nối mass chung |
| **SDA** | **GPIO8** | Dữ liệu I²C (`i2c0`) |
| **SCL** | **GPIO9** | Xung nhịp I²C (`i2c0`) |

#### Giao tiếp UART1 (`uart1`, `115200 bps`)

| Chân ESP32-S3 #1 | Chức năng | Kết nối |
| :---: | :--- | :--- |
| **GPIO17** | `UART1 TX` | Nối vào `GPIO16 (RX)` của Khối 2 (`ESP-Channel`) |
| **GPIO18** | `UART1 RX` | Dự phòng |
| **GND** | `GND` | Nối mass chung |

---

### 2. Kiến trúc mã nguồn `firmware/encoder`

- `src/main.c` & `src/factory.c`: State machine điều phối các trạng thái `IDLE`, `COLLECT`, `ENCODER`, `TRANSMIT_UART`.
- `include/sht30_driver/`: Đọc Single-Shot `0x2400` (6 byte I²C, không dùng CRC-8), làm tròn nhiệt độ/độ ẩm thành số nguyên dương 8-bit vào `temp[128]` (`[0, 255]`) và `humd[128]` (`[0, 100]`).
- `include/huffman_encoder/`: Nén Canonical Huffman độc lập cho từng luồng 128 byte (`LTTT05`), sinh `Codebook` (`2 + 2*K` byte).
- `include/hamming74_encoder/`: Mã hóa khối tuyến tính Hamming(7,4) dạng hệ thống $c = [a \mid p_1]$ theo `LTTT06` ($l=7, k=4, r=3, R=4/7, d_{\min}=3$).
- `include/control_panel/`: Nhận lệnh Serial 2 bước (`COLLECT | ENCODER` → `IDLE | TRANSMIT_UART`).
- `include/tx/`: Đóng gói frame `[Header 16B (0xAA 0x55)] + [Codebook] + [Payload]` gửi qua `uart1` (`GPIO17`) và in toàn bộ chuỗi bit `0`/`1` ra Serial Console.
- `include/logger/`: In ma trận 128 mẫu, bảng xác suất tăng dần, bảng mã Huffman, tham số & bước Hamming(7,4), các dòng `[CSV_DATA]` và marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.

---

### 3. Build, Flash & Thu log 2 chiều trong Container

#### Build & Flash bằng container `zephyr-dev-shell`

*(Lưu ý: `docker-compose.yml` không tách service `encoder-flash` riêng, nên toàn bộ build/flash/monitor Khối 1 thực hiện trực tiếp bên trong `zephyr-dev-shell`.)*

```bash
# Từ terminal máy host, mở shell container (nếu chưa bật):
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash

# Bên trong container (/workspace):
# 1. Build firmware Encoder (nếu lỗi thiếu build.ninja, đổi -p auto thành -p always):
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s /workspace/firmware/encoder -d /workspace/build/encoder

# 2. Kiểm tra cổng USB ESP32-S3 #1 đã nhận trong container:
ls -l /dev/ttyACM* /dev/ttyUSB*

# 3. Flash xuống ESP32-S3 #1 (thay /dev/ttyACM0 bằng đúng cổng vừa thấy):
west flash -d /workspace/build/encoder --esp-device /dev/ttyACM0
```

*(Hoặc chỉ build nhanh 1 lần từ terminal host: `docker compose run --rm encoder-build`.)*

#### Đọc Serial Monitor & Lưu log theo lô

> **Lưu ý:** Không mở `west espressif monitor` cùng lúc với `collect_logs.py` trên cùng một cổng `/dev/ttyACM0` (mỗi cổng chỉ mở được bởi một tiến trình).

- **Cách 1 — Chỉ xem Console bằng Zephyr Monitor (trong `zephyr-dev-shell`):**

```bash
cd /workspace/build/encoder && west espressif monitor -p /dev/ttyACM0 -b 115200
```

- **Cách 2 — Khuyên dùng: Chạy `collect_logs.py` (vừa xem & gõ lệnh, vừa tự tách log theo lô):**

```bash
# Từ terminal máy host (dùng container log-collector):
SERIAL_PORT=/dev/ttyACM0 docker compose --profile logs run --rm log-collector

# Hoặc chạy trực tiếp bên trong container zephyr-dev-shell (/workspace):
python /workspace/firmware/encoder/sourcepy/collect_logs.py --port /dev/ttyACM0 --baud 115200

# Hoặc ghi đè lại từ lo1 thay vì nối tiếp số lô hiện có:
python /workspace/firmware/encoder/sourcepy/collect_logs.py --port /dev/ttyACM0 --overwrite
```

---

### 4. Quy trình thao tác & Cấu trúc log đầu ra

Ngay trong terminal `collect_logs.py`, gõ lần lượt các lệnh sau:
1. **`COLLECT`**: Thu thập 128 mẫu SHT30 (`temp[128]`, `humd[128]`), in ma trận mẫu và bảng phân bố xác suất tăng dần.
2. **`ENCODER`**: Chạy Canonical Huffman + Hamming(7,4) cho `TEMP` và `HUMD`, in bảng mã, tham số LTTT06, bitstream và `[CSV_DATA]`.
3. **`TRANSMIT_UART`** *(hoặc `IDLE` để quay lại không gửi)*: Gửi lần lượt 2 frame `Seq=1 (TEMP)` và `Seq=2 (HUMD)` qua `UART1` (`GPIO17`), in chuỗi bit nhị phân đã gửi rồi tự động quay về `IDLE`.

Mỗi lô được tự động lưu thành thư mục riêng trong `firmware/encoder/results/lo<N>/` gồm 3 file:
- `collect.log`: Log thu thập 128 mẫu và bảng phân bố xác suất.
- `encoder.log`: Bảng mã Huffman, tham số/bước Hamming(7,4), bitstream và `[CSV_DATA]`.
- `transmit_uart.log`: Header và toàn bộ chuỗi bit `0`/`1` của 2 frame đã truyền qua `UART1`.

#### Giải thích 23 cột `[CSV_DATA]` (trong `encoder.log`)

| Cột | Ý nghĩa |
| :--- | :--- |
| `seq_id` | Số thứ tự bản ghi log |
| `batch_id` | Số thứ tự lô mẫu SHT30 (`1, 2, ...`) |
| `mode` | Chế độ mã hóa duy nhất: `ENCODER` |
| `stream` | Luồng dữ liệu: `TEMP`, `HUMD`, hoặc `TOTAL` |
| `valid_samples` | Số mẫu đọc hợp lệ trong lô ($N = 128$) |
| `dropped_samples` | Số lần lỗi giao tiếp I²C trong khi thu lô |
| `avg_temp_c` | Nhiệt độ trung bình ($^{\circ}\text{C}$) |
| `avg_rh_pct` | Độ ẩm trung bình ($\%\text{RH}$) |
| `raw_bytes` | Kích thước 8-bit trước nén (`128` B cho `TEMP`/`HUMD`, `256` B cho `TOTAL`) |
| `entropy` | Entropy nguồn $H(X)$ (bit/ký hiệu) |
| `avg_code_len` | Độ dài từ mã Huffman trung bình $\bar{l}$ (bit/ký hiệu) |
| `efficiency` | Hiệu suất mã hóa nguồn $\eta = H(X) / \bar{l}$ |
| `huff_symbols` | Số ký hiệu phân biệt trong `Codebook` |
| `codebook_bytes` | Kích thước `Codebook` tuần tự hóa (`2 + 2*K` byte) |
| `huff_bits` | Số bit hợp lệ của bitstream Huffman |
| `huff_bytes` | Số byte đóng gói của bitstream Huffman |
| `payload_ratio` | Tỷ lệ nén payload Huffman: $\frac{\text{raw\_bytes} \times 8}{\text{huff\_bits}}$ |
| `net_ratio` | Tỷ lệ nén toàn phần (tính cả Codebook): $\frac{\text{raw\_bytes}}{\text{huff\_bytes} + \text{codebook\_bytes}}$ |
| `ham_bits` | Tổng số bit đầu ra sau Hamming(7,4) |
| `ham_bytes` | Số byte đóng gói của bitstream Hamming(7,4) |
| `ham_rate` | Tỷ số mã kênh Hamming(7,4) thực tế ($R \approx 0.5714$) |
| `encode_us` | Thời gian mã hóa trên ESP32-S3 (micro-giây) |
| `status` | Trạng thái (`OK` hoặc `ERR`) |

---

## Phần 2 — Tutorial Module 2: Khối Kênh Truyền AWGN (`firmware/ESP-Channel`)

### 1. Nguyên lý & Đấu nối phần cứng

Module dùng **PlatformIO (Arduino Core `espressif32`)**, nhận frame nhị phân trên `Serial1`, ánh xạ từng bit `payload_bits` theo BPSK (`0 -> -1`, `1 -> +1`), cộng nhiễu Gauss $n \sim \mathcal{N}(0, \sigma^2)$ bằng phép biến đổi Box–Muller (sử dụng `esp_random()`), quyết định cứng rồi phát tiếp sang Khối 3. Header `16 B`, `Codebook` và bit đệm ở byte cuối được giữ nguyên.

| Chân ESP32-S3 #2 (`ESP-Channel`) | Chức năng | Kết nối |
| :---: | :--- | :--- |
| **GPIO16** | `Serial1 RX` | Nối vào `GPIO17 (UART1 TX)` của Khối 1 (hoặc TXD của USB-TTL) |
| **GPIO17** | `Serial1 TX` | Nối vào UART RX của Khối 3 (hoặc RXD của USB-TTL) |
| **GND** | `GND` | Nối mass chung |

> Mặc định đã bật sẵn `-DARDUINO_USB_CDC_ON_BOOT=1` trong [platformio.ini](firmware/ESP-Channel/platformio.ini) để xem `Serial` trực tiếp qua cổng USB-C (`/dev/ttyACM*`).

---

### 2. Kiến trúc mã nguồn `firmware/ESP-Channel`

- `platformio.ini`: Environment mặc định `esp32-s3-devkitm-1` và môi trường mở rộng `esp32-s3-devkitc-1` (`framework = arduino`, `115200` baud, bật USB CDC).
- `src/main.cpp` & `src/factory.h` / `src/factory.cpp`: State machine điều phối `WAIT_START` → `START` (thông kênh liên tục, nhận `Serial1`, cộng nhiễu AWGN và chuyển tiếp sang Khối 3; ấn nút **RST** trên mạch nếu muốn ngắt kênh).
- `lib/channel_core/`: Parser frame trượt đồng bộ `0xAA 0x55` (`HEADER_BYTES = 16`, `MAX_CODEBOOK_BYTES = 514`, `MAX_PAYLOAD_BYTES = 1024`), mô phỏng BPSK + AWGN (`Box–Muller`) và tính SNR / BER lý thuyết.
- `lib/control_panel/`: Nhận lệnh Serial Console non-blocking (`START`, `SIGMA=<0..10>`, `SNR=<-10..30>`, `STATS`, `RESET`).
- `lib/logger/`: In banner, `[RX_UART]`, `[TX_UART]`, `[CHANNEL]`, thống kê `[STATS]`, `[CSV_DATA]` và marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.
- `sourcepy/collect_logs.py`: Thu thập Serial 2 chiều và tự động tách lưu theo lô vào `firmware/ESP-Channel/results/lo<N>/channel.log`.

---

### 3. Build, Flash & Thu log 2 chiều trong Container

Module 2 dùng container `arduino-builder` riêng (đã cài sẵn PlatformIO và Arduino Core). Lần đầu chạy, Docker sẽ tự build image `decoder-encoder/arduino-builder:latest`.

> **Lưu ý:** Chạy các lệnh `docker compose` bên dưới tại **terminal máy host** (không chạy bên trong `zephyr-dev-shell`).

#### Cách A — Mở shell tương tác trong container (`esp-channel-shell`)

```bash
# Từ terminal máy host:
docker compose --profile channel-dev up -d channel-shell
docker exec -it esp-channel-shell bash

# Bên trong container (/workspace/firmware/ESP-Channel):
ls -l /dev/ttyACM* /dev/ttyUSB*

# Build & Flash (board mặc định esp32-s3-devkitm-1):
pio run
pio run --target upload --upload-port /dev/ttyACM0

# Hoặc nếu dùng board esp32-s3-devkitc-1:
pio run -e esp32-s3-devkitc-1 --target upload --upload-port /dev/ttyACM0

# Mở Serial Monitor (115200, LF):
pio device monitor --port /dev/ttyACM0 --baud 115200
```

#### Cách B — Chạy từng lệnh Docker Compose 1-lần (từ terminal máy host)

```bash
# Kiểm tra cổng USB của board ESP32-S3 #2 (thay /dev/ttyACM0 bằng /dev/ttyUSB0 nếu cần)
ls -l /dev/ttyACM* /dev/ttyUSB*

# Build & nạp firmware
docker compose --profile channel run --rm channel-build
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-flash run --rm channel-upload

# Mở Serial Monitor hoặc dùng collect_logs.py (tự lưu results/lo<N>/channel.log):
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-monitor run --rm channel-monitor
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-logs run --rm channel-log-collector
```

---

### 4. Lệnh điều khiển Serial & Cấu trúc log đầu ra

Ngay khi nạp xong, kênh ở trạng thái chờ (chưa truyền qua). Gõ lệnh trên Serial Monitor / `collect_logs.py`:

| Lệnh | Ý nghĩa | BER lý thuyết BPSK |
| :--- | :--- | :--- |
| `START` | **Thông kênh**: bắt đầu nhận frame từ Khối 1 (`GPIO16`), cộng nhiễu AWGN và đẩy sang Khối 3 (`GPIO17`) | — |
| `SIGMA=0` | Tắt nhiễu, truyền nguyên vẹn để kiểm tra kết nối | `0%` |
| `SIGMA=0.3` | Nhiễu nhẹ ($\sigma = 0.3$, $\text{SNR} \approx 7.45\text{ dB}$) | $\approx 0.043\%$ |
| `SIGMA=0.5` | Giá trị mặc định `DEFAULT_SIGMA = 0.5` ($\text{SNR} \approx 3.01\text{ dB}$) | $\approx 2.275\%$ |
| `SIGMA=1` | Nhiễu mạnh ($\sigma = 1.0$, $\text{SNR} \approx -3.01\text{ dB}$) | $\approx 15.866\%$ |
| `SNR=<dB>` | Cài mức nhiễu theo tỷ số $E_b/N_0$ trong khoảng `[-10, 30]` dB (tự quy đổi ra $\sigma$) | Tự tính |
| `STATS` | In tổng số frame, tổng số bit, tổng bit lỗi và BER cộng dồn | — |
| `RESET` | Đặt lại bộ đếm thống kê `STATS` về `0` | — |

*(Để ngắt kênh và quay về trạng thái chờ ban đầu, ấn nút **RST** trên board ESP32-S3 #2.)*

Mỗi lần chuyển tiếp gói, console sẽ in đủ:
- `[STATE: RECEIVE_UART]` & `[RX_UART]` + chuỗi bit `0`/`1` gốc vừa nhận.
- `[STATE: TRANSMIT_UART]` & `[TX_UART]` + chuỗi bit `0`/`1` sau khi qua nhiễu AWGN.
- `[CHANNEL] seq=... mode=... stream=... bits=... model=AWGN sigma=... snr_db=... errors=... BER=... (theory=...)` và `[CSV_DATA]`.

---

## Phần 3 — Tutorial Module 3: Khối Thu RX Decoder (`firmware/decoder`)

### 1. Đấu nối phần cứng & Kiến trúc mã nguồn `firmware/decoder`

Theo [app.overlay](firmware/decoder/app.overlay), Khối 3 sử dụng `uart1` (`115200 bps`):

| Chân ESP32-S3 #3 (`Decoder`) | Chức năng | Kết nối |
| :---: | :--- | :--- |
| **GPIO18** | `UART1 RX` | Nối vào `GPIO17 (Serial1 TX)` của Khối 2 (`ESP-Channel`) hoặc `GPIO17 (UART1 TX)` của Khối 1 |
| **GPIO17** | `UART1 TX` | Dự phòng |
| **GND** | `GND` | Nối mass chung |

Cấu trúc mã nguồn theo từng module (tương tự Khối 1):
- `src/main.c` & `src/factory.c`: State machine điều phối trạng thái chờ khởi động → `IDLE` (lắng nghe UART1) → `DECODER` (giải mã & xuất log).
- `include/control_panel/`: Nhận lệnh Serial Console (`START`, `DECODER`, `IDLE`) ở chế độ non-blocking để không mất byte UART1.
- `include/rx/`: Driver ngắt UART1 (`GPIO18`) + ring buffer bắt đồng bộ frame `0xAA 0x55` (`Header 16B + Codebook + Payload`).
- `include/hamming74_decoder/`: Tính syndrome $s = r \cdot H^T \pmod 2$, sửa lỗi 1 bit trên từng từ mã 7 bit và tách nibble 4 bit.
- `include/huffman_decoder/`: Tái tạo bảng Canonical Huffman từ `Codebook` và giải mã ra `temp_rx[]` / `humd_rx[]` đúng `128` mẫu.
- `include/logger/`: In kết quả Hamming(7,4), bảng mã Canonical Huffman, ma trận 128 mẫu khôi phục, bảng phân bố xác suất, danh sách `[PAIRED_SAMPLES]`, `[CSV_DATA]` và marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.
- `sourcepy/collect_logs.py`: Thu thập Serial 2 chiều và tự động tách lưu thành `results/lo<N>/receive_uart.log` & `decoder.log`.

---

### 2. Build, Flash & Thu log 2 chiều trong Container

#### Cách A — Build, Flash & Chạy trong Container (`zephyr-dev-shell`) *(Khuyên dùng)*

1. **Từ terminal máy host**, khởi chạy và vào shell container Zephyr (nếu chưa bật):

```bash
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash
```

2. **Bên trong container** (`root@<id>:/workspace#`):

```bash
# 1. Build firmware Decoder (nếu lỗi thiếu build.ninja, đổi -p auto thành -p always):
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s /workspace/firmware/decoder -d /workspace/build/decoder

# 2. Kiểm tra cổng USB ESP32-S3 #3 đã nhận trong container:
ls -l /dev/ttyACM* /dev/ttyUSB*

# 3. Flash firmware xuống ESP32-S3 #3 (thay /dev/ttyACM0 bằng đúng cổng vừa thấy):
west flash -d /workspace/build/decoder --esp-device /dev/ttyACM0
```

3. **Mở Serial & Lưu log theo lô:**

- **Cách 1 — Chỉ xem Console bằng Zephyr Monitor (trong `zephyr-dev-shell`):**

```bash
cd /workspace/build/decoder && west espressif monitor -p /dev/ttyACM0 -b 115200
```

- **Cách 2 — Khuyên dùng: Chạy `collect_logs.py` (vừa xem & gõ lệnh, vừa tự tách lưu log):**

```bash
# Từ terminal máy host:
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-logs run --rm decoder-log-collector

# Hoặc chạy trực tiếp bên trong container zephyr-dev-shell (/workspace):
python /workspace/firmware/decoder/sourcepy/collect_logs.py --port /dev/ttyACM0 --baud 115200
```

#### Cách B — Chạy từng lệnh Docker Compose 1-lần (từ terminal máy host)

```bash
docker compose --profile decoder run --rm decoder-build
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-flash run --rm decoder-flash
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-monitor run --rm decoder-monitor
```

---

### 3. Quy trình thao tác & Cấu trúc log đầu ra

Ngay trong terminal `collect_logs.py` (hoặc Zephyr Monitor), thực hiện theo trình tự:
1. **`START`**: Khởi động hệ thống từ màn hình chờ ban đầu và chuyển sang trạng thái **`IDLE`** (bắt đầu lắng nghe dữ liệu nhị phân trên `UART1 RX = GPIO18`).
2. Ở Khối 1 (`TRANSMIT_UART`) hoặc Khối 2 (`ESP-Channel`), gửi frame sang Khối 3; màn hình Khối 3 sẽ báo `[RX_UART] Da nhan frame ... -> Go DECODER de giai ma.`.
3. **`DECODER`**: Thực thi giải mã Hamming(7,4) + Canonical Huffman cho các frame vừa nhận, in đầy đủ bảng mã, ma trận khôi phục 128 mẫu, `[PAIRED_SAMPLES]`, `[BATCH]` và `[CSV_DATA]`, sau đó tự động quay về **`IDLE`** chờ lô tiếp theo *(hoặc gõ **`IDLE`** để xóa buffer chờ)*.

Mỗi lô được tự động lưu thành thư mục riêng trong `firmware/decoder/results/lo<N>/` gồm 2 file:
- `receive_uart.log`: Toàn bộ header và chuỗi bit `0`/`1` của các frame đã nhận qua `UART1`.
- `decoder.log`: Kết quả giải mã Hamming(7,4), bảng mã Canonical Huffman, 128 mẫu khôi phục, thống kê lô và `[CSV_DATA]`.

---

## Phần 4 — Bảng tra nhanh Docker Compose (`docker-compose.yml`)

| Service | Profile | Lệnh chạy | Mục đích |
| :--- | :--- | :--- | :--- |
| `encoder-build` | *(mặc định)* | `docker compose run --rm encoder-build` | Build Zephyr `firmware/encoder` → `build/encoder` |
| `decoder-build` | `decoder` | `docker compose --profile decoder run --rm decoder-build` | Build Zephyr `firmware/decoder` → `build/decoder` |
| `decoder-flash` | `decoder-flash` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-flash run --rm decoder-flash` | Flash `build/decoder` xuống ESP32-S3 |
| `decoder-monitor` | `decoder-monitor` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-monitor run --rm decoder-monitor` | Mở Zephyr monitor cho decoder |
| `decoder-log-collector` | `decoder-logs` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-logs run --rm decoder-log-collector` | Chạy `collect_logs.py` thu log Khối 3 |
| `dev-shell` | `dev` | `docker compose --profile dev run --rm dev-shell` | Shell Zephyr tương tác tại `/workspace` |
| `log-collector` | `logs` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile logs run --rm log-collector` | Chạy `collect_logs.py` thu log Khối 1 |
| `channel-build` | `channel` | `docker compose --profile channel run --rm channel-build` | Build PlatformIO Arduino Core `firmware/ESP-Channel` |
| `channel-upload` | `channel-flash` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-flash run --rm channel-upload` | Flash `ESP-Channel` bằng PlatformIO |
| `channel-monitor` | `channel-monitor` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-monitor run --rm channel-monitor` | Mở PlatformIO Serial Monitor cho `ESP-Channel` |
| `channel-log-collector` | `channel-logs` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-logs run --rm channel-log-collector` | Chạy `collect_logs.py` thu log Khối 2 |
| `channel-shell` | `channel-dev` | `docker compose --profile channel-dev run --rm channel-shell` | Shell PlatformIO/Arduino tại `/workspace/firmware/ESP-Channel` |
