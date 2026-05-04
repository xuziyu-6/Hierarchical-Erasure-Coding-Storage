import json
from pathlib import Path
from collections import defaultdict

IN_PATH = Path("../outputs/memory_chunks.jsonl")
OUT_PATH = Path("../outputs/memory_chunks_labeled.jsonl")


def load_chunks(path):
    chunks = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            chunks.append(json.loads(line))
    return chunks


def main():
    chunks = load_chunks(IN_PATH)

    # 先找出每个 sample 的最大 session_id
    latest_session = defaultdict(int)
    for chunk in chunks:
        sample_id = chunk["sample_id"]
        session_id = chunk["session_id"]
        if session_id > latest_session[sample_id]:
            latest_session[sample_id] = session_id

    hot_count = 0
    cold_count = 0

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)

    with OUT_PATH.open("w", encoding="utf-8") as out:
        for chunk in chunks:
            sample_id = chunk["sample_id"]
            session_id = chunk["session_id"]
            max_session = latest_session[sample_id]

            # 第一版：最新 session 视为 hot，其余为 cold
            if session_id == max_session:
                chunk["tier"] = "hot"
                chunk["hotness"] = 1.0
                hot_count += 1
            else:
                chunk["tier"] = "cold"
                chunk["hotness"] = 0.0
                cold_count += 1

            out.write(json.dumps(chunk, ensure_ascii=False) + "\n")

    total = hot_count + cold_count
    hot_ratio = hot_count / total * 100 if total else 0
    cold_ratio = cold_count / total * 100 if total else 0

    print(f"Done. total = {total}")
    print(f"hot = {hot_count} ({hot_ratio:.2f}%)")
    print(f"cold = {cold_count} ({cold_ratio:.2f}%)")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
