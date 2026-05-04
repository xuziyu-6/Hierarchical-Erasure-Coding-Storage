import json
import math
from pathlib import Path

IN_PATH = Path("../../outputs/memory_chunks.jsonl")
OUT_PATH = Path("../../outputs/memory_chunks_labeled_v3.jsonl")

HOT_PERCENT = 0.03   # top 3% as hot


def load_chunks(path):
    chunks = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            chunks.append(json.loads(line))
    return chunks


def main():
    chunks = load_chunks(IN_PATH)

    if not chunks:
        raise ValueError("输入 chunks 为空，请先检查 memory_chunks.jsonl")

    # 按 global_order 排序，保证“最后 1%”定义稳定
    chunks.sort(key=lambda x: x["global_order"])

    total = len(chunks)
    hot_count = max(1, math.ceil(total * HOT_PERCENT))
    hot_start_idx = total - hot_count

    for i, chunk in enumerate(chunks):
        if i >= hot_start_idx:
            chunk["tier"] = "hot"
            chunk["hotness"] = 1.0
        else:
            chunk["tier"] = "cold"
            chunk["hotness"] = 0.0

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as out:
        for chunk in chunks:
            out.write(json.dumps(chunk, ensure_ascii=False) + "\n")

    print("Done.")
    print(f"total = {total}")
    print(f"hot_count = {hot_count} ({hot_count / total * 100:.2f}%)")
    print(f"cold_count = {total - hot_count} ({(total - hot_count) / total * 100:.2f}%)")
    print(f"hot_start_global_order = {chunks[hot_start_idx]['global_order']}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
