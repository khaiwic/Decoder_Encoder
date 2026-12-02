# Hướng dẫn Xây dựng, Nạp Firmware và Vận hành Hệ thống 3 Khối ESP32-S3

Tài liệu này tổng hợp hướng dẫn chi tiết cho từng module trong `firmware/`:
1. **Khối 1 — TX Encoder (`firmware/encoder`)**: Zephyr RTOS (`esp32s3_devkitc/esp32s3/procpu`)
2. **Khối 2 — Kênh truyền AWGN (`firmware/ESP-Channel`)**: Arduino Core / PlatformIO (`esp32-s3-devkitm-1` / `esp32-s3-devkitc-1`)
3. **Khối 3 — RX Decoder (`firmware/decoder`)**: Zephyr RTOS (`esp32s3_devkitc/esp32s3/procpu`)

---

## Phần 0 — Tổng quan hệ thống, Chuẩn bị môi trường & Tìm cổng COM

### 1. Sơ đồ tổng quan & Đấu nối UART liên khối (`115200 bps, 8N1, 3.3V`)

| Khối | Thư mục | Nền tảng | Board mặc định | Vai trò chính |
| :--- | :--- | :--- | :--- | :--- |
| **Khối 1 (TX)** | `firmware/encoder` | Zephyr RTOS | `esp32s3_devkitc/esp32s3/procpu` | Đọc 128 mẫu SHT30, mã hóa Canonical Huffman + Hamming(7,4), phát frame qua UART1 |
| **Khối 2 (Channel)** | `firmware/ESP-Channel` | Arduino Core (PlatformIO) | `esp32-s3-devkitm-1` | Nhận frame nhị phân qua Serial1, mô phỏng BPSK + AWGN trên payload, chuyển tiếp |
| **Khối 3 (RX)** | `firmware/decoder` | Zephyr RTOS | `esp32s3_devkitc/esp32s3/procpu` | Giải mã Hamming(7,4) → Canonical Huffman các frame `[TX_UART]` nhúng sẵn từ log sau kênh |

Đấu nối dây UART giữa Khối 1 và Khối 2 (khi chạy liên thông):

```text
ESP Khối 1 (Encoder)              ESP Khối 2 (ESP-Channel)          Khối 3 / USB-TTL (quan sát)
GPIO17 (UART1 TX) --------------> GPIO16 (Serial1 RX)
                                  GPIO17 (Serial1 TX) ------------> RX (3.3V)
GND ----------------------------  GND ----------------------------- GND
```

> **Lưu ý an toàn:** Luôn nối chung `GND` giữa các board; chỉ dùng mức logic **3.3 V** trên các chân GPIO ESP32-S3.

---

### 2. Kích hoạt môi trường Zephyr cục bộ (Windows PowerShell)

Nếu build/flash trực tiếp trên Windows (dùng cho `firmware/encoder` và `firmware/decoder`):

```powershell
Set-Location C:\zephyrproject
Set-ExecutionPolicy -Scope Process -ExecutionPolicy RemoteSigned
.\.venv312\Scripts\Activate.ps1

$env:ZEPHYR_BASE = 'C:\zephyrproject\zephyr'
$env:ZEPHYR_SDK_INSTALL_DIR = 'C:\zephyr-sdk-1.0.1'
$env:ZEPHYR_TOOLCHAIN_VARIANT = 'zephyr'
```

Kiểm tra nhanh môi trường:

```powershell
python --version
west --version
west topdir
west sdk list
```

Mở dự án trong VS Code:

```powershell
code -n C:\Users\ADMIN\Documents\Decoder_and_Encoder
```

---

### 3. Tìm cổng COM / thiết bị Serial

- **Trên Windows (Device Manager):** Mở **Device Manager** → **Ports (COM & LPT)** để xem tên cổng (`COM3`, `COM5`, ...).
- **Bằng Python (`pyserial`):**

```powershell
python -m serial.tools.list_ports
```

- **Trên Linux / WSL2:**

