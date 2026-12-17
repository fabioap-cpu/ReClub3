"""Verify the known Remix translation without saving or distributing any game bytes."""
import argparse
import hashlib
from pathlib import Path
import re

parser = argparse.ArgumentParser()
parser.add_argument("generated", type=Path, nargs="?", default=Path("generated/game"))
parser.add_argument("--log", type=Path, help="Compiler output from this translation")
args = parser.parse_args()
root = args.generated
mapping = (root / "x86_func_mapping.cpp").read_bytes()
entries = re.findall(rb"\{0x([A-F0-9]+)u, sub_", mapping)
# Checked against the original build and a separate pass with gap_fill disabled.
expected = "b542142783037298ff5a7b157dca69e14990c48860ccdd223e085606f7ac415b"
errors = []
if args.log:
    log = args.log.read_text(encoding="utf-8", errors="replace")
    results = re.findall(r"overlapping decodes: (\d+)", log)
    if not results or any(int(n) for n in results):
        errors.append("Missing or nonzero overlap count in compiler log.")
if hashlib.sha256(b"\n".join(entries)).hexdigest() != expected:
    errors.append("Unexpected function map. Review added or removed entries for the Remix XBE.")
parts = set(root.glob("x86_recomp.*.cpp"))
if parts != {root / f"x86_recomp.{i}.cpp" for i in range(128)}:
    errors.append("Expected all 128 translation units.")
bodies = []
for part in sorted(parts):
    data = part.read_bytes()
    bodies.extend(re.findall(rb"X86_FUNC\(__imp__sub_([A-F0-9]+)\)", data))
    count = data.count(b"unimplemented:")
    if count:
        errors.append(f"{part.name} has {count} unimplemented instructions.")
if sorted(int(x, 16) for x in bodies) != sorted(int(x, 16) for x in entries):
    errors.append("Generated functions and dispatch table differ.")
if errors:
    raise SystemExit("\n".join(errors))
print(f"Remix OK: {len(parts)} translation units, {len(entries)} functions, no unimplemented instructions.")
