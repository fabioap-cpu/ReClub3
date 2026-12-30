"""Import MC3 HLSL captures after checking their compiled output byte-for-byte."""

import argparse
import csv
from hashlib import sha256
import io
from pathlib import Path
import re
import tempfile

import build
from build import source_key


def tidy_pixel(source):
    """Expand stage expressions and remove unused combiner temporaries within each block."""
    result = []
    depth = 0
    source = re.sub(r"^\{ (float3 c3 = .*?;) (float c1 = .*?;) (.*?;) \}$",
                    r"{\n\1\n\2\n\3\n}", source, flags=re.M)
    source = source.replace("255.0); float4 delta =", "255.0);\nfloat4 delta =")
    lines = source.splitlines()
    for i, raw in enumerate(lines):
        line = raw.strip()
        unused = re.match(r"float3? (abc|cdc|msc|aba|cda|msa) =", line)
        if unused:
            name = re.compile(r"\b" + unused[1] + r"\b")
            if not any(name.search(s) for s in lines[i+1:lines.index("}", i+1)]):
                continue
        if line.startswith("}"):
            depth -= 1
        if line.startswith(("float4 main(", "float4 outc =", "float4 r0 =")) or line == "{":
            result.append("")
        result.append(("    " * depth + line).rstrip())
        if line.endswith("{"):
            depth += 1
    return "\n".join(result) + "\n"


def edited(stage, source, shared):
    """Factor exactly matching blocks into local includes. Keep alternative layouts intact."""
    def share(text, pattern, name, replacement=None):
        match = re.search(pattern, text, re.S)
        if not match:
            return text
        content = match.group(0) if replacement is None else replacement
        if shared.setdefault("common/" + name + ".hlsli", content) != content:
            return text
        return text[:match.start()] + f'#include "../common/{name}.hlsli"\n' + text[match.end():]

    text = source.decode("utf-8")
    if stage == "ps":
        text = tidy_pixel(text)
    quad = "noperspective float4 e : TEXCOORD5;" in text
    text = share(text, r"\A\s*struct VOut \{.*?\};\n", "QuadInterface" if quad else "Interface")
    text = share(text, r"cbuffer VC : register\(b0\).*?float4 zparams;\n\};\n", "Constants")
    if stage == "ps":
        text = share(text, r"// unorm to byte.*?void alphatest\(.*?\n\}\n", "Sampling")
        text = share(text, r"Texture2D tex0 : register\(t0\);.*?smp3 : register\(s3\);\n", "Textures")
    elif stage == "vs":
        text = share(text, r"float4 mac_mul\(.*?float fogfactor\(.*?\n\}\n", "VertexMath")
        text = share(text, r"float ReversedClip\(.*?\n\}\n", "ReversedDepth")
        text = share(text, r"    int a0 = 0;\n.*?    float4 oT0 = .*?;\n", "VertexState")
    return text


def family(stage, source):
    if stage == "vs":
        if b"float4 rhw = " in source:
            return "Screen"
        if b"o.pos = cp;" in source:
            return "Transform"
        return "Program"
    if b"float4 delta = " in source:
        return "Signed"
    if b"noperspective float4 e : TEXCOORD5;" in source:
        return "Quad"
    return "Layers" if b"float4 cur = v0" in source else "Combiner"