```bash
ls -l /dev/ttyACM* /dev/ttyUSB*
dmesg | grep -E "ttyACM|ttyUSB" | tail -n 10
```

- **Gắn USB vào WSL2 khi chạy flash/monitor bằng Docker Desktop trên Windows:**
  Chạy PowerShell với quyền Administrator trên Windows để attach thiết bị USB vào WSL2 bằng `usbipd-win`:

```powershell
usbipd list
usbipd attach --wsl --busid <BUSID>
```

### 4. Mẹo thao tác nhanh với Docker Container (`dev-shell` / `channel-shell`)

| Vị trí terminal | Dấu nhắc điển hình | Lệnh chạy được |
| :--- | :--- | :--- |
| **Máy Host** | `user@host:~/Decoder_and_Encoder$` | `docker`, `docker compose`, `lsusb`, `dmesg` |
| **Trong Container** | `root@<id>:/workspace#` | `west build`, `west flash`, `pio run`, `ls /dev/ttyACM*` |

- Khởi chạy container Zephyr nền và mở bash tương tác (đã gắn sẵn `/dev:/dev`, `privileged: true`):

```bash
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash
```

- **Xử lý nhanh sự cố hay gặp:**
  - Nếu `build/encoder` hoặc `build/decoder` từng được tạo trên Windows rồi mang sang Docker Linux build lại, hãy xóa thư mục build cũ một lần (`rm -rf /workspace/build/encoder`) trước khi `west build`.
  - Luôn nhấn `Ctrl + C` tắt Serial Monitor / `collect_logs.py` **trước** khi rút cáp USB để tránh Linux nhảy sang `/dev/ttyACM1`.
  - Nếu gặp `Permission denied` với `/dev/ttyACM0` trên Linux host: `sudo chmod 666 /dev/ttyACM0` (hoặc `sudo usermod -aG dialout $USER`).
  - Nếu `esptool` kẹt ở `Connecting....`, giữ nút **BOOT**, bấm nhả **RST/EN**, rồi thả **BOOT** trước khi flash lại.

---

## Phần 1 — Tutorial Module 1: Khối Phát TX Encoder (`firmware/encoder`)

### 1. Đấu nối phần cứng

