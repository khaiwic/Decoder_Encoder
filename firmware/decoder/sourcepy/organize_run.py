"""Archive one decoder input log and its matching terminal output in results/loN."""

from __future__ import annotations

import argparse
import re
import shutil
from pathlib import Path


def next_run_directory(results_dir: Path) -> Path:
    results_dir.mkdir(parents=True, exist_ok=True)
    used_numbers = [
        int(match.group(1))
        for item in results_dir.iterdir()
        if item.is_dir()
        if (match := re.fullmatch(r"lo(\d+)", item.name))
    ]
    number = max(used_numbers, default=0) + 1
    while True:
        run_dir = results_dir / f"lo{number}"
        try:
            run_dir.mkdir()
            return run_dir
        except FileExistsError:
            number += 1


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Lưu input log và output decoder vào một thư mục loN mới."
    )
    parser.add_argument("--input", required=True, type=Path, help="Đường dẫn log đầu vào")
    parser.add_argument("--output", required=True, type=Path, help="Đường dẫn log terminal decoder")
    args = parser.parse_args()

    input_path = args.input.expanduser().resolve(strict=True)
    output_path = args.output.expanduser().resolve(strict=True)
    if not input_path.is_file():
        parser.error(f"Input không phải file: {input_path}")
    if not output_path.is_file():
        parser.error(f"Output không phải file: {output_path}")

    results_dir = Path(__file__).resolve().parents[1] / "results"
    run_dir = next_run_directory(results_dir)
    input_dir = run_dir / "input"
    output_dir = run_dir / "output"
    input_dir.mkdir()
    output_dir.mkdir()

    shutil.copy2(input_path, input_dir / input_path.name)
    shutil.copy2(output_path, output_dir / "decoder.log")
    note = (
        f"# Lượt chạy {run_dir.name}\n\n"
        f"- Input: `input/{input_path.name}`.\n"
        "- Output: `output/decoder.log`.\n"
    )
    (run_dir / "README.md").write_text(note, encoding="utf-8")

    print(f"Đã lưu input và output tại: {run_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
