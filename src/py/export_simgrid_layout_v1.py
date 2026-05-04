import json
from pathlib import Path

IN_PATH = Path("../../outputs/storage_layout_v3.jsonl")
OUT_PATH = Path("../../outputs/simgrid_layout_v1.jsonl")


def load_jsonl(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def main():
    records = load_jsonl(IN_PATH)

    chunk_map = {}

    # 先处理 RS 持久层
    for rec in records:
        if rec["record_type"] != "rs_stripe":
            continue

        stripe_id = rec["stripe_id"]
        rs_nodes = rec["nodes"]
        parity_nodes = [p["node"] for p in rec["parity_blocks"]]

        for blk in rec["data_chunks"]:
            if blk["is_padding"]:
                continue

            chunk_id = blk["chunk_id"]
            chunk_map[chunk_id] = {
                "chunk_id": chunk_id,
                "size": blk["size"],
                "tier": blk["tier"],
                "stripe_id": stripe_id,
                "data_node": blk["node"],
                "rs_nodes": rs_nodes,
                "parity_nodes": parity_nodes,
                "cache_nodes": []
            }

    # 再处理 hot cache
    for rec in records:
        if rec["record_type"] != "hot_cache":
            continue

        chunk_id = rec["chunk_id"]
        if chunk_id in chunk_map:
            chunk_map[chunk_id]["cache_nodes"] = rec["cache_nodes"]

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        for chunk_id in sorted(chunk_map.keys()):
            f.write(json.dumps(chunk_map[chunk_id], ensure_ascii=False) + "\n")

    print("Done.")
    print(f"Exported chunks = {len(chunk_map)}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