Theo [app.overlay](file:///C:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/encoder/app.overlay):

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
- `include/control_pannel/`: Nhận lệnh Serial 2 bước (`COLLECT | ENCODER` → `IDLE | TRANSMIT_UART`).
- `include/Tx/`: Đóng gói frame `[Header 16B (0xAA 0x55)] + [Codebook] + [Payload]` gửi qua `uart1` (`GPIO17`) và in toàn bộ chuỗi bit `0`/`1` ra Serial Console.
- `include/logger/`: In ma trận 128 mẫu, bảng xác suất tăng dần, bảng mã Huffman, tham số & bước Hamming(7,4), các dòng `[CSV_DATA]` và marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.

---

### 3. Build, Flash & Thu log 2 chiều

#### Build cục bộ (Zephyr PowerShell)

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s firmware/encoder -d build/encoder
```

#### Build bằng Docker

```powershell
docker compose run --rm encoder-build
```

#### Flash vào ESP32-S3 #1

```powershell
west flash -d build/encoder --esp-device COMx
```

#### Đọc Serial Monitor & Lưu log theo lô

> **Lưu ý:** Không mở `west espressif monitor` cùng lúc với `collect_logs.py` trên cùng một cổng `COMx` (mỗi cổng chỉ mở được bởi một tiến trình).

- **Cách 1 — Chỉ xem Console bằng Zephyr Monitor:**

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder\build\encoder
west espressif monitor -p COMx -b 115200
```

- **Cách 2 — Khuyên dùng: Chạy `collect_logs.py` (vừa xem & gõ lệnh, vừa tự tách log theo lô):**

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder
pip install pyserial

# Tự dò cổng hoặc chỉ định cụ thể --port COM5
python firmware/encoder/sourcepy/collect_logs.py --port COMx --baud 115200

# Hoặc ghi đè lại từ lo1 thay vì nối tiếp số lô hiện có
python firmware/encoder/sourcepy/collect_logs.py --port COMx --overwrite
```

*(Hoặc chạy qua Docker profile `logs`: `SERIAL_PORT=/dev/ttyACM0 docker compose --profile logs run --rm log-collector`.)*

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

Module dùng **PlatformIO (Arduino Core `espressif32`)**, nhận frame nhị phân trên `Serial1`, ánh xạ từng bit `payloadBits` theo BPSK (`0 -> -1`, `1 -> +1`), cộng nhiễu Gauss $n \sim \mathcal{N}(0, \sigma^2)$ bằng phép biến đổi Box–Muller (sử dụng `esp_random()`), quyết định cứng rồi phát tiếp sang Khối 3. Header `16 B`, `Codebook` và bit đệm ở byte cuối được giữ nguyên.

| Chân ESP32-S3 #2 (`ESP-Channel`) | Chức năng | Kết nối |
| :---: | :--- | :--- |
| **GPIO16** | `Serial1 RX` | Nối vào `GPIO17 (UART1 TX)` của Khối 1 (hoặc TXD của USB-TTL) |
| **GPIO17** | `Serial1 TX` | Nối vào UART RX của Khối 3 (hoặc RXD của USB-TTL) |
| **GND** | `GND` | Nối mass chung |

> Nếu dùng cổng USB native trên ESP32-S3 để xem `Serial`, bổ sung `-DARDUINO_USB_CDC_ON_BOOT=1` vào `build_flags` trong [platformio.ini](file:///C:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/ESP-Channel/platformio.ini). Mặc định dùng UART0 qua chip USB-UART trên board (`115200` baud).

---

### 2. Kiến trúc mã nguồn `firmware/ESP-Channel`

- `platformio.ini`: Environment mặc định `esp32-s3-devkitm-1` và môi trường mở rộng `esp32-s3-devkitc-1` (`framework = arduino`, `115200` baud).
- `include/channel_protocol.h` & `src/channel_protocol.cpp`: Bộ parser frame trượt đồng bộ `0xAA 0x55` (`HEADER_BYTES = 16`, `MAX_CODEBOOK_BYTES = 514`, `MAX_PAYLOAD_BYTES = 4096`), `standardNormal()` và `applyAwgn()`.
- `src/main.cpp`: Nhận byte `Serial1` (timeout gói dở 2 giây), xử lý lệnh Serial console, chuyển tiếp gói sau nhiễu và in thống kê BER.
- `test/channel_core_test.cpp`: Unit test C++ đối chiếu trực tiếp với log trong `result of encoder/`.
- `test/uart_samples/`: Các gói mẫu `.bin` và `.hex.txt` (`temp`, `humd`, `batch`) dùng test với Hercules + USB-TTL.

---

### 3. Build, Test, Flash & Đọc Serial

#### Chạy bằng Docker (khuyên dùng — đã cài sẵn PlatformIO, Arduino Core và `g++` trong stage `arduino-builder`)

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder

# Build firmware (.pio/build/esp32-s3-devkitm-1/firmware.bin)
docker compose --profile channel run --rm channel-build

# Chạy unit test C++ đối chiếu log thực tế
docker compose --profile channel run --rm channel-test

# Nạp firmware và mở Serial Monitor (Linux/WSL2)
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-flash run --rm channel-upload
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-monitor run --rm channel-monitor
```

*(Nếu dùng environment `esp32-s3-devkitc-1`, mở shell `docker compose --profile channel-dev run --rm channel-shell` rồi chạy `pio run -e esp32-s3-devkitc-1`.)*

#### Chạy cục bộ (PlatformIO CLI & `g++`)

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder\firmware\ESP-Channel

# Build & Flash
pio run
pio run --target upload --upload-port COMx

# Mở Serial Monitor (115200, LF)
pio device monitor --port COMx --baud 115200

# Chạy unit test C++
g++ -std=c++11 -Wall -Wextra -pedantic -static -Iinclude test/channel_core_test.cpp src/channel_protocol.cpp -o .pio/channel_core_test.exe
& .pio/channel_core_test.exe
```

---

### 4. Lệnh điều khiển Serial & Kiểm thử nhanh với Hercules

Trên Serial Monitor của `ESP-Channel`, nhập các lệnh sau (kết thúc bằng Enter / LF):

| Lệnh | Ý nghĩa | BER lý thuyết BPSK |
| :--- | :--- | :--- |
| `sigma=0` | Tắt nhiễu, truyền nguyên vẹn để kiểm tra kết nối | `0%` |
| `sigma=0.3` | Nhiễu nhẹ ($\sigma = 0.3$) | $\approx 0.043\%$ |
| `sigma=0.5` | Giá trị mặc định `DEFAULT_SIGMA = 0.5` | $\approx 2.275\%$ |
| `sigma=1` | Nhiễu mạnh ($\sigma = 1.0$) | $\approx 15.866\%$ |
| `stats` | In tổng số frame, tổng số bit, tổng bit lỗi và BER cộng dồn | — |

*(Khoảng hợp lệ của `sigma` là `0` đến `10`.)*

Mỗi lần chuyển tiếp gói, console sẽ in đủ:
- `[STATE: RECEIVE_UART]` & `[RX_UART]` + chuỗi bit `0`/`1` gốc vừa nhận.
- `[STATE: TRANSMIT_UART]` & `[TX_UART]` + chuỗi bit `0`/`1` sau khi qua nhiễu AWGN.
- `[CHANNEL] seq=... mode=... stream=... bits=... model=AWGN sigma=... errors=... BER=...`.

Khi giả lập máy phát bằng **Hercules + USB-TTL** (mở cổng COM của USB-TTL ở `115200, 8N1`): copy nội dung `test/uart_samples/temp.hex.txt` (48 B) hoặc `humd.hex.txt` (76 B) vào ô Send, tick chọn **HEX**, gửi một lần (không kèm CR/LF).

---

## Phần 3 — Tutorial Module 3: Khối Thu RX Decoder (`firmware/decoder`)

### 1. Kiến trúc mã nguồn `firmware/decoder`

- `src/decoder_fixed_uart.c`: Giải mã chuỗi frame nhúng trong `src/fixed_uart_frames.h` ngay khi khởi động:
  1. Kiểm tra Header 16 byte (`0xAA 0x55`, `stream`, `sample_count`, `codebook_bytes`, `payload_valid_bits`, `payload_bytes`).
  2. Giải mã **Hamming(7,4)** hệ thống `[d1 d2 d3 d4 p1 p2 p3]`, tự sửa 1 bit lỗi trên mỗi từ mã 7 bit và đếm `corrected_words`.
  3. Tái tạo cây **Canonical Huffman** từ `Codebook` và giải mã ra `temp_rx[]` / `humd_rx[]`, kiểm tra bit đệm dư phải bằng `0`.
  4. In ma trận byte, danh sách mẫu ghép cặp `[PAIRED_SAMPLES]`, thống kê `[BATCH]` hoặc `[STREAM_STATS]` ra UART Console.
- `sourcepy/embed_uart_log.py`: Trích xuất các cặp dòng `[TX_UART]` + chuỗi bit từ log đầu vào (ví dụ log thu từ Khối 1 hoặc Khối 2) để sinh lại `src/fixed_uart_frames.h`.
- `sourcepy/organize_run.py`: Đóng gói input log và output terminal decoder thành một thư mục `results/loN/`.
- `results/`: Chứa sẵn `lo1`–`lo5` và bảng tổng hợp `summary.csv`.

> **Lưu ý:** Bản firmware hiện tại đọc dữ liệu từ `src/fixed_uart_frames.h` và xuất kết quả ra UART Console (chưa bật nhận trực tiếp từ chân UART1).

---

### 2. Nạp dữ liệu log đầu vào trước khi Build (`embed_uart_log.py`)

Mặc định `fixed_uart_frames.h` đang nhúng dữ liệu từ `results/lo2/input/log1.txt`. Để đổi sang log khác (ví dụ `lo3/input/log2.txt` hoặc file log vừa thu từ `ESP-Channel`):

- **Cục bộ:**

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder
python firmware/decoder/sourcepy/embed_uart_log.py --input firmware/decoder/results/lo3/input/log2.txt
```

- **Bằng Docker:**

```powershell
DECODER_INPUT=/workspace/firmware/decoder/results/lo3/input/log2.txt docker compose --profile decoder-embed run --rm decoder-embed
```

---

### 3. Build, Flash & Đọc kết quả Serial

#### Build cục bộ (Zephyr PowerShell)

```powershell
Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s firmware/decoder -d build/decoder
```

#### Build bằng Docker

```powershell
docker compose --profile decoder run --rm decoder-build
```

#### Flash & Xem Serial Monitor

- **Cục bộ:**

```powershell
west flash -d build/decoder --esp-device COMx

Set-Location C:\Users\ADMIN\Documents\Decoder_and_Encoder\build\decoder
west espressif monitor -p COMx -b 115200
```

- **Bằng Docker (khi đã gắn USB vào WSL2/Linux):**

```powershell
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-flash run --rm decoder-flash
SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-monitor run --rm decoder-monitor
```

*(Nhấn nút **RST** trên ESP32-S3 sau khi mở Serial Monitor để xem toàn bộ log giải mã in lại từ đầu.)*

---

### 4. Lưu trữ kết quả lượt chạy (`organize_run.py`)

Sau khi lưu log output từ Serial Monitor ra file (ví dụ `my_decoder_out.log`), chạy lệnh sau để tạo thư mục `firmware/decoder/results/lo<N>/` mới:

```powershell
python firmware/decoder/sourcepy/organize_run.py --input path/to/input.log --output path/to/my_decoder_out.log
```

---

## Phần 4 — Bảng tra nhanh Docker Compose (`docker-compose.yml`)

| Service | Profile | Lệnh chạy | Mục đích |
| :--- | :--- | :--- | :--- |
| `encoder-build` | *(mặc định)* | `docker compose run --rm encoder-build` | Build Zephyr `firmware/encoder` → `build/encoder` |
| `decoder-build` | `decoder` | `docker compose --profile decoder run --rm decoder-build` | Build Zephyr `firmware/decoder` → `build/decoder` |
| `decoder-embed` | `decoder-embed` | `DECODER_INPUT=... docker compose --profile decoder-embed run --rm decoder-embed` | Sinh `src/fixed_uart_frames.h` từ file log `TX_UART` |
| `decoder-flash` | `decoder-flash` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-flash run --rm decoder-flash` | Flash `build/decoder` xuống ESP32-S3 |
| `decoder-monitor` | `decoder-monitor` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile decoder-monitor run --rm decoder-monitor` | Mở Zephyr monitor cho decoder |
| `dev-shell` | `dev` | `docker compose --profile dev run --rm dev-shell` | Shell Zephyr tương tác tại `/workspace` |
| `log-collector` | `logs` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile logs run --rm log-collector` | Chạy `collect_logs.py` thu log Khối 1 |
| `channel-build` | `channel` | `docker compose --profile channel run --rm channel-build` | Build PlatformIO Arduino Core `firmware/ESP-Channel` |
| `channel-test` | `channel` | `docker compose --profile channel run --rm channel-test` | Chạy unit test C++ `channel_core_test.cpp` |
| `channel-upload` | `channel-flash` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-flash run --rm channel-upload` | Flash `ESP-Channel` bằng PlatformIO |
| `channel-monitor` | `channel-monitor` | `SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-monitor run --rm channel-monitor` | Mở PlatformIO Serial Monitor cho `ESP-Channel` |
| `channel-shell` | `channel-dev` | `docker compose --profile channel-dev run --rm channel-shell` | Shell PlatformIO/Arduino tại `/workspace/firmware/ESP-Channel` |
