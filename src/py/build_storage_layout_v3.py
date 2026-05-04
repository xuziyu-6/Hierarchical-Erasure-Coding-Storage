import json
import random
from pathlib import Path

IN_PATH = Path("../../outputs/memory_chunks_labeled_v3.jsonl")
OUT_PATH = Path("../../outputs/storage_layout_v3.jsonl")

NUM_NODES = 12
RS_K = 8
RS_M = 2
RANDOM_SEED = 42

random.seed(RANDOM_SEED)


def load_chunks(path):
    chunks = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                chunks.append(json.loads(line))
    return chunks


def build_rs_stripe(stripe_chunks, stripe_id):
    """
    所有 chunk 都进入 RS 持久层。
    一个 stripe: 最多 8 个 data + 2 个 parity
    不足 8 个时 padding，但真实 chunk 不丢。
    """
    nodes = random.sample(range(NUM_NODES), RS_K + RS_M)

    record = {
        "record_type": "rs_stripe",
        "stripe_id": stripe_id,
        "storage_type": "rs",
        "k": RS_K,
        "m": RS_M,
        "nodes": nodes,
        "data_chunks": [],
        "padding_count": 0,
        "parity_blocks": [],
    }

    for i in range(RS_K):
        if i < len(stripe_chunks):
            c = stripe_chunks[i]
            record["data_chunks"].append({
                "chunk_id": c["chunk_id"],
                "tier": c["tier"],
                "block_idx": i,
                "node": nodes[i],
                "size": c.get("length_chars", 0),
                "is_padding": False,
            })
        else:
            record["data_chunks"].append({
                "chunk_id": f"padding_stripe_{stripe_id}_{i}",
                "tier": "padding",
                "block_idx": i,
                "node": nodes[i],
                "size": 0,
                "is_padding": True,
            })
            record["padding_count"] += 1

    for j in range(RS_M):
        record["parity_blocks"].append({
            "parity_id": f"parity_{stripe_id}_{j}",
            "block_idx": j,
            "node": nodes[RS_K + j],
        })

    return record


def build_hot_cache_record(chunk):
    """
    hot cache 只存 1 份额外缓存副本，不承担唯一可靠性职责
    """
    node = random.choice(range(NUM_NODES))
    return {
        "record_type": "hot_cache",
        "chunk_id": chunk["chunk_id"],
        "tier": "hot",
        "storage_type": "cache",
        "cache_replicas": 1,
        "cache_nodes": [node],
        "size": chunk.get("length_chars", 0),
    }


def main():
    chunks = load_chunks(IN_PATH)

    # 1) 所有 chunk 都进入 RS
    rs_records = []
    stripe_id = 0
    for i in range(0, len(chunks), RS_K):
        stripe_chunks = chunks[i:i + RS_K]
        rs_records.append(build_rs_stripe(stripe_chunks, stripe_id))
        stripe_id += 1

    # 2) hot chunk 额外加 cache
    hot_chunks = [c for c in chunks if c["tier"] == "hot"]
    cache_records = [build_hot_cache_record(c) for c in hot_chunks]

    records = rs_records + cache_records

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        for r in records:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")

    print("Done.")
    print(f"Total chunks = {len(chunks)}")
    print(f"Hot chunks = {len(hot_chunks)}")
    print(f"RS stripes = {len(rs_records)}")
    print(f"Hot cache records = {len(cache_records)}")
    print(f"Total records = {len(records)}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
