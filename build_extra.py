"""Generate optional exact-match entries from a local DualCaption parallel table."""
import argparse
from collections import Counter, defaultdict
from contextlib import closing
from pathlib import Path
import re
import sqlite3


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path, help="story.db")
    parser.add_argument("--index", type=Path, default=Path("index.tsv"))
    parser.add_argument("-o", "--output", type=Path, default=Path("extra.tsv"))
    args = parser.parse_args()
    if args.output.resolve() in (args.index.resolve(), args.database.resolve()):
        parser.error("Use a separate output file")
    with args.index.open(encoding="utf-8") as src:
        existing = {line.partition("\t")[0] for line in src}
    choices = defaultdict(Counter)
    uri = args.database.resolve().as_uri() + "?mode=ro"
    with closing(sqlite3.connect(uri, uri=True)) as db:
        for zh, en in db.execute("select zh, en from parallel"):
            if not zh or not en or re.search("[0-9a-zA-Z]", zh):
                continue
            key = re.sub("[^一-龥]", "", zh)
            if key in existing or len(key) < 2:
                continue
            value = " ".join(en.split())
            if re.search("[A-Za-z]", value) and len(value) <= max(42, len(key) * 10):
                choices[key][value] += 1
    count = 0
    with args.output.open("w", encoding="utf-8") as out:
        for key, values in choices.items():
            value, occurrences = values.most_common(1)[0]
            if len(values) > 1 and occurrences < 2:
                continue
            print(key, value, sep="\t", file=out)
            count += 1
    print(f"{count} entries written to {args.output}")


if __name__ == "__main__":
    main()
