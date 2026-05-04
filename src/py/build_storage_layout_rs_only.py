import json
import random
from pathlib import Path

IN_PATH = Path("../../outputs/memory_chunks_labeled_v2.jsonl")
OUT_PATH = Path("../../outputs/simgrid_layout_rs_only.jsonl")

NUM_NODES = 12
RS_K = 8
RS_M = 2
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

    exported = 0
    stripe_id = 0

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        for i in range(0, len(chunks), RS_K):
            stripe_chunks = chunks[i:i + RS_K]
            rs_nodes = random.sample(range(NUM_NODES), RS_K + RS_M)
            parity_nodes = rs_nodes[RS_K:]

            for j, chunk in enumerate(stripe_chunks):
                row = {
                    "chunk_id": chunk["chunk_id"],
                    "size": chunk["length_chars"],
                    "tier": chunk["tier"],
                    "scheme": "rs_only",
                    "replica_nodes": [],
                    "cache_nodes": [],
                    "data_node": rs_nodes[j],
                    "stripe_id": stripe_id,
                    "rs_nodes": rs_nodes,
                    "parity_nodes": parity_nodes
                }
                f.write(json.dumps(row, ensure_ascii=False) + "\n")
                exported += 1

            stripe_id += 1

    print("Done.")
    print(f"Exported chunks = {exported}")
    print(f"RS stripes = {stripe_id}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()