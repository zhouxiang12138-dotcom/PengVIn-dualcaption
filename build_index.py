"""Build a UTF-8 index from explicit, read-only DualCaption cue databases."""
import argparse
import re
import sqlite3
from contextlib import closing
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("databases", type=Path, nargs="+", help="story.db, timed-*.db")
    parser.add_argument("-o", "--output", type=Path, default=Path("index.tsv"))
    args = parser.parse_args()
    if args.output.resolve() in {db.resolve() for db in args.databases}:
        parser.error("The output cannot be an input database")
    data = {}
    for path in args.databases:
        uri = path.resolve().as_uri() + "?mode=ro"
        with closing(sqlite3.connect(uri, uri=True)) as db:
            if db.execute("pragma quick_check").fetchone() != ("ok",):
                parser.error(f"Invalid database: {path}")
            query = "select src,dest from cue where src >= 'z' and src<'{'"
            for zh, en in db.execute(query):
                key = re.sub("[^一-龥]", "", zh)
                if len(key) < 3:
                    continue
                value = " ".join(en.split())
                if data.setdefault(key, value) != value:
                    data[key] = None
    count = sum(bool(v) for v in data.values())
    if not count:
        parser.error("No usable Chinese-English pairs")
    with args.output.open("w", encoding="utf-8") as out:
        for key, value in data.items():
            if value:
                print(key, value, sep="\t", file=out)
    print(f"{count} entries written to {args.output}")


if __name__ == "__main__":
    main()
