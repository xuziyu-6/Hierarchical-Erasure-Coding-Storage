import json
from pathlib import Path

LAYOUT_PATH = Path("../outputs/storage_layout_v3.jsonl")
OUT_PATH = Path("../outputs/rw_cost_report_v2.json")

# 逻辑成本参数
BASE_WRITE_COST_PER_BYTE = 1.0
BASE_READ_COST_PER_BYTE = 1.0

# RS 写入额外编码成本
PARITY_WRITE_FACTOR = 0.12

# hot cache 写入成本：只额外写 1 份缓存
CACHE_WRITE_FACTOR = 1.0

# 读路径
RS_READ_FACTOR = 1.0
HOT_CACHE_READ_FACTOR = 0.85   # hot 从 cache 读，略快于普通读


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    records = load_jsonl(LAYOUT_PATH)

    baseline_write = 0.0
    baseline_read = 0.0

    scheme_write = 0.0
    scheme_read = 0.0

    hot_cache_sizes = {}
    rs_chunk_sizes = {}

    # 先扫 RS 持久层
    for rec in records:
        if rec["record_type"] == "rs_stripe":
            real_blocks = [b for b in rec["data_chunks"] if not b.get("is_padding", False)]
            stripe_raw = sum(b.get("size", 0) for b in real_blocks)

            baseline_write += stripe_raw * BASE_WRITE_COST_PER_BYTE
            baseline_read += stripe_raw * BASE_READ_COST_PER_BYTE

            # 所有数据都要走 RS 持久层
            scheme_write += stripe_raw + stripe_raw * PARITY_WRITE_FACTOR

            for b in real_blocks:
                rs_chunk_sizes[b["chunk_id"]] = b.get("size", 0)

    # 再扫 hot cache
    for rec in records:
        if rec["record_type"] == "hot_cache":
            chunk_id = rec["chunk_id"]
            size = rec.get("size", 0)
            hot_cache_sizes[chunk_id] = size

            # hot cache 是额外写一份缓存
            scheme_write += size * CACHE_WRITE_FACTOR

    # 读成本：hot 优先走 cache，cold 走 RS 普通读
    for chunk_id, size in rs_chunk_sizes.items():
        if chunk_id in hot_cache_sizes:
            scheme_read += size * HOT_CACHE_READ_FACTOR
        else:
            scheme_read += size * RS_READ_FACTOR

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
            "model": "logical cost model with RS durable layer + hot cache",
            "parity_write_factor": PARITY_WRITE_FACTOR,
            "cache_write_factor": CACHE_WRITE_FACTOR,
            "hot_cache_read_factor": HOT_CACHE_READ_FACTOR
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
