import json
from pathlib import Path

LAYOUT_PATH = Path("../../outputs/simgrid_layout_replica3.jsonl")
OUT_PATH = Path("../../outputs/storage_overhead_replica3.json")


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    rows = load_jsonl(LAYOUT_PATH)

    raw_bytes = sum(r["size"] for r in rows)
    stored_bytes = sum(r["size"] * len(r["replica_nodes"]) for r in rows)

    ratio = (stored_bytes - raw_bytes) / raw_bytes if raw_bytes else 0.0

    report = {
        "raw_bytes": raw_bytes,
        "stored_bytes": stored_bytes,
        "storage_overhead_ratio": ratio,
        "storage_overhead_percent": ratio * 100
    }

    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Storage overhead = {ratio * 100:.2f}%")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()