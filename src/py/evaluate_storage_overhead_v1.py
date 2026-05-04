import json
from pathlib import Path

CHUNKS_PATH = Path("../outputs/memory_chunks_labeled.jsonl")
LAYOUT_PATH = Path("../outputs/storage_layout_v2.jsonl")
OUT_PATH = Path("../outputs/storage_overhead_report_v1.json")


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    chunks = load_jsonl(CHUNKS_PATH)
    layout = load_jsonl(LAYOUT_PATH)

    raw_bytes = sum(c.get("length_chars", 0) for c in chunks)

    stored_bytes = 0
    hot_raw_bytes = 0
    cold_raw_bytes = 0

    for rec in layout:
        if rec["record_type"] == "hot_chunk":
            size = rec.get("size", 0)
            hot_raw_bytes += size
            stored_bytes += size * rec.get("replica_count", 0)

        elif rec["record_type"] == "cold_stripe":
            real_sizes = [
                blk.get("size", 0)
                for blk in rec["data_chunks"]
                if not blk.get("is_padding", False)
            ]
            stripe_raw = sum(real_sizes)
            cold_raw_bytes += stripe_raw

            # data blocks + parity blocks
            stored_bytes += stripe_raw  # data
            if real_sizes:
                avg_data_size = stripe_raw / len(real_sizes)
            else:
                avg_data_size = 0
            stored_bytes += avg_data_size * rec["m"]  # parity 近似按平均块大小估计

    overhead_ratio = (stored_bytes - raw_bytes) / raw_bytes if raw_bytes else 0.0

    report = {
        "raw_bytes": raw_bytes,
        "stored_bytes_estimated": stored_bytes,
        "storage_overhead_ratio": overhead_ratio,
        "storage_overhead_percent": overhead_ratio * 100,
        "hot_raw_bytes": hot_raw_bytes,
        "cold_raw_bytes": cold_raw_bytes,
        "hot_ratio_percent": hot_raw_bytes / raw_bytes * 100 if raw_bytes else 0.0,
        "cold_ratio_percent": cold_raw_bytes / raw_bytes * 100 if raw_bytes else 0.0,
    }

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Raw bytes = {raw_bytes}")
    print(f"Stored bytes (estimated) = {stored_bytes:.2f}")
    print(f"Storage overhead = {overhead_ratio * 100:.2f}%")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
