# Hướng dẫn sử dụng Docker Container cho dự án Decoder_Encoder (ESP32-S3 / Zephyr)

Tài liệu này hướng dẫn đầy đủ quy trình làm việc với môi trường Docker của dự án trên Linux (và Antigravity IDE / VS Code): từ build image, khởi chạy container, tìm cổng USB, build firmware, flash nạp code cho đến mở Serial thu log.

---

## Lưu ý quan trọng: Phân biệt Terminal **Máy Host** và **Trong Container**

| Dấu nhắc Terminal | Vị trí hiện tại | Lệnh chạy được |
| :--- | :--- | :--- |
| `khai@khai:~/Decoder_Encoder-main$` | **Máy Host (Linux)** | `docker`, `docker compose`, `dmesg`, `lsusb` |
| `root@<id>:/workspace#` | **Bên trong Container** | `west build`, `west flash`, `python`, `ls /dev/ttyACM*` |

- Gõ `docker exec -it zephyr-dev-shell bash` ở **Máy Host** để đi **vào** container.
- Gõ `exit` ở **Trong Container** để thoát **ra** máy host.
- Không gõ lệnh `docker` khi đang ở bên trong container (`root@...:/workspace#`).

---

## Bước 1: Kiểm tra Docker và Build Docker Image

Mở terminal tại thư mục gốc dự án trên **Máy Host** (trong Antigravity IDE nhấn `` Ctrl + ` ``):

### 1.1. Kiểm tra Docker đã sẵn sàng
```bash
docker --version
docker compose version
```

### 1.2. Build các Docker image
```bash
docker compose --profile dev --profile logs build
```
Lệnh này sẽ build 2 image:
- `decoder-encoder/zephyr-builder:latest`: Môi trường Zephyr RTOS, Zephyr SDK 1.0.1, `west`, `esptool`, `pyserial`.
- `decoder-encoder/log-collector:latest`: Image gọn nhẹ chỉ chạy script thu log Python.

*(Lần build đầu tiên mất vài phút để tải Zephyr SDK và mã nguồn Zephyr; các lần sau rất nhanh nhờ cache).*

---

## Bước 2: Khởi chạy và mở Container trên Antigravity IDE

### 2.1. Khởi chạy container `zephyr-dev-shell` ở chế độ nền
Chạy trên **Máy Host**:
```bash
docker compose --profile dev up -d dev-shell
```

Kiểm tra container đã ở trạng thái `Up`:
```bash
docker ps
```

### 2.2. Mở container trên Antigravity IDE
Bạn có 2 cách:
- **Cách 1 (Nhanh nhất — dùng Terminal tích hợp)**:
  1. Nhấn `` Ctrl + ` `` để mở Terminal trong IDE.
  2. Chạy:
     ```bash
     docker exec -it zephyr-dev-shell bash
     ```
  3. Bạn vẫn chỉnh sửa code trực tiếp trên IDE như bình thường vì thư mục dự án được mount hai chiều vào `/workspace`.
- **Cách 2 (Attach cả cửa sổ IDE vào container)**:
  1. Cài extension **Dev Containers** (`Ctrl + Shift + X`).
  2. Nhấn `Ctrl + Shift + P` → chọn **Dev Containers: Attach to Running Container...** → chọn **`zephyr-dev-shell`**.
  3. Mở thư mục `/workspace`.

---

## Bước 3: Kiểm tra cổng kết nối Serial (ESP32-S3)

Cắm cáp USB truyền dữ liệu từ máy tính vào board ESP32-S3.

Vì `zephyr-dev-shell` trong `docker-compose.yml` đã gắn sẵn `/dev:/dev` (`privileged: true`), bạn có thể kiểm tra cổng ngay **trong container** hoặc trên **máy host**:

```bash
ls -l /dev/ttyACM* /dev/ttyUSB*
```

- Thông thường board ESP32-S3 sẽ nhận cổng **`/dev/ttyACM0`** (hoặc **`/dev/ttyUSB0`** tùy chip cầu USB-UART).
- Nếu muốn xem log phần cứng trên **Máy Host** để xác nhận đúng thiết bị vừa cắm:
  ```bash
  dmesg | grep -E "ttyACM|ttyUSB" | tail -n 10
  lsusb | grep -iE "espressif|qinheng|cp210|ch340|ftdi|serial"
  ```

### Xử lý nhanh nếu không thấy cổng, bị đổi số cổng hoặc lỗi quyền
- **Lỗi `Could not open /dev/ttyACM0 ... No such file or directory` sau khi rút ra cắm lại**: Khi rút cáp USB lúc chương trình Serial (`collect_logs.py` / monitor) vẫn đang mở, Linux sẽ giữ `ttyACM0` và cấp số cổng mới (ví dụ **`/dev/ttyACM1`**). Hãy chạy lại `ls -l /dev/ttyACM* /dev/ttyUSB*` để lấy đúng tên cổng mới và thay vào lệnh `west flash` / `collect_logs.py`.
  - *Mẹo:* Luôn nhấn `Ctrl + C` tắt Serial Monitor / `collect_logs.py` **trước** khi rút cáp USB để giữ nguyên cổng `ttyACM0`.
- **Không thấy `/dev/ttyACM*` hay `/dev/ttyUSB*`**: Kiểm tra lại cáp USB (phải là cáp có truyền dữ liệu, không phải cáp chỉ sạc) và thử cắm lại sang cổng USB khác.
- **Lỗi `Permission denied` khi thao tác ở máy host**:
  ```bash
  sudo chmod 666 /dev/ttyACM0
  ```
  *(Hoặc cấp quyền vĩnh viễn cho user: `sudo usermod -aG dialout $USER`, sau đó đăng xuất và đăng nhập lại).*

---

## Bước 4: Build chương trình (Firmware)

> **Lưu ý:** Nếu thư mục `build/encoder` trước đó được tạo trên Windows, hãy xóa đi một lần trước khi build trên Linux/Docker:
> ```bash
> rm -rf /workspace/build/encoder
> ```

### Cách 1: Build ngay bên trong container `zephyr-dev-shell` (Khuyên dùng)
```bash
# Build firmware Encoder
west build -p auto \
  -b esp32s3_devkitc/esp32s3/procpu \
  -s /workspace/firmware/encoder \
  -d /workspace/build/encoder
```

*(Khi dự án có thêm `firmware/decoder`, đổi `-s` và `-d` sang `decoder`):*
```bash
# Build firmware Decoder
west build -p auto \
  -b esp32s3_devkitc/esp32s3/procpu \
  -s /workspace/firmware/decoder \
  -d /workspace/build/decoder
```

### Cách 2: Build một lần từ ngoài Máy Host
```bash
docker compose run --rm encoder-build
```

Sau khi build thành công, file nhị phân sẽ nằm tại `build/encoder/zephyr/zephyr.elf` và `build/encoder/zephyr/zephyr.bin`.

---

## Bước 5: Flash nạp và chạy chương trình trên ESP32-S3

Chạy ngay **bên trong container `zephyr-dev-shell`** (thay `/dev/ttyACM0` bằng cổng thực tế ở Bước 3, ví dụ `/dev/ttyACM1` nếu vừa rút ra cắm lại):

```bash
# Kiểm tra nhanh cổng hiện tại trước khi flash
ls /dev/ttyACM* /dev/ttyUSB*

# Flash nạp firmware (đổi /dev/ttyACM0 theo cổng vừa thấy)
west flash -d /workspace/build/encoder --esp-device /dev/ttyACM0
```

Khi thấy dòng `Hash of data verified.` và `Hard resetting via RTS pin...` là nạp thành công và chương trình đã tự động chạy trên board.

> **Mẹo:** Nếu `esptool` đứng ở `Connecting....` và không kết nối được, hãy giữ nút **BOOT**, bấm nhả nút **RST/EN**, rồi thả nút **BOOT** để đưa ESP32-S3 vào chế độ Download Mode, sau đó chạy lại lệnh `west flash`.

---

## Bước 6: Mở Serial và giao tiếp / thu thập Log

> **Lưu ý:** Không mở 2 chương trình Serial cùng lúc trên cùng một cổng `/dev/ttyACM0` để tránh xung đột.

### Cách 1: Chạy trực tiếp trong container `zephyr-dev-shell` (Tiện nhất)
Container `zephyr-dev-shell` đã cài sẵn Python và `pyserial`, chạy thẳng:
```bash
python firmware/encoder/sourcepy/collect_logs.py --port /dev/ttyACM0 --baud 115200
```

### Cách 2: Chạy bằng service `log-collector` từ ngoài Máy Host
*(Nhớ gõ `exit` nếu đang ở trong container)*:
```bash
SERIAL_PORT=/dev/ttyACM0 docker compose --profile logs run --rm log-collector
```

### Cách 3: Xem Serial Monitor thuần bằng công cụ của Zephyr (trong container)
```bash
west espressif monitor -p /dev/ttyACM0 -b 115200
```
*(Nhấn `Ctrl + ]` để thoát Serial Monitor).*

### Các lệnh điều khiển chính khi mở Serial của Khối 1 (Encoder)
- Trạng thái `IDLE`: gõ `COLLECT` (thu 128 mẫu SHT30) hoặc `ENCODER` (mã hóa Canonical Huffman + Hamming 7,4).
- Sau khi chạy `ENCODER`: gõ `TRANSMIT_UART` (gửi dữ liệu qua UART1) hoặc `IDLE` (quay lại trạng thái chờ).

---

## Bước 7: Dừng container khi không sử dụng

Chạy trên **Máy Host**:
```bash
docker compose --profile dev down
```
Khi cần dùng lại vào lần sau, chỉ cần chạy lại:
```bash
docker compose --profile dev up -d dev-shell
docker exec -it zephyr-dev-shell bash
```
