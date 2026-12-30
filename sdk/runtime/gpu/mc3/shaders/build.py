"""Build the MC3 Direct3D 12 shader library offline from human-readable HLSL."""

import argparse
import csv
import ctypes as ct
from dataclasses import dataclass
from hashlib import sha256
import os
from pathlib import Path
import re
import struct
import tempfile

LIBRARY = Path(__file__).resolve().parent
HEADER = ("stage", "key", "source", "entry", "file", "dxbc_sha256")
INCLUDE = re.compile(r'^\s*#include\s+"([^"]+)"\s*$')


@dataclass(frozen=True)
class Shader:
    stage: str
    source: int
    entry: str
    file: str
    checksum: str


MASK = (1 << 64) - 1
MAGIC = 0x9E3779B97F4A7C15
SALT = 0xE7037ED1A0B428DB


def mix(a, b):
    value = a * b
    return (value ^ (value >> 64)) & MASK


def gpu_hash(data, seed=1469598103934665603):
    """Match gpu::Hash, including the overlapping reads of the 8..15 byte tail."""
    seed ^= MAGIC
    n = len(data)
    for x, y in struct.iter_unpack("<QQ", data[:n & ~15]):
        seed = mix(x ^ SALT, y ^ seed)
    tail = n & 15
    if tail:
        x = int.from_bytes(data[n-tail:n-tail+8], "little")
        y = int.from_bytes(data[-8:], "little") if tail >= 8 else 0
        seed = mix(x ^ SALT, y ^ seed ^ tail)
    return mix(seed ^ MAGIC, n ^ SALT)


def source_key(profile, entry, source):
    return gpu_hash(source, gpu_hash(entry.encode("ascii"), gpu_hash(profile.encode("ascii"))))


def read_id(text):
    if not re.fullmatch(r"[a-fA-F0-9]{16}", text):
        raise ValueError(f"Expected a 64-bit shader ID, found {text!r}")
    return int(text, 16)


def index():
    sources = {}
    aliases = {"vs": {}, "ps": {}}
    with (LIBRARY / "inventory.tsv").open(encoding="utf-8", newline="") as stream:
        rows = csv.reader(stream, delimiter="\t")
        if tuple(next(rows)) != HEADER:
            raise ValueError("Invalid shader inventory header")
        for stage, key, source, entry, filename, checksum in rows:
            identity = read_id(source)
            if stage not in ("vs", "ps", "gs") or not re.fullmatch(r"\w+", entry):
                raise ValueError(f"Invalid shader stage or entry point in {filename}")
            if not re.fullmatch(r"[0-9a-f]{64}", checksum):
                raise ValueError(f"Invalid DXBC checksum for {filename}")
            shader = Shader(stage, identity, entry, filename, checksum)
            if sources.setdefault(identity, shader) != shader:
                raise ValueError(f"Conflicting source {source}")
            if key != "-":
                state = read_id(key)
                if stage not in aliases or state in aliases[stage]:
                    raise ValueError(f"Invalid or duplicate alias {stage}_{key}")
                aliases[stage][state] = identity
    return sources, aliases


def expand(path, parents=(), root=LIBRARY):
    """Resolve local includes without allowing files outside the shader library."""
    path = path.resolve()
    if path in parents or not path.is_relative_to(root):
        raise ValueError(f"Invalid include: {path.name}")
    result = []
    for line in path.read_text(encoding="utf-8-sig").splitlines(keepends=True):
        match = INCLUDE.fullmatch(line)
        if match:
            if Path(match[1]).anchor:
                raise ValueError(f"Expected a relative include in {path.name}")
            included = expand(path.parent / match[1], parents + (path,), root)
            result.append(included if included.endswith("\n") else included + "\n")
        else:
            result.append(line)
    return "".join(result)


def dxbc_stage(data):
    if len(data) < 32 or data[:4] != b"DXBC":
        raise ValueError("Invalid DXBC header")
    size, count = struct.unpack_from("<II", data, 24)
    if size != len(data) or count > (size-32) // 4:
        raise ValueError("Invalid DXBC file size or chunk list")
    stages = []
    for (offset,) in struct.iter_unpack("<I", data[32:32+4*count]):
        tag, length = struct.unpack_from("<4sI", data, offset)
        if offset+8+length > size:
            raise ValueError("Invalid DXBC chunk size")
        if tag in (b"SHDR", b"SHEX"):
            token, = struct.unpack_from("<I", data, offset+8)
            if (token & 255) != 0x50 or (token >> 16) > 2:
                raise ValueError("Expected Shader Model 5.0 vertex, pixel or geometry shader")
            stages.append(("ps", "vs", "gs")[token >> 16])
    if len(stages) != 1:
        raise ValueError("Expected one program in DXBC")
    return stages[0]


