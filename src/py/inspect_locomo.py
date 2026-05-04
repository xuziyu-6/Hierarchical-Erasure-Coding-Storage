import json
from pathlib import Path

data_path = Path("../data/locomo10.json")

with data_path.open("r", encoding="utf-8") as f:
    data = json.load(f)

print(f"type(data) = {type(data)}")
if isinstance(data, list):
    print(f"len(data) = {len(data)}")
    if len(data) > 0:
        first = data[0]
        print(f"type(data[0]) = {type(first)}")
        if isinstance(first, dict):
            print("keys(data[0]) =", list(first.keys()))
            for k, v in first.items():
                print(f"\n--- key: {k} ---")
                print(f"type = {type(v)}")
                if isinstance(v, list):
                    print(f"len = {len(v)}")
                    if len(v) > 0:
                        print("first item type =", type(v[0]))
                        print("first item preview =", str(v[0])[:500])
                else:
                    print("preview =", str(v)[:500])
