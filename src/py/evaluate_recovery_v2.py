import json
from pathlib import Path
from itertools import combinations

LAYOUT_PATH = Path("../outputs/storage_layout_v3.jsonl")
OUT_PATH = Path("../outputs/recovery_report_v2.json")

NUM_NODES = 12
FAILURE_COUNT = 2


def load_records(path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def evaluate_failure(records, failed_nodes):
    failed_nodes = set(failed_nodes)

    total_real_chunks = 0
    recovered_chunks = 0
    lost_chunks = []

    for rec in records:
        # 恢复只看 RS 持久层
        if rec["record_type"] != "rs_stripe":
            continue

        lost_block_count = 0
        real_data_chunk_ids = []

        for blk in rec["data_chunks"]:
            if not blk["is_padding"]:
                total_real_chunks += 1
                real_data_chunk_ids.append(blk["chunk_id"])
            if blk["node"] in failed_nodes:
                lost_block_count += 1

        for p in rec["parity_blocks"]:
            if p["node"] in failed_nodes:
                lost_block_count += 1

        if lost_block_count <= rec["m"]:
            recovered_chunks += len(real_data_chunk_ids)
        else:
            lost_chunks.extend(real_data_chunk_ids)

    recovery_rate = (
        recovered_chunks / total_real_chunks * 100 if total_real_chunks else 0.0
    )

    return {
        "failed_nodes": sorted(list(failed_nodes)),
        "total_real_chunks": total_real_chunks,
        "recovered_chunks": recovered_chunks,
        "lost_chunks_count": len(lost_chunks),
        "recovery_rate": recovery_rate,
        "lost_chunks_sample": lost_chunks[:10],
    }


def main():
    records = load_records(LAYOUT_PATH)

    all_results = []
    for failed_nodes in combinations(range(NUM_NODES), FAILURE_COUNT):
        result = evaluate_failure(records, failed_nodes)
        all_results.append(result)

    worst = min(all_results, key=lambda x: x["recovery_rate"])
    all_ok = all(r["recovery_rate"] == 100.0 for r in all_results)

    summary = {
        "num_nodes": NUM_NODES,
        "failure_count": FAILURE_COUNT,
        "num_cases": len(all_results),
        "all_cases_100_percent": all_ok,
        "worst_case": worst,
    }

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Checked cases = {len(all_results)}")
    print(f"All 100% = {all_ok}")
    print(f"Worst case = {worst['failed_nodes']}, recovery = {worst['recovery_rate']:.2f}%")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
