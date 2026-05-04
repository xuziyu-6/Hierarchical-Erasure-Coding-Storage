import json
from pathlib import Path

LAYOUT_PATH = Path("../outputs/storage_layout_v2.jsonl")
OUT_PATH = Path("../outputs/rw_cost_report_v1.json")

# 逻辑成本参数，可后续调整
BASE_WRITE_COST_PER_BYTE = 1.0
BASE_READ_COST_PER_BYTE = 1.0
PARITY_WRITE_FACTOR = 0.15   # 生成 parity 的额外编码成本
REPLICA_WRITE_FACTOR = 1.0   # 每份副本按一次完整写
RS_READ_FACTOR = 1.0         # 正常读取一个 data block
HOT_READ_FACTOR = 1.0        # 热数据正常读一个副本


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    layout = load_jsonl(LAYOUT_PATH)

    baseline_write = 0.0
    baseline_read = 0.0

    scheme_write = 0.0
    scheme_read = 0.0

    for rec in layout:
        if rec["record_type"] == "hot_chunk":
            size = rec.get("size", 0)

            baseline_write += size * BASE_WRITE_COST_PER_BYTE
            baseline_read += size * BASE_READ_COST_PER_BYTE

            scheme_write += size * rec["replica_count"] * REPLICA_WRITE_FACTOR
            scheme_read += size * HOT_READ_FACTOR

        elif rec["record_type"] == "cold_stripe":
            real_blocks = [b for b in rec["data_chunks"] if not b.get("is_padding", False)]
            stripe_raw = sum(b.get("size", 0) for b in real_blocks)

            baseline_write += stripe_raw * BASE_WRITE_COST_PER_BYTE
            baseline_read += stripe_raw * BASE_READ_COST_PER_BYTE

            # 正常写入：原始数据写入 + parity 生成开销
            scheme_write += stripe_raw + stripe_raw * PARITY_WRITE_FACTOR

            # 正常读：假设读取时只取对应 data block，不触发解码
            scheme_read += stripe_raw * RS_READ_FACTOR

    write_overhead = (scheme_write - baseline_write) / baseline_write if baseline_write else 0.0
    read_overhead = (scheme_read - baseline_read) / baseline_read if baseline_read else 0.0

    report = {
        "baseline_write_cost": baseline_write,
        "baseline_read_cost": baseline_read,
        "scheme_write_cost": scheme_write,
        "scheme_read_cost": scheme_read,
        "write_overhead_ratio": write_overhead,
        "write_overhead_percent": write_overhead * 100,
        "read_overhead_ratio": read_overhead,
        "read_overhead_percent": read_overhead * 100,
        "notes": {
            "model": "logical cost model before SimGrid timing",
            "parity_write_factor": PARITY_WRITE_FACTOR,
            "replica_write_factor": REPLICA_WRITE_FACTOR
        }
    }

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Write overhead = {write_overhead * 100:.2f}%")
    print(f"Read overhead = {read_overhead * 100:.2f}%")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
