# lo4

- Input: `input/log3.txt`.
- Frames decoded: 2 (`Seq=3,4`).
- Decoder output: `output/decoder.log`.
- Result marker: `ERROR` (2 `[ERROR]` lines).
- Per-stream counts reported: [('TEMP', '128', '128')].

TEMP giải mã đủ 128/128. HUMD đọc được 128 symbol nhưng bị từ chối ở bước kiểm tra bit đệm cuối; xem `output/decoder.log`.
