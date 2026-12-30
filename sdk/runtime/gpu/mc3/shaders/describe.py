"""Document shader families without changing the HLSL or the 2006 program identities."""
import argparse
from collections import Counter
import csv
import io
from pathlib import Path
import re

import build

TARGET = build.LIBRARY / "semantics.tsv"


def list_field(items):
    return ",".join(sorted(set(items), key=int)) or "-"


def describe():
    sources, aliases = build.index()
    counts = Counter(k for table in aliases.values() for k in table.values())
    stream = io.StringIO()
    table = csv.writer(stream, delimiter="\t", lineterminator="\n")
    table.writerow(("source", "stage", "family", "aliases", "attributes", "samples", "projected",
                    "texels", "target_shift", "spread", "kill_zero_alpha", "alpha_test", "signed", "quad"))
    for identity, shader in sorted(sources.items()):
        text = build.expand(build.LIBRARY / shader.file)
        text = re.sub(r"//[^\n]*", "", text)
        family = Path(shader.file).stem.split("_")[0]
        if shader.file.startswith("passes/"):
            table.writerow((f"{identity:016x}", shader.stage, family, counts[identity], *(["-"] * 10)))
            continue
        attributes = re.findall(r":\s*ATTR(\d+)\b", text)
        slots = re.findall(r"(?:\btex(\d+)\.Sample|\b(?:shadow|spreadtap)\(tex(\d+),)", text)
        reads = [a or b for a, b in slots]
        projected = re.findall(r"\btc(\d+)\.xy / tc\1\.w", text)
        texels = re.findall(r"/ texsize\[(\d+)\]\.xy", text)
        shift = re.findall(r"\brtshift\[(\d+)\]\s*\*", text)
        spread = re.findall(r"\bspreadtap\(tex(\d+),", text)
        kill = re.findall(r"if \(t(\d+)\.a == 0\) discard;", text)
        signed = "negative" if "max(-delta, 0.0)" in text else "positive" if "max(delta, 0.0)" in text else "-"
        fields = [attributes, reads, projected, texels, shift, spread, kill]
        table.writerow((f"{identity:016x}", shader.stage, family, counts[identity], *map(list_field, fields),
                        int("alphatest(outc.a)" in text), signed, int("noperspective float4 e" in text)))
    return stream.getvalue()


def write():
    TARGET.write_bytes(describe().encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="check the current semantic index without writing it")
    args = parser.parse_args()
    if args.check:
        if TARGET.read_text(encoding="utf-8") != describe():
            raise SystemExit("semantics.tsv is stale")
    else:
        write()


if __name__ == "__main__":
    main()
