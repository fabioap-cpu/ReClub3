"""Compile the native PC lighting passes alongside the game shader library."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import tempfile

from build import LIBRARY, expand, make_compiler, source_key

PASSES = [
    ("Triangle", "vs_5_0"),
    ("ShadowVehicle", "vs_5_0"),
    ("ShadowRigid", "vs_5_0"),
    ("ShadowBuilding", "vs_5_0"),
    ("PaintDecal", "ps_5_0"),
    ("DaylightSprite", "ps_5_0"),
    ("StreetFixture", "ps_5_0"),
    ("GpsPointerVertex", "vs_5_0"),
    ("GpsPointer", "ps_5_0"),
    ("GpsArrow", "ps_5_0"),
    ("BakeClouds", "ps_5_0"),
    ("BakeDials", "ps_5_0"),
    ("BakeMap", "ps_5_0"),
    ("BakeType", "ps_5_0"),
    ("BakeLettering", "ps_5_0"),
    ("GrassVertex", "vs_5_0"),
    ("GrassPixel", "ps_5_0"),
    ("PavingBase", "ps_5_0"),
    ("PavingNormal", "ps_5_0"),
    ("PavingLevel", "ps_5_0"),
    ("BakeBrickMaterial", "ps_5_0"),
    ("BakeBrickMip", "ps_5_0"),
    ("Highlights", "ps_5_0"),
    ("Scatter", "ps_5_0"),
    ("Indirect", "ps_5_0"),
    ("Composite", "ps_5_0"),
    ("Velocity", "ps_5_0"),
    ("Shutter", "ps_5_0"),
    ("SolarVolume", "ps_5_0"),
    ("FroxelLighting", "ps_5_0"),
    ("ResolveGBuffer", "ps_5_0"),
    ("CaptureFacades", "ps_5_0"),
    ("LocalLights", "ps_5_0"),
    ("DiffuseBounce", "ps_5_0"),
    ("ApplyDiffuseBounce", "ps_5_0"),
    ("SunGlints", "ps_5_0"),
    ("DisplayRadiance", "ps_5_0"),
    ("ReflectionDepthBase", "ps_5_0"),
    ("ReflectionDepthReduce", "ps_5_0"),
    ("ReflectionTrace", "ps_5_0"),
    ("ReflectionTemporal", "ps_5_0"),
    ("ReflectionComposite", "ps_5_0"),
]


def programs():
    folder = LIBRARY / "remaster"
    scene = expand(folder / "Lighting.hlsl").encode("utf-8")
    local = expand(folder / "StreetLighting.hlsl").encode("utf-8")
    shadow = expand(folder / "ShadowGeometry.hlsl").encode("utf-8")
    blades = expand(folder / "GrassBlades.hlsl").encode("utf-8")
    paving = expand(folder / "PavingBake.hlsl").encode("utf-8")
    brick = expand(folder / "BrickBake.hlsl").encode("utf-8")
    decal = expand(folder / "PaintDecal.hlsl").encode("utf-8")
    sprite = expand(folder / "DaylightSprite.hlsl").encode("utf-8")
    fixture = expand(folder / "StreetFixture.hlsl").encode("utf-8")
    gps = expand(folder / "Gps.hlsl").encode("utf-8")
    cloud = expand(folder / "CloudColumns.hlsl").encode("utf-8")
    hud = expand(folder / "HudBake.hlsl").encode("utf-8")
    motion = expand(folder / "Motion.hlsl").encode("utf-8")
    reflections = expand(folder / "RoadReflections.hlsl").encode("utf-8")
    compile_shader = make_compiler()
    for entry, profile in PASSES:
        shader = local if entry in ("SolarVolume", "FroxelLighting", "ResolveGBuffer", "CaptureFacades", "LocalLights", "DiffuseBounce", "ApplyDiffuseBounce", "SunGlints", "DisplayRadiance") else scene
        if entry.startswith("Shadow"):
            shader = shadow
        if entry.startswith("Grass"):
            shader = blades
        if entry.startswith("Paving"):
            shader = paving
        if entry == "PaintDecal":
            shader = decal
        if entry == "DaylightSprite":
            shader = sprite
        if entry == "StreetFixture":
            shader = fixture
        if entry.startswith("Gps"):
            shader = gps
        if entry.startswith("Bake"):
            shader = brick if entry.startswith("BakeBrick") else cloud if entry == "BakeClouds" else hud
        if entry in ("Velocity", "Shutter"):
            shader = motion
        if entry.startswith("Reflection"):
            shader = reflections
        code = compile_shader(profile, entry, shader)
        identity = source_key(profile, entry, shader)
        print(f"MC3 lighting {entry}: {len(code)} bytes {sha256(code).hexdigest()[:16]}")
        yield entry, identity, code


def generate():
    lines = ["// Generated from remaster/Lighting.hlsl.", "namespace gpu::mc3pc::lighting {"]
    for entry, identity, code in programs():
        lines.append(f"alignas(16) static constexpr unsigned char bytes{entry}[] = {{")
        for start in range(0, len(code), 24):
            lines.append("    " + ",".join(str(x) for x in code[start:start+24]) + ",")
        lines.append("};")
        lines.append(f"inline constexpr NativeShader {entry} = {{bytes{entry}, sizeof(bytes{entry}), "
                     f"0x{identity:016x}ULL}};")
    lines.append("}  // namespace gpu::mc3pc::lighting")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    text = generate()
    if args.output:
        args.output.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.NamedTemporaryFile("w", dir=args.output.parent, delete=False,
                                         encoding="ascii", newline="\n") as target:
            try:
                target.write(text)
                target.close()
                os.replace(target.name, args.output)
            finally:
                target.close()
                Path(target.name).unlink(missing_ok=True)


if __name__ == "__main__":
    main()
