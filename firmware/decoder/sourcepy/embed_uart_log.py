"""Generate the firmware's fixed UART frame header from a TX_UART log."""

from __future__ import annotations

import argparse
import re
from pathlib import Path


def extract_frames(path: Path) -> list[tuple[int, int, list[int]]]:
    lines = path.read_text(encoding="utf-8-sig").splitlines()
    frames: list[tuple[int, int, list[int]]] = []
    for index, line in enumerate(lines):
        if not line.startswith("[TX_UART]"):
            continue
        if index + 1 >= len(lines):
            raise ValueError(f"Thiếu chuỗi bit sau dòng TX_UART tại dòng {index + 1}")
        match = re.search(
            r"Seq=(\d+).*?Mode=(\d+).*?Stream=(\d+).*?Total=(\d+)B \((\d+) bits\)",
            line,
        )
        if not match:
            raise ValueError(f"Không đọc được thông tin frame tại dòng {index + 1}")
        sequence, mode, stream, total_bytes, total_bits = map(int, match.groups())
        bit_string = lines[index + 1].strip()
        if not bit_string or re.fullmatch(r"[01]+", bit_string) is None:
            raise ValueError(f"Dòng {index + 2} không phải chuỗi bit TX_UART")
        if len(bit_string) != total_bits or total_bits % 8:
            raise ValueError(
                f"Seq={sequence}: số bit thực tế {len(bit_string)} khác log {total_bits}"
            )
        data = [int(bit_string[pos : pos + 8], 2) for pos in range(0, len(bit_string), 8)]
        if len(data) != total_bytes or len(data) < 16 or data[:2] != [0xAA, 0x55]:
            raise ValueError(f"Seq={sequence}: kích thước hoặc magic frame không hợp lệ")
        if data[2] != mode or data[3] != stream:
            raise ValueError(f"Seq={sequence}: header không khớp dòng TX_UART")
        if int.from_bytes(bytes(data[4:6]), "big") != sequence:
            raise ValueError(f"Seq={sequence}: sequence trong header không khớp")
        codebook_bytes = int.from_bytes(bytes(data[8:10]), "big")
        payload_bytes = int.from_bytes(bytes(data[14:16]), "big")
        if 16 + codebook_bytes + payload_bytes != len(data):
            raise ValueError(f"Seq={sequence}: độ dài header/codebook/payload không khớp")
        frames.append((sequence, stream, data))
    if not frames:
        raise ValueError("Không tìm thấy frame [TX_UART] nào trong input")
    return frames


def render_header(frames: list[tuple[int, int, list[int]]], source_name: str) -> str:
    output = [
        "#ifndef FIXED_UART_FRAMES_H",
        "#define FIXED_UART_FRAMES_H",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f"/* TX_UART frames extracted from {source_name}. */",
    ]
    for index, (sequence, stream, data) in enumerate(frames, start=1):
        stream_name = "TEMP" if stream == 0 else "HUMD" if stream == 1 else "UNKNOWN"
        output.append(
            f"static const uint8_t frame_seq{index}[] = {{ /* Seq={sequence}, {stream_name} */"
        )
        for start in range(0, len(data), 8):
            row = ", ".join(f"0x{byte:02X}" for byte in data[start : start + 8])
            if start + 8 < len(data):
                row += ","
            output.append(f"    {row}")
        output.extend(["};", ""])
    output.append("static const fixed_frame_t fixed_frames[] = {")
    for index in range(1, len(frames) + 1):
        output.append(f'    {{ "TX_UART", frame_seq{index}, sizeof(frame_seq{index}) }},')
    output.extend(
        [
            "};",
            "#define FIXED_FRAME_COUNT (sizeof(fixed_frames) / sizeof(fixed_frames[0]))",
            "",
            "#endif",
            "",
        ]
    )
    return "\n".join(output)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Nạp các frame TX_UART trong log vào input cố định của firmware."
    )
    parser.add_argument("--input", required=True, type=Path, help="Log chứa frame TX_UART")
    parser.add_argument(
        "--output",
        type=Path,
        help="Header đích (mặc định: src/fixed_uart_frames.h)",
    )
    args = parser.parse_args()

    input_path = args.input.expanduser().resolve(strict=True)
    if not input_path.is_file():
        parser.error(f"Input không phải file: {input_path}")
    output_path = args.output or Path(__file__).resolve().parents[1] / "src/fixed_uart_frames.h"
    output_path.parent.mkdir(parents=True, exist_ok=True)
    frames = extract_frames(input_path)
    output_path.write_text(render_header(frames, input_path.name), encoding="utf-8")
    print(f"Embedded {len(frames)} frame(s) from {input_path.name} into {output_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