class Library:
    def __init__(self):
        if (build.LIBRARY / "inventory.tsv").is_file():
            self.sources, self.aliases = build.index()
        else:
            self.sources, self.aliases = {}, {"vs": {}, "ps": {}}
        self.shared = {
            "common/" + file.name: file.read_text(encoding="utf-8")
            for file in (build.LIBRARY / "common").glob("*.hlsli")
        }
        self.files = {}
        self.compiler = build.make_compiler()
        self.originals = {}

    def add(self, stage, entry, source, key=None, name=None):
        profile = stage + "_5_0"
        identity = source_key(profile, entry, source)
        if key is not None:
            if self.aliases[stage].setdefault(key, identity) != identity:
                raise ValueError(f"Different source for key {stage}_{key:016x}")
        if self.originals.setdefault(identity, source) != source:
            raise ValueError(f"Source collision for {identity:016x}")
        if identity in self.sources:
            return identity

        if name:
            file = "passes/" + name + ".hlsl"
        else:
            folder = "vertex" if stage == "vs" else "pixel"
            file = f"{folder}/{family(stage, source)}_{identity:016x}.hlsl"
        if name and stage != "gs":
            text = source.decode("utf-8")
        else:
            text = edited(stage, source, self.shared)
        if self.files.setdefault(file, text) != text:
            raise ValueError(f"Duplicate shader file {file}")
        expanded = re.sub(r'^\s*#include "\.\./(common/[^"]+)"\s*$', lambda m: self.shared[m[1]], text, flags=re.M)
        original = self.compiler(profile, entry, source)
        compiled = self.compiler(profile, entry, expanded.encode("utf-8"))
        if original != compiled:
            raise ValueError(f"DXBC differs after editing {file}")
        self.sources[identity] = build.Shader(stage, identity, entry, file, sha256(original).hexdigest())
        return identity

    def captures(self, roots):
        seen = {}
        for folder in roots:
            if not folder.is_dir():
                raise ValueError(f"Not a capture folder: {folder}")
            for path in sorted(folder.rglob("*.hlsl")):
                match = re.fullmatch(r"(vs|ps)_([0-9a-fA-F]{16})\.hlsl", path.name)
                if not match:
                    continue
                stage, token = match.groups()
                key = int(token, 16)
                source = path.read_bytes().replace(b"\r\n", b"\n")
                if seen.setdefault((stage, key), source) != source:
                    raise ValueError(f"Inconsistent captures for {path.name}")
        for (stage, key), source in sorted(seen.items()):
            self.add(stage, "main", source, key)
        # A declaration can acquire a different address between runs. Its
        # canonical alias comes from the full host layout, never from guessing
        # the handle or reconstructing unused fields from a shader filename.
        checked = 0
        for folder in roots:
            for path in sorted(folder.rglob("programs.tsv")):
                with path.open(encoding="utf-8-sig", newline="") as stream:
                    rows = csv.DictReader(stream, delimiter="\t")
                    if not {"stage", "key", "source"}.issubset(rows.fieldnames or ()):
                        raise ValueError(f"Unrecognised program telemetry: {path.name}")
                    for row in rows:
                        stage = row["stage"]
                        if stage not in self.aliases:
                            continue
                        raw = build.read_id(row["key"])
                        source = build.read_id(row["source"])
                        shader = self.sources.get(source)
                        if not shader or shader.stage != stage:
                            raise ValueError(f"Unrecognised {stage} source {source:016x}, include its HLSL capture")
                        candidates = [raw]
                        canonical = row.get("canonical", "")
                        if stage == "vs" and canonical and canonical != "-":
                            key = build.read_id(canonical)
                            if key:
                                candidates.append(key)
                        for candidate in candidates:
                            if self.aliases[stage].setdefault(candidate, source) != source:
                                raise ValueError(f"Contradictory alias for {stage}_{candidate:016x}")
                        checked += 1
        if not seen and not checked:
            raise ValueError("No capture HLSL or programs.tsv entries")
        return len(seen)

    def table(self):
        out = io.StringIO()
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(build.HEADER)
        direct = set()
        for stage, aliases in self.aliases.items():
            for key, identity in sorted(aliases.items()):
                shader = self.sources[identity]
                direct.add(identity)
                writer.writerow((stage, f"{key:016x}", f"{identity:016x}", shader.entry, shader.file, shader.checksum))
        for identity in sorted(set(self.sources) - direct):
            shader = self.sources[identity]
            writer.writerow((shader.stage, "-", f"{identity:016x}", shader.entry, shader.file, shader.checksum))
        return out.getvalue()

    def save(self):
        changes = {}
        for name, value in (self.shared | self.files).items():
            path = build.LIBRARY / name
            if path.exists():
                if path.read_text(encoding="utf-8") != value:
                    raise ValueError(f"Refusing to overwrite {name}")
            else:
                changes[path] = value
        changes[build.LIBRARY / "inventory.tsv"] = self.table()
        for path, value in changes.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False, encoding="utf-8", newline="\n") as f:
                f.write(value)
            Path(f.name).replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+")
    parser.add_argument("--write", action="store_true", help="commit newly verified HLSL and aliases")
    args = parser.parse_args()
    bank = Library()
    before = len(bank.sources), sum(map(len, bank.aliases.values()))
    count = bank.captures(args.captures)
    after = len(bank.sources), sum(map(len, bank.aliases.values()))
    print(f"Checked {count} captured HLSL files. Found {after[0]-before[0]} new sources and {after[1]-before[1]} new aliases.")
    if args.write and after != before:
        bank.save()
        import describe
        describe.write()


if __name__ == "__main__":
    main()