def take_blob(pointer):
    if not pointer:
        return b""
    vtable = ct.cast(pointer, ct.POINTER(ct.POINTER(ct.c_void_p))).contents
    get_address = ct.WINFUNCTYPE(ct.c_void_p, ct.c_void_p)(vtable[3])
    get_size = ct.WINFUNCTYPE(ct.c_size_t, ct.c_void_p)(vtable[4])
    release = ct.WINFUNCTYPE(ct.c_ulong, ct.c_void_p)(vtable[2])
    try:
        return ct.string_at(get_address(pointer), get_size(pointer))
    finally:
        release(pointer)


def make_compiler():
    # LOAD_LIBRARY_SEARCH_SYSTEM32 keeps DLL resolution out of the game directory.
    compile_shader = ct.WinDLL("d3dcompiler_47.dll", winmode=0x800).D3DCompile
    blob = ct.POINTER(ct.c_void_p)
    compile_shader.argtypes = [ct.c_char_p, ct.c_size_t, ct.c_char_p, ct.c_void_p, ct.c_void_p,
                               ct.c_char_p, ct.c_char_p, ct.c_uint, ct.c_uint, blob, blob]
    compile_shader.restype = ct.c_long

    def compile_source(profile, entry, source):
        data, log = ct.c_void_p(), ct.c_void_p()
        # D3DCOMPILE_OPTIMIZATION_LEVEL1 is zero, as in D3D12Backend::Compile.
        hr = compile_shader(source, len(source), None, None, None, entry.encode(), profile.encode(),
                            0, 0, ct.byref(data), ct.byref(log))
        code = take_blob(data)
        diagnostics = take_blob(log)
        if hr < 0:
            raise RuntimeError(f"{profile}/{entry}: {diagnostics.decode(errors='replace')}")
        if dxbc_stage(code) != profile[:2]:
            raise ValueError("Wrong DXBC program type")
        return code

    return compile_source


# Source identities select explicit Remaster programs. Pixel inputs describe
# the physical texture count and any extra surface interpretation.
PIXEL_PROGRAMS = {
    0xCD5E8D9111E3AD08: ("WaterSurface.hlsl", 0, ""),
    0x5AFABBCB9BBBD2AF: ("Plate.hlsl", 1, ""),
    0x6840EBF58F932A3D: ("Paint.hlsl", 3, ""),
    0x8C642A35F6609269: ("Glass.hlsl", 2, ""),
    0x6E0C9E471D80CC82: ("Metal.hlsl", 1, ""),
    0xD02E5AE370EB0F51: ("RoadLayers.hlsl", 2, "MC3_ROAD_LAYERS"),
    0x66F7798ACE2786B6: ("LitSurface.hlsl", 1, "MC3_SURFACE_TINT"),
    0xB0557A7C49941005: ("LitSurface.hlsl", 1, "MC3_SURFACE_TINT"),
    0xF8021E027F189EB0: ("FacadeOverlay.hlsl", 2, "MC3_CITY_GLOW"),
    0xFE4EDF84AEEEA3F3: ("FacadeDirect.hlsl", 1, ""),
    0x65EB947A376EE4BE: ("TrafficBody.hlsl", 1, ""),
}

VIEW_KINDS = {
    "sky_view": ("MC3_VIEW_POSITION", "MC3_SKY_VIEW"),
    "view_position": ("MC3_VIEW_POSITION",),
    "vehicle_view": ("MC3_VEHICLE_VIEW",),
    "traffic_view": ("MC3_VEHICLE_VIEW", "MC3_TRAFFIC_VIEW"),
}

