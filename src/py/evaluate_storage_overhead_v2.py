import json
from pathlib import Path

CHUNKS_PATH = Path("../../outputs/memory_chunks_labeled_v3.jsonl")
LAYOUT_PATH = Path("../../outputs/storage_layout_v3.jsonl")
OUT_PATH = Path("../outputs/storage_overhead_report_v2.json")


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

    stored_bytes = 0.0
    rs_raw_bytes = 0.0
    hot_cache_bytes = 0.0

    for rec in layout:
        if rec["record_type"] == "rs_stripe":
            real_blocks = [b for b in rec["data_chunks"] if not b.get("is_padding", False)]
            stripe_raw = sum(b.get("size", 0) for b in real_blocks)
            rs_raw_bytes += stripe_raw

            stored_bytes += stripe_raw  # data
            avg_data_size = stripe_raw / len(real_blocks) if real_blocks else 0.0
            stored_bytes += avg_data_size * rec["m"]  # parity 近似

        elif rec["record_type"] == "hot_cache":
            size = rec.get("size", 0)
            hot_cache_bytes += size
            stored_bytes += size

    overhead_ratio = (stored_bytes - raw_bytes) / raw_bytes if raw_bytes else 0.0

    report = {
        "raw_bytes": raw_bytes,
        "stored_bytes_estimated": stored_bytes,
        "storage_overhead_ratio": overhead_ratio,
        "storage_overhead_percent": overhead_ratio * 100,
        "rs_raw_bytes": rs_raw_bytes,
        "hot_cache_bytes": hot_cache_bytes,
        "hot_cache_ratio_percent": hot_cache_bytes / raw_bytes * 100 if raw_bytes else 0.0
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
