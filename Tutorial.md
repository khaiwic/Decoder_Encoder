# Hướng dẫn Xây dựng, Nạp Firmware và Vận hành Hệ thống 3 Khối ESP32-S3

Đấu nối dây UART liên thông giữa 3 khối:

```text
ESP Khối 1 (Encoder)              ESP Khối 2 (ESP-Channel)          ESP Khối 3 (Decoder)
GPIO17 (UART1 TX) --------------> GPIO16 (Serial1 RX)
                                  GPIO17 (Serial1 TX) ------------> GPIO18 (UART1 RX)
GND ----------------------------  GND ----------------------------- GND
```

### 2. Tìm thiết bị Serial (`/dev/ttyACM*` / `/dev/ttyUSB*`)

Chạy trên máy host Linux hoặc bên trong container (`zephyr-dev-shell` / `esp-channel-shell`) để kiểm tra cổng USB của các board ESP32-S3:

```bash
ls -l /dev/ttyACM* /dev/ttyUSB*
ls -l /dev/serial/by-path/
dmesg | grep -E "ttyACM|ttyUSB" | tail -n 10
```

---

**Khởi chạy container Zephyr (`zephyr-dev-shell`) cho Khối 1 & Khối 3** (đã gắn sẵn `/workspace` và `/dev:/dev`, `privileged: true`):

```bash
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash

# Dừng container khi xong việc:
docker compose --profile dev down
```

**Khởi chạy container PlatformIO / Arduino (`esp-channel-shell`) cho Khối 2 (`firmware/ESP-Channel`):**

```bash
docker compose --profile channel-dev up -d channel-shell
docker exec -it esp-channel-shell bash

# Dừng container khi xong việc:
docker compose --profile channel-dev down
```

- **Xử lý nhanh sự cố hay gặp:**
  - Nếu gặp `Permission denied` với `/dev/ttyACM0` trên Linux host: `sudo chmod 666 /dev/ttyACM0` (hoặc `sudo usermod -aG dialout $USER`).
  - Nếu `esptool` kẹt ở `Connecting....`, giữ nút **BOOT**, bấm nhả **RST/EN**, rồi thả **BOOT** trước khi flash lại.

---

### Build, Flash & Thu log 2 chiều trong Container

#### Build & Flash bằng container `zephyr-dev-shell`

```bash
# Từ terminal máy host, mở shell container (nếu chưa bật):
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash

west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s /workspace/firmware/encoder -d /workspace/build/encoder

ls -l /dev/ttyACM* /dev/ttyUSB*

west flash -d /workspace/build/encoder --esp-device /dev/ttyACM0
```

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


### kHOI 2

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

## Phần 3 — Tutorial Module 3: Khối Thu RX Decoder (`firmware/decoder`)

### Build, Flash & Thu log 2 chiều trong Container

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