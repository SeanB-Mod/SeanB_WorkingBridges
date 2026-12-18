# How to create custom shaders for Jurassic World Evolution 3

This guide describes how to adapt an existing game shader, package it as a separate effect archive (ARC), and make it available to custom models and materials.

## Tools required

- Python 3 for parsing and rebuilding the ARC.
- DirectX Shader Compiler (DXC) for editing and validating DXIL.
- Cobra Tools for extracting and packaging FGM, MS2 and OVL assets.
- A native DLL capable of registering effects with the game engine.

## 1. Identify a suitable donor shader

Extract the FGM of a stock material with the behavior closest to what you need. Its `shader_name` identifies the material family.

Find the corresponding effect and shader programs in:

```text
Win64/Effects/Effects_Final_Win64_SM60.arc
```

Select a donor compatible with your model's vertex format, texture bindings and rendering passes. The archive contains both SM60 and SM65 variants.

## 2. Decompress the ARC

The ARC uses a 16-byte little-endian header followed by raw DEFLATE data.

| Offset | Contents |
| --- | --- |
| 0 | Two bytes, typically 0 and 1 |
| 2 | Six-byte marker `talfed` |
| 8 | Compressed size (uint32) |
| 12 | Uncompressed size (uint32) |
| 16 | Raw DEFLATE data |

```python
import struct
import zlib
from pathlib import Path

archive = Path("Effects_Final_Win64_SM60.arc").read_bytes()
a, b, magic, compressed_size, raw_size = struct.unpack_from(
    "<BB6sII", archive
)
assert magic == b"talfed"
assert len(archive) == 16 + compressed_size

payload = zlib.decompress(archive[16:], -15)
assert len(payload) == raw_size
```

## 3. Extract the shader and effect records

The decompressed archive contains three important record types.

| Record marker at +2 | Purpose |
| --- | --- |
| `ahsd3f` | Individual compiled shader program |
| `xfxd3f` | Effect configuration and shader references |
| `snmd3f` | Material-family and rendering-pass name map |

For the shader and effect records, the uint32 at +8 specifies the record length. Shader records contain a 20-byte identity at +16 and a DXBC shader container beginning at +64. The DXBC container's length is at +88.

Locate the desired effect by its name. Match its 20-byte shader references to the individual program identities and extract the associated DXBC containers. Include every variant required by the effect.

## 4. Modify the shader

Disassemble the DXBC container using DXC to obtain its textual DXIL intermediate representation.

Identify the instructions responsible for the behavior you want to change, such as:

- Texture coordinates and sampling.
- Color and material customization.
- Normal-map processing and surface lighting.
- Geometry transforms.

Edit the relevant instructions while preserving the shader's input and output signatures, resource bindings and material-buffer layout. Apply equivalent changes to each relevant shader permutation.

Reassemble the edited DXIL with DXC and validate the resulting DXBC container. Compare its interface chunks (`SFI0`, `ISG1`, `OSG1` and `PSV0`, where present) to the donor.

## 5. Build a private effect

Copy the donor's shader-program and effect records into a new archive payload.

- Insert the modified DXBC containers into the copied shader records.
- Update their sizes, offsets and alignment where required.
- Generate a unique 20-byte identity for each copied program, for example using SHA-1 with a mod-specific namespace.
- Replace the corresponding shader identities in the copied effect records.
- Give the new material family and its effects unique names, such as `MyMod_CustomMaterial` and `MyMod_CustomMaterial_GBuffer`.

Preserve the donor's compatible pipeline configurations and include matching SM60 and SM65 programs. This allows the custom effects to coexist with the stock effects.

## 6. Create the material-family name map

The `snmd3f` record connects a material's shader name to its rendering passes. Copy the donor's pass mapping and redirect the modified passes to the newly named effects.

The map has the following structure.

- At +8, the material-family count.
- At +24, the pointer-movable blob size.
- At +28, the relocation count.
- At +32, the blob itself, followed by uint32 relocation offsets.

Each family entry contains three uint64 values representing the name-string offset, pass-array offset and pass count. Each pass entry contains two uint64 string offsets for the pass and effect names.

Store strings as null-terminated text, align the arrays to eight bytes and populate the relocation table with the offsets of every relative pointer field.

Reuse compatible stock effect names for the passes that do not require modification.

## 7. Repack the ARC

Combine the new shader-program records, effect records and name map. Compress the resulting payload and reconstruct the ARC header.

```python
compressor = zlib.compressobj(1, zlib.DEFLATED, -15)
compressed = compressor.compress(payload) + compressor.flush()

header = struct.pack(
    "<BB6sII", 0, 1, b"talfed", len(compressed), len(payload)
)

Path("MyModEffects.arc").write_bytes(header + compressed)
```

Verify the record lengths, references, name-map offsets and decompression before using the new archive.

## 8. Create the material and model assets

Using Cobra Tools, extract a compatible FGM and set its `shader_name` to the new material family's name.

Retain the expected texture slots, parameter types and material layout. Populate them with the textures and values needed by your shader.

Assign this FGM to the relevant MS2 model material and package the assets into your mod's OVL.

## 9. Register the ARC with the game

Place the new ARC in your mod directory, for example:

```text
Win64/ovldata/MyMod/MyModEffects.arc
```

The game must register the additional effect families through its native effect-file loader. Implement a native DLL that resolves the engine loader and obtains its effect manager and material-name registry.

The recovered loading interface takes four arguments:

```c
BOOL LoadEffectFile(
    void *manager,
    const char *virtualPath,
    EffectVector *effects,
    void *nameRegistrySubobject
);
```

Call the verified loader once the renderer and registry are initialized, using its engine-facing virtual path:

```text
/run_platform/ovldata/MyMod/MyModEffects.arc
```

Retain the registered effect vector for the process lifetime. Verify the engine function addresses, object layouts and initialization state for the supported executable version before invoking the loader.

Your custom FGM can now resolve its registered material family and use the custom shader.

## Version compatibility

These ARC layouts and native interfaces were identified in JWE3. Check the relevant record formats, shader interfaces and engine addresses against the game version you intend to support.
