import json
import random
from pathlib import Path

IN_PATH = Path("../outputs/memory_chunks_labeled_v2.jsonl")
OUT_PATH = Path("../outputs/storage_layout_v2.jsonl")

NUM_NODES = 12
RS_K = 8
RS_M = 2
HOT_REPLICAS = 3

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


def assign_hot_replicas(chunk):
    nodes = random.sample(range(NUM_NODES), HOT_REPLICAS)
    return {
        "record_type": "hot_chunk",
        "chunk_id": chunk["chunk_id"],
        "tier": "hot",
        "size": chunk.get("length_chars", 0),
        "storage_type": "replica",
        "replica_count": HOT_REPLICAS,
        "nodes": nodes,
    }


def build_cold_stripe(stripe_chunks, stripe_id):
    """
    一个 cold stripe：最多 8 个 data chunk + 2 个 parity
    不足 8 个时用 padding 占位，但不丢真实 chunk
    """
    nodes = random.sample(range(NUM_NODES), RS_K + RS_M)

    stripe_record = {
        "record_type": "cold_stripe",
        "stripe_id": stripe_id,
        "tier": "cold",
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
            stripe_record["data_chunks"].append({
                "chunk_id": c["chunk_id"],
                "block_idx": i,
                "node": nodes[i],
                "size": c.get("length_chars", 0),
                "is_padding": False,
            })
        else:
            stripe_record["data_chunks"].append({
                "chunk_id": f"padding_stripe_{stripe_id}_{i}",
                "block_idx": i,
                "node": nodes[i],
                "size": 0,
                "is_padding": True,
            })
            stripe_record["padding_count"] += 1

    for j in range(RS_M):
        stripe_record["parity_blocks"].append({
            "parity_id": f"parity_{stripe_id}_{j}",
            "block_idx": j,
            "node": nodes[RS_K + j],
        })

    return stripe_record


def main():
    chunks = load_chunks(IN_PATH)

    hot_chunks = [c for c in chunks if c["tier"] == "hot"]
    cold_chunks = [c for c in chunks if c["tier"] == "cold"]

    records = []

    # hot: 3-replica
    for chunk in hot_chunks:
        records.append(assign_hot_replicas(chunk))

    # cold: RS stripes
    stripe_id = 0
    for i in range(0, len(cold_chunks), RS_K):
        stripe_chunks = cold_chunks[i:i + RS_K]
        records.append(build_cold_stripe(stripe_chunks, stripe_id))
        stripe_id += 1

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        for r in records:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")

    print("Done.")
    print(f"Total chunks = {len(chunks)}")
    print(f"Hot chunks = {len(hot_chunks)}")
    print(f"Cold chunks = {len(cold_chunks)}")
    print(f"Cold stripes = {stripe_id}")
    print(f"Total records = {len(records)}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
