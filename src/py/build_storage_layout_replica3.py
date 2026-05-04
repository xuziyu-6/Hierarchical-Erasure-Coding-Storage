import json
import random
from pathlib import Path

IN_PATH = Path("../../outputs/memory_chunks_labeled_v2.jsonl")
OUT_PATH = Path("../../outputs/simgrid_layout_replica3.jsonl")

NUM_NODES = 12
REPLICA_COUNT = 3
RANDOM_SEED = 42

random.seed(RANDOM_SEED)


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    chunks = load_jsonl(IN_PATH)

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        for chunk in chunks:
            nodes = random.sample(range(NUM_NODES), REPLICA_COUNT)
            row = {
                "chunk_id": chunk["chunk_id"],
                "size": chunk["length_chars"],
                "tier": chunk["tier"],
                "scheme": "replica3",
                "replica_nodes": nodes,
                "cache_nodes": [],
                "data_node": nodes[0],
                "stripe_id": -1,
                "rs_nodes": [],
                "parity_nodes": []
            }
            f.write(json.dumps(row, ensure_ascii=False) + "\n")

    print("Done.")
    print(f"Exported chunks = {len(chunks)}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()