VERTEX_PROGRAMS = {
    0xB0BA4DC14BB73F53: ("SceneVertex.hlsl", "view_position", "MC3_PROJECTED_ROAD"),
    0xE07AA8042AD9EE0E: ("SceneVertex.hlsl", "view_position", ""),
    0x8B9C7ADC275C8DCF: ("SceneVertex.hlsl", "view_position", "MC3_DOUBLE_UV"),
    0x841D722231D75196: ("SkyVertex.hlsl", "sky_view", ""),
    0x999DB1D170176611: ("SceneVertex.hlsl", "view_position", "MC3_PROJECTED_ROAD"),
    0x9C363A605C7F4AA1: ("SceneVertex.hlsl", "view_position", "MC3_DOUBLE_UV"),
    0x9D767D58FCC3E03C: ("SceneVertex.hlsl", "view_position", ""),
    0x35898A5A504C50A9: ("VehicleVertex.hlsl", "vehicle_view", "MC3_BODY_PAINT"),
    0x8CF24BDC4CA71937: ("VehicleVertex.hlsl", "vehicle_view", ""),
    0xD0F2E656BB8639B4: ("VehicleVertex.hlsl", "traffic_view", ""),
}


def material_program(name):
    """Expand a known Remaster entry and its shared input/math includes."""
    return expand(LIBRARY / "remaster" / "programs" / name)


def material_vertex(vh, kind):
    filename, expected, layout = VERTEX_PROGRAMS[vh]
    if kind != expected:
        raise ValueError(f"{vh:016x}: expected {expected}, got {kind}")
    flags = (*VIEW_KINDS[kind], layout)
    return "\n".join([*(f"#define {flag} 1" for flag in flags if flag), material_program(filename)])


def material_pixel(ph, profile, extension, kind=None, gbuffer=False):
    """Build the material entry from explicit inputs, a light response and output policy."""
    if ph not in PIXEL_PROGRAMS:
        raise ValueError(f"No Remaster pixel program for {ph:016x}")
    if gbuffer and kind in (None, "sky_view"):
        raise ValueError("Surface output requires an extended vertex interface")
    # Only inspect the supplied material effect. Coverage belongs to Output.hlsli.
    effect = re.sub(r"//[^\n]*|/\*.*?\*/", "", extension, flags=re.S)
    if re.search(r"\b(?:discard\b|clip\s*\()", effect):
        raise ValueError("Material code must leave coverage to the output stage")
    filename, count, layout = PIXEL_PROGRAMS[ph]
    lines = [f"#define MC3_PROFILE {profile}", f"#define MC3_TEXTURE_COUNT {count}"]
    if layout:
        lines.append(f"#define {layout} 1")
    if kind is not None:
        lines.extend(f"#define {flag} 1" for flag in VIEW_KINDS[kind])
    if gbuffer:
        lines.append("#define MC3_GBUFFER 1")
    lines.extend(f"#define MC3_HAS_T{i} {int(i < count)}" for i in range(4))
    return "\n".join([*lines, material_program("Surface.hlsli"), extension,
                      material_program(filename), material_program("Output.hlsli")])


