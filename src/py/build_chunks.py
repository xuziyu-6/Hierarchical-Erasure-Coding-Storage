import json
import re
from pathlib import Path

DATA_PATH = Path("../data/locomo10.json")
OUT_PATH = Path("../outputs/memory_chunks.jsonl")


def extract_session_num(key: str):
    m = re.match(r"session_(\d+)$", key)
    if m:
        return int(m.group(1))
    return None


def main():
    with DATA_PATH.open("r", encoding="utf-8") as f:
        data = json.load(f)

    if not isinstance(data, list):
        raise ValueError("locomo10.json 顶层不是 list，请检查数据文件")

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)

    total_chunks = 0
    global_order = 0

    with OUT_PATH.open("w", encoding="utf-8") as out:
        for sample_idx, sample in enumerate(data):
            if not isinstance(sample, dict):
                print(f"[WARN] sample_{sample_idx} 不是 dict，跳过")
                continue

            sample_id = sample.get("sample_id", f"sample_{sample_idx}")
            conversation = sample.get("conversation", {})

            if not isinstance(conversation, dict):
                print(f"[WARN] {sample_id} 的 conversation 不是 dict，跳过")
                continue

            # 找出所有 session_n
            session_keys = []
            for key in conversation.keys():
                session_num = extract_session_num(key)
                if session_num is not None:
                    session_keys.append((session_num, key))

            session_keys.sort(key=lambda x: x[0])

            if not session_keys:
                print(f"[WARN] {sample_id} 没找到 session_n 字段")
                continue

            for session_num, session_key in session_keys:
                turns = conversation.get(session_key, [])
                session_time = conversation.get(f"session_{session_num}_date_time", "")

                if not isinstance(turns, list):
                    print(f"[WARN] {sample_id} 的 {session_key} 不是 list，跳过")
                    continue

                for turn_idx, turn in enumerate(turns):
                    if not isinstance(turn, dict):
                        continue

                    speaker = str(turn.get("speaker", ""))
                    text = str(turn.get("text", "")).strip()
                    dia_id = str(turn.get("dia_id", ""))
                    # LoCoMo 里 turn 本身没有独立 timestamp，就先继承 session 时间
                    timestamp = str(session_time)

                    if not text:
                        continue

                    chunk = {
                        "chunk_id": f"{sample_id}_s{session_num}_t{turn_idx}",
                        "sample_id": sample_id,
                        "sample_index": sample_idx,
                        "session_id": session_num,
                        "session_key": session_key,
                        "turn_id": turn_idx,
                        "global_order": global_order,
                        "dia_id": dia_id,
                        "speaker": speaker,
                        "text": text,
                        "timestamp": timestamp,
                        "length_chars": len(text),
                        "tier": "unknown",
                        "hotness": 0.0,
                    }

                    out.write(json.dumps(chunk, ensure_ascii=False) + "\n")
                    total_chunks += 1
                    global_order += 1

    print(f"Done. total_chunks = {total_chunks}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()