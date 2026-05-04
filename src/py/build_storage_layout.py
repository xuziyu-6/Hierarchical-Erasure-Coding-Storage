import json
import random
from pathlib import Path
from collections import defaultdict

IN_PATH = Path("../outputs/memory_chunks_labeled.jsonl")
OUT_PATH = Path("../outputs/storage_layout.jsonl")

NUM_NODES = 12
RS_K = 8
RS_M = 2


def load_chunks(path):
    chunks = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            chunks.append(json.loads(line))
    return chunks


def assign_replicas(chunk):
    nodes = random.sample(range(NUM_NODES), 2)
    return {
        "type": "replica",
        "nodes": nodes
    }


def assign_rs(stripe_chunks, stripe_id):
    """
    一个 stripe：8 data + 2 parity
    """
    nodes = random.sample(range(NUM_NODES), RS_K + RS_M)

    layout = []

    # data blocks
    for i, chunk in enumerate(stripe_chunks):
        layout.append({
            "chunk_id": chunk["chunk_id"],
            "block_type": "data",
            "block_idx": i,
            "node": nodes[i],
            "stripe_id": stripe_id
        })

    # parity blocks
    for j in range(RS_M):
        layout.append({
            "chunk_id": f"parity_{stripe_id}_{j}",
            "block_type": "parity",
            "block_idx": j,
            "node": nodes[RS_K + j],
            "stripe_id": stripe_id
        })

    return layout


def main():
    chunks = load_chunks(IN_PATH)

    layout_records = []

    # ===== 1. Hot 数据 → replica =====
    for chunk in chunks:
        if chunk["tier"] == "hot":
            rep = assign_replicas(chunk)
            layout_records.append({
                "chunk_id": chunk["chunk_id"],
                "tier": "hot",
                "storage": rep
            })

    # ===== 2. Cold 数据 → RS =====
    cold_chunks = [c for c in chunks if c["tier"] == "cold"]

    stripe_id = 0
    for i in range(0, len(cold_chunks), RS_K):
        stripe_chunks = cold_chunks[i:i+RS_K]

        # 不足 8 个也补齐（简单处理）
        if len(stripe_chunks) < RS_K:
            continue

        stripe_layout = assign_rs(stripe_chunks, stripe_id)

        for record in stripe_layout:
            layout_records.append(record)

        stripe_id += 1

    # ===== 保存 =====
    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)

    with OUT_PATH.open("w", encoding="utf-8") as f:
        for rec in layout_records:
            f.write(json.dumps(rec, ensure_ascii=False) + "\n")

    print(f"Done.")
    print(f"Total records: {len(layout_records)}")
    print(f"Stripes: {stripe_id}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