def vertex_profiles(path, profiles_path, sources, materials):
    """Each PS profile uses one interface and accepts only its listed original VS programs."""
    if path is None:
        folder = profiles_path.parent if profiles_path else LIBRARY / "remaster"
        path = folder / "vertices.tsv"
        if not path.exists():
            return {}
    result = {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.reader(stream, delimiter="\t")
        if tuple(next(rows, ())) != ("profile", "source", "vertex", "kind"):
            raise ValueError("Invalid vertex profile header")
        for row in rows:
            if not row:
                continue
            number, original, vertex, kind = row
            if not re.fullmatch(r"[1-9][0-9]{0,9}", number):
                raise ValueError(f"Bad vertex profile {number!r}")
            key = read_id(original), int(number)
            if key not in materials or kind not in VIEW_KINDS:
                raise ValueError(f"Unknown material profile or interface {row!r}")
            vh = read_id(vertex)
            shader = sources.get(vh)
            if (not shader or shader.stage != "vs" or shader.entry != "main"
                    or (kind == "sky_view" and key != (0x66F7798ACE2786B6, 8))
                    or vh not in VERTEX_PROGRAMS or VERTEX_PROGRAMS[vh][1] != kind):
                raise ValueError(f"Not a compatible vertex shader: {vertex}")
            expected, allowed = result.setdefault(key, (kind, set()))
            if kind != expected or vh in allowed:
                raise ValueError(f"Duplicate or conflicting material vertex {row!r}")
            allowed.add(vh)
    return result


def material_profiles(path, sources):
    """Whitelist original pixel source and numeric material profile pairs."""
    profiles = {}
    if path is None:
        path = LIBRARY / "remaster" / "profiles.tsv"
        if not path.exists():
            return profiles
    root = path.resolve().parent
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.reader(stream, delimiter="\t")
        if tuple(next(rows, ())) != ("profile", "source", "file"):
            raise ValueError("Invalid material profile header")
        for row in rows:
            if not row:
                continue
            number, original, filename = row
            if not re.fullmatch(r"[1-9][0-9]{0,9}", number) or int(number) > 0xFFFFFFFF:
                raise ValueError(f"Bad material profile {number!r}")
            ph = read_id(original)
            shader = sources.get(ph)
            if (not shader or shader.stage != "ps" or shader.entry != "main"
                    or ph not in PIXEL_PROGRAMS):
                raise ValueError(f"Not a game pixel shader: {original}")
            key = ph, int(number)
            if key in profiles:
                raise ValueError(f"Duplicate material profile {number} for {original}")
            if Path(filename).anchor or not filename.endswith(".hlsli"):
                raise ValueError(f"Expected a relative .hlsli path, got {filename!r}")
            profiles[key] = expand(root / filename, root=root)
    return profiles


def compile_materials(manifest, linked, compile_shader, blobs, used_ids, gbuffer):
    """Compile the two native Remaster stages without an Original HLSL dependency."""
    materials = {}
    vertex_programs = {}
    pairs = {}
    for (ph, profile), (kind, allowed) in sorted(linked.items()):
        for vh in sorted(allowed):
            if (vh, kind) not in vertex_programs:
                text = material_vertex(vh, kind)
                source = (f"// MC3 source {vh:016x}\n" + text).encode("utf-8")
                code = compile_shader("vs_5_0", "main", source)
                identity = source_key("vs_5_0", "main", source)
                if not identity or identity in used_ids:
                    raise ValueError(f"Vertex identity conflict at {vh:016x} for {kind}")
                used_ids.add(identity)
                name = blobs.setdefault(code, f"dxbc_{len(blobs)}")
                vertex_programs[vh, kind] = (identity, name)
            # Sky direction is interpolated, but the sky has no depth-writing material surface.
            pairs[ph, profile, vh] = (*vertex_programs[vh, kind], gbuffer and kind != "sky_view")
    for (ph, profile), extension in sorted(manifest.items()):
        try:
            kind = linked[ph, profile][0] if (ph, profile) in linked else None
            writes_surface = gbuffer and kind not in (None, "sky_view")
            text = material_pixel(ph, profile, extension, kind, gbuffer=writes_surface)
            # Two original sources may share one cleaned-up HLSL body.
            source = (f"// MC3 source {ph:016x}\n" + text).encode("utf-8")
            code = compile_shader("ps_5_0", "main", source)
        except (ValueError, RuntimeError) as error:
            raise RuntimeError(f"Remaster {ph:016x} profile {profile}: {error}") from error
        identity = source_key("ps_5_0", "main", source)
        if not identity or identity in used_ids:
            raise ValueError(f"Material identity conflict at {ph:016x} profile {profile}")
        used_ids.add(identity)
        name = blobs.setdefault(code, f"dxbc_{len(blobs)}")
        materials[ph, profile] = (identity, name)
    return materials, pairs


def compile_library(verify, profiles=None, vertices=None, gbuffer=True):
    sources, aliases = index()
    manifest = material_profiles(profiles, sources)
    linked = vertex_profiles(vertices, profiles, sources, manifest)
    compile_shader = make_compiler()
    blobs = {}
    names = {}
    for identity, shader in sorted(sources.items()):
        source = expand(LIBRARY / shader.file).encode("utf-8")
        try:
            code = compile_shader(shader.stage + "_5_0", shader.entry, source)
        except RuntimeError as error:
            raise RuntimeError(f"{shader.file}: {error}") from error
        digest = sha256(code).hexdigest()
        if verify and digest != shader.checksum:
            raise ValueError(f"{shader.file}: expected {shader.checksum}, compiled {digest}")
        # Keep distinct source IDs even for identical code. They are part of PsoKey.
        names[identity] = blobs.setdefault(code, f"dxbc_{len(blobs)}")
    if any(not aliases[s] for s in aliases):
        raise ValueError("The shader library is missing a stage")
    materials, pairs = compile_materials(manifest, linked, compile_shader, blobs, set(names), gbuffer)
    print(f"MC3 HLSL: {len(aliases['vs'])} VS and {len(aliases['ps'])} PS aliases, "
          f"{len(names)} sources, {len(materials)} materials, {len(blobs)} unique DXBC blobs, {sum(map(len, blobs))} bytes")
    if pairs:
        print(f"MC3 HLSL: {len(pairs)} material pairs using {len({v[0] for v in pairs.values()})} vertex variants")
    return aliases, names, blobs, materials, pairs


def emit(stream, aliases, names, blobs, materials, pairs=None):
    print("// Generated offline by mc3/shaders/build.py.", file=stream)
    for code, name in blobs.items():
        print(f"alignas(16) constexpr unsigned char {name}[] = {{", file=stream)
        for start in range(0, len(code), 32):
            print("    " + ",".join(map(str, code[start:start+32])) + ",", file=stream)
        print("};", file=stream)
    slots = {key: i for i, key in enumerate(sorted(names))}
    print("constexpr NativeShader kNativeSources[] = {", file=stream)
    for key in slots:
        name = names[key]
        print(f"    {{{name}, sizeof({name}), 0x{key:016x}ULL}},", file=stream)
    print("};", file=stream)
    for stage, table in (("vs", "Vertex"), ("ps", "Pixel")):
        print(f"constexpr NativeAlias kNative{table}Aliases[] = {{", file=stream)
        for key, source in sorted(aliases[stage].items()):
            print(f"    {{0x{key:016x}ULL, {slots[source]}}},", file=stream)
        print("};", file=stream)

    # A PS with extra interpolators can never be selected without a matching VS.
    linked = {(ph, profile) for ph, profile, vh in pairs or ()}
    standalone = materials.keys() - linked
    if standalone:
        print("#define MC3_GENERATED_MATERIAL_TABLE 1", file=stream)
        print("constexpr MaterialBinding kNativeMaterials[] = {", file=stream)
        for ph, profile in sorted(standalone):
            identity, name = materials[ph, profile]
            print(f"    {{0x{ph:016x}ULL, {profile}u, "
                  f"{{{name}, sizeof({name}), 0x{identity:016x}ULL}}}},", file=stream)
        print("};", file=stream)

    if pairs:
        print("#define MC3_GENERATED_MATERIAL_PAIRS 1", file=stream)
        print("constexpr MaterialPairBinding kNativeMaterialPairs[] = {", file=stream)
        for (ph, profile, vh), (vi, vs, gbuffer) in sorted(pairs.items()):
            flag = ", true" if gbuffer else ""
            pi, ps = materials[ph, profile]
            print(f"    {{0x{ph:016x}ULL, {profile}u, 0x{vh:016x}ULL, "
                  f"{{{{{vs}, sizeof({vs}), 0x{vi:016x}ULL}}, "
                  f"{{{ps}, sizeof({ps}), 0x{pi:016x}ULL}}{flag}}}}},", file=stream)
        print("};", file=stream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="write mc3_native_shaders.inc")
    parser.add_argument("--verify", action="store_true", help="compare all DXBC against the reference compiler")
    parser.add_argument("--profiles", type=Path, help="override remaster/profiles.tsv")
    parser.add_argument("--vertices", type=Path, help="override vertices.tsv beside the profile manifest")
    parser.add_argument("--no-gbuffer", action="store_true", help="use one colour output on paired shaders")
    args = parser.parse_args()
    if not (args.output or args.verify):
        parser.error("Provide --output and/or --verify")
    library = compile_library(args.verify, args.profiles, args.vertices, gbuffer=not args.no_gbuffer)
    if args.output:
        args.output.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.NamedTemporaryFile("w", dir=args.output.parent, delete=False,
                                         encoding="ascii", newline="\n") as stream:
            try:
                emit(stream, *library)
                stream.close()
                os.replace(stream.name, args.output)
            finally:
                stream.close()
                Path(stream.name).unlink(missing_ok=True)


if __name__ == "__main__":
    main()
