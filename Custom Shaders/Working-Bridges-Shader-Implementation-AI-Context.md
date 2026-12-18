# Working Bridges shader implementation — single-file AI context

# Working Bridges shader implementation — AI context pack

Read Working-Bridges-Custom-Shader-Guide.md first. It explains the actual implementation and provides a natural-language guide to each step. installed-arc-inspection.json gives the verified current archive layout, pass maps and shader reference identities.

The reference directory contains selected original development scripts and native runtime code. Local research-directory paths have been replaced with placeholders. These are historical working references, so hardcoded record offsets and assertions are tied to their original game/asset versions. They depend on locally extracted game assets, prior intermediate files, Cobra Tools, DXC and the wider mod source. The pack is intended for technical understanding and adaptation, with no game binaries, shader bytecode, or original texture data included.

Suggested prompt for Claude or GPT

> Read the guide and the installed ARC inspection report, then use the reference scripts to explain how Working Bridges adapts stock DXIL shader programs, constructs a standalone effect ARC, creates matching FGM material resources and registers the new effect families. Explain each step in plain English alongside the technical details. Distinguish verified historical layouts from values that must be rediscovered for my game build. If helping adapt this approach to another effect, ask me for the relevant donor shader and FGM interface. Treat the reference scripts as version-specific evidence.

The public project source is available at https://github.com/SeanB-Mod/SeanB_WorkingBridges. The current native integration is represented by reference/native/bridge_materials.h and private_shader_manifest.h.


---

# Working Bridges — implementing custom shaders in Jurassic World Evolution 3

## Purpose

This guide explains how Working Bridges created, packaged and loaded two additional material families into JWE3's renderer. It is based on the actual development scripts, the native loader in the mod and the installed ARC. The technique is useful for other mods that need to adapt an existing effect while keeping the rest of the game's rendering intact.

The shader work involved editing existing compiled DirectX shaders at the DXIL intermediate-representation level, reassembling and validating them, rebuilding the game's effect archive format and registering it with the game at runtime. We also created matching material and texture assets. There was no recovered original HLSL source, and the archive alone is insufficient to install a new effect family.

### What we ended up with

| Component | Role |
| --- | --- |
| `FloatingPaths_BridgeDeck` | Private, extrusion-capable material family for straight decks |
| `FloatingPaths_RoundedDeck` | Private, regular-model material family for rounded junction pieces |
| `FloatingPathsBridgeEffects.arc` | Additional effect archive containing the GPU programs and their registrations |
| `Main.ovl` and companion buffers | Model, FGM, texture and game data resources that select the new effects |
| Native Working Bridges DLL | Registers the private archive using the engine's own effect-loading function |

The installed archive checked for this guide is 236,318 bytes, decompresses to 464,320 bytes and contains 12 shader-program records, four effect records and a map containing two material families. Each family contains a matching SM60 and SM65 GBuffer effect configuration. SM60 uses a vertex shader and SM65 uses a mesh shader, in each case with two pixel shader permutations. The remaining passes are described by the material-family name map.

## 1. Prepare the tools and identify the stock shader

Start with a clean copy of the relevant game assets from your own installation. The exact source we worked from was:

```text
Win64/Effects/Effects_Final_Win64_SM60.arc
```

Despite the archive filename, it contains both SM60 and SM65 shader variants. Keep the game build and the archive build together so you can reproduce the same record selection and pipeline interfaces.

Our toolchain consisted of:

- Python 3 for the binary parsing, archive reconstruction, assertions and FGM editing.
- Microsoft's DirectX Shader Compiler (DXC), using a Python ctypes wrapper around `dxcompiler.dll` to disassemble, assemble and validate DXIL containers. Our local wrapper used a compatible installed DLL.
- Cobra Tools for JWE3 OVL extraction and repacking, including editable FGM, MS2 and TEX resources.
- A native C DLL for the engine registration step, compiled using the mod's existing build system.
- An offline Direct3D 12 pipeline-creation test, plus the in-game visual test map.

First identify the existing FGM used by the material or object you want to adapt. Read the material's `shader_name` and inspect its texture bindings and attributes. Find that same shader family in the effect archive, then identify which pass is responsible for the visible surface. For our straight decks the donor was `Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D`. For rounded pieces, which are ordinary Model instances, the donor was `Metallic_Roughness_MaterialCustomisation_Opaque_Weather`. The principal edited pass in both cases was GBuffer.

Use the stock shader family that matches the model's vertex format, transforms and material layout. Our straight bridge family uses extrusion transforms controlled by the engine. The corners use regular model transforms. This distinction affects the vertex or mesh shader, the material parameters and the other rendering passes.

## 2. Decode the ARC container

The archive we examined has a 16-byte header followed by raw DEFLATE data. Interpret the header as little-endian using the following fields.

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | uint8 | Observed value 0 |
| 1 | uint8 | Observed value 1 |
| 2 | 6 bytes | ASCII `talfed` |
| 8 | uint32 | Compressed payload length |
| 12 | uint32 | Uncompressed payload length |
| 16 | bytes | Raw DEFLATE stream |

A small Python reader illustrates exactly how to open this format.

```python
import struct
import zlib
from pathlib import Path

archive = Path("Effects_Final_Win64_SM60.arc").read_bytes()
a, b, magic, packed_size, raw_size = struct.unpack_from("<BB6sII", archive)
assert (a, b, magic) == (0, 1, b"talfed")
assert len(archive) == 16 + packed_size
payload = zlib.decompress(archive[16:], -15)
assert len(payload) == raw_size
```

The negative window size tells zlib that the compressed data is raw DEFLATE. Use the decompressed buffer as the basis for record parsing.

## 3. Locate and understand the effect records

The decompressed payload contains distinct records. The following layouts describe the versions we reverse engineered. Validate the markers and lengths against the archive you are actually using.

| Marker at record offset +2 | Contents |
| --- | --- |
| `ahsd3f` | Shader program, including the bytecode container and a 20-byte identity |
| `xfxd3f` | Effect configuration with shader references, material layout and pipeline data |
| `snmd3f` | Material-family to pass/effect name map and pointer relocations |

For program and effect records, the uint32 at +8 gives the record size. For a shader program record the 20-byte identifier is at +16, the embedded DXBC container begins at +64 and the container size can be read at +88 (DXBC header +24). In the records used in our rounded shader builder, +48 also contains the bytecode length and +12 identifies the aligned shader data boundary.

For each donor family, locate its GBuffer effect records by name, then match the 20-byte shader keys embedded in those records against the program-record index. Extract the six programs that belong to the two effect configurations. The original script built a dictionary keyed by the bytes at +16 through +35 of each shader program.

A parser should walk records using their validated size, verify the record type, check all offsets are within the decompressed data and verify that the bytecode begins with `DXBC`. A search for a marker or a text name is helpful for discovery, but use validated record boundaries and references when extracting the data.

### What these records mean in practice

A GPU shader program contains the actual instructions. An effect record tells the renderer which programs and resource layout to use together. The name map lets an FGM request a material family and lets the game select the effect for each rendering pass. All three parts must agree. Adding edited bytecode without connecting the effect and name records will leave the renderer unable to select your custom shader.

## 4. Extract the DXBC containers and inspect the DXIL

The program bytes are DirectX shader containers. Extract them intact and disassemble them using DXC. The output is textual DXIL/LLVM-like intermediate representation with shader metadata, resource handles, input reads and shader instructions.

Our helper, `dxc_offline.py`, provides four distinct operations:

- `disassemble(data)` produces the textual representation.
- `assemble(text.encode())` assembles the edited IR.
- `remove_stats(blob)` removes the optional statistics part.
- `validate(blob, flags=1)` validates and signs the container in place (through DXC's validator).

Check returned HRESULT values and error messages after each operation. Before changing anything, perform a disassemble/reassemble/validate round trip of an unchanged shader.

Locate the instructions controlling the behavior you need to change by following the data flow from inputs and resource bindings through to the outputs. We used Python pattern matching to locate known, unique instruction sequences. Each edit was checked against the expected number of matches, and some scripts explicitly reversed the changes to prove the remainder of the instruction stream matched the original.

The register numbers, intermediate value IDs and resource slots belong to a particular compiled shader variant. Rediscover them after a game update or for a different donor effect.

## 5. Adapt the shader behavior

Our main goal was to make floating deck surfaces resemble the corresponding native terrain paths. We made several targeted changes.

### 5.1 World-space texture coordinates

The stock visible path textures use a world-aligned repeating pattern. Our bridge geometry has a different UV arrangement. If the deck simply samples ordinary model UVs, patterns rotate, stretch or change scale when a bridge changes direction or length.

We reconstructed the absolute X and Z world coordinates from the shader's lighting-relative position and the view origin read from its constant buffer. We then used the following formula for the material's surface samples.

```text
worldX = viewOrigin.x + lightingPosition.x
worldZ = viewOrigin.z + lightingPosition.z
U = worldX * 0.25
V = -worldZ * 0.25
```

This produces a 4-metre repeat and the same axes as the game's native styles. The straight shader selects these coordinates for bridge materials. The rounded shader applies the same projection to regular corner models so the pattern can continue from the attached spans.

The actual edit inserted new DXIL arithmetic after the relevant input values were loaded, then substituted the calculated U/V values into the later texture-sampling instructions. The original stock color and weathering calculations could therefore continue using the corrected coordinates.

### 5.2 Ambient occlusion from the correct texture channel

We discovered that the stock path's packed normal texture carries the surface occlusion value in its alpha channel. The donor shader normally read the red channel of its AO input. That gave our decks a different lighting response even with the right color texture.

We pointed the bridge FGM's `pAOTexture` at its corresponding normal texture and altered the shader to select alpha instead of red for bridge materials. To scope the change, we reserved two existing disabled customization parameters as markers.

- `pCustomisation_Channel3RoughnessAdjust = -19.5`
- `pCustomisation_Channel4RoughnessAdjust = -37.25`

Both customization channels have their color and roughness adjustments disabled. The DXIL compares the raw floating-point bit patterns for both markers. When both match, the code uses the alpha sample for AO. The straight donor's material-buffer offsets were 208, 248 and 264 for the two markers and AO slot. The regular-model corner donor uses 200, 240 and 256. These are verified layouts for those donor versions.

Conceptually the edit performs:

```text
isBridge = marker3 == -19.5 AND marker4 == -37.25
occlusion = isBridge ? sampledAO.alpha : sampledAO.red
```

The marker values and FGM bindings must travel together. Use the actual texture channel packing of the donor and your own textures when applying this technique to a different material.

### 5.3 Normal orientation

The native terrain path was also using a different normal-map blending basis. For the upward-facing bridge surface, we retained the decoded red component, used 1 for the up component and negated the decoded green component. The lighting calculation normalized that vector.

```text
topNormal = normalize(decodedRed, 1, -decodedGreen)
```

The straight-deck variant applies this conditionally to its marked upward-facing surfaces. The rounded shader uses an upward-facing check and preserves the donor's transform for other faces. This brought the texture relief and its response to sunlight closer to the native path and retained suitable side and bevel shading.

### 5.4 Match the native path color calculation

Native path color customization quantizes color through a packed representation. Matching the apparent tint required using its hue/saturation and squared-value conversion. The corner shader port mirrors the straight deck's approach for the first two customization channels.

The historical DXIL adaptation quantizes H and S to 31 steps, converts V through a square-root encoding to 63 steps, squares the decoded V and uses a calibration factor of approximately 0.95619322699. That calibration belongs to the path color conversion we investigated.

Matching the shader was only part of matching the appearance. FGM stores the regular corner model's encoded RGB defaults. We sourced both overlay colors from the game's path database (the `OverlayColour0` and `OverlayColour1` fields in `c0paths.fdb`), divided each RGB byte by 255 and wrote the values to the first two color customization channels. The Standard default, for example, stores 80/255 in each channel for RGB 505050 hex. Writing an already linearized RGB value caused the shader to decode the color again and made corners too dark. We disabled the corner materials' instance-color override flags because the regular model's instance-color data did not reliably supply those defaults.

The bridge's private FGM resources also use a shared stock-derived HSV offset texture, with per-style texture bindings preserved. The 13 visible styles were tested separately. These default colors are distinct from arbitrary per-instance custom recoloring, which was not implemented in that corner material approach.

### 5.5 Respect geometry and transform differences

For the straight bridge family, the existing Extrusion2D vertex/mesh shader retains the native extrusion interface. A development iteration adjusted the endpoint-collapse behavior using:

```text
when endpoint-collapse flag is set:
    longitudinal = sign(z) * max(abs(z) - 2, 0)
otherwise:
    longitudinal = z
```

The change was applied to both VS SM60 and MS SM65 variants. This is a specific geometry adjustment from the straight-deck implementation history. A modder creating a different object should only apply it if their geometry requires that behavior. Geometry, deck support and navigation are separate systems from the GBuffer material.

The corner family uses the normal model vertex and mesh stages and adapts its four pixel shaders. Its round geometry is supplied by MS2 assets.

## 6. Reassemble and validate all matching variants

Use DXC to assemble edited DXIL and remove the optional statistics chunk. Validate the resulting container and check the output is signed. Compare the original and modified DXBC chunk interfaces, particularly:

- `SFI0` — shader feature information.
- `ISG1` and `OSG1` — input/output signatures.
- `PSV0` — pipeline state validation information, including resource bindings.

Our scripts required byte-for-byte equality for the applicable interface chunks against the matching donor program. A change to the shader's resource declarations requires matching the current effect record and material-buffer layout too.

Some of our earlier in-place replacement scripts required the new DXBC to occupy the same byte window as the original. The helper rebuilt the DXBC part table, padded the DXIL part by an appropriate multiple of four bytes, updated the container size, cleared the old digest and validated again. For rounded shaders we allowed the program record to grow in multiples of eight, then updated the record size at +8, the data boundary at +12 and the bytecode length at +48. Preserve the donor's alignment rules and all offsets. Arbitrary file padding without adjusting the relevant size fields can invalidate the container or the surrounding record.

Build the two SM60 pixel permutations with the matching SM60 VS, and the two SM65 permutations with the matching SM65 MS. Repeat for both families. Offline D3D12 pipeline creation verified the matching shader combinations. This confirms that a pipeline can be constructed. Rendering appearance and live engine registration still require an in-game test.

## 7. Create a private effect family

At first we experimented with editing the stock archive. To isolate the modifications we ultimately generated a separate, small archive containing our two named material families.

For each family:

1. Copy the six validated donor shader-program records.
2. Replace the relevant embedded DXBC with the edited containers, updating the length fields and alignment when necessary.
3. Rename relevant embedded debug-name strings to the private family name. The scripts used zero padding to retain each string's allocated storage length.
4. Generate a unique 20-byte SHA-1 key for each copied shader record. We hashed a mod-specific namespace plus the record content and verified that the result did not collide with an existing stock or private key.
5. Copy the appropriate two donor GBuffer effect records and replace the three referenced shader identities in each with the corresponding new keys.
6. Rename the effect and its relevant names to the private family. Keep the donor pipeline and material interface.

In our case the identities are `FloatingPaths_BridgeDeck` and `FloatingPaths_RoundedDeck`. The stock effects remain in the stock archive. Unique names and keys let the game resolve the new effects alongside them.

## 8. Rebuild the material-family name map

The final `snmd3f` record is needed for the game to resolve the material's shader name. The name map contains a pointer-movable blob. The stored 64-bit values are relative offsets and a trailing fixup table lists each pointer field's location so the game's loader can relocate them.

Our parser used the following structure for the relevant map version:

| Location | Contents |
| --- | --- |
| Record +8 | uint32 family count |
| Record +24 | uint32 pointer-movable blob length |
| Record +28 | uint32 relocation count |
| Record +32 | Start of blob |
| After blob | Relocation offsets as uint32 values |
| Blob start | Family records, each 24 bytes (three little-endian uint64 values) |
| Family record | Offset to name string, offset to pass-pair array, number of pairs |
| Pass-pair entry | Two uint64 string offsets (pass name and effect name) |

To construct a new map, reserve space for the family records, emit null-terminated strings and arrays, align the array starts to eight bytes, fill the relative offsets, collect and sort relocation-field offsets, then append them to the end of the blob. Copy the required stock pass mapping, changing the entries that need the new custom effects and retaining the matching stock pass names. Preserve the known working map when extending an existing private archive.

The rounded family has ten pass mappings, and the extrusion family has nine. For example, `GBuffer` maps to `FloatingPaths_RoundedDeck_GBuffer` or `FloatingPaths_BridgeDeck_GBuffer`. The installed archive's full map is included as an inspection report in the accompanying pack. This is useful because there are different visibility, depth, shadow, culling and raytracing pass names between the two donors.

Round-trip parse the rebuilt map. Verify all strings, array entries and pointer offsets, and confirm that every copied effect refers to the six-program set for that family (three programs per effect).

## 9. Write the new ARC

Concatenate the shader-program and effect records followed by the rebuilt name map. The final Working Bridges archive retains the complete straight family and appends the additional rounded family before the map.

```python
import struct
import zlib
from pathlib import Path

# payload = validated program/effect records + constructed name-map record
compressor = zlib.compressobj(1, zlib.DEFLATED, -15)
compressed = compressor.compress(payload) + compressor.flush()
header = struct.pack(
    "<BB6sII", 0, 1, b"talfed", len(compressed), len(payload)
)
archive = header + compressed
assert zlib.decompress(archive[16:], -15) == payload
Path("FloatingPathsBridgeEffects.arc").write_bytes(archive)
```

Validate the result by walking every record again. Confirm there are no duplicated keys, no unresolved private effect references, no out-of-range pointers and no data after the expected name-map relocation table. The exact length and FNV-1a 64-bit checksum are also written into the DLL's generated `private_shader_manifest.h` so it can verify the archive at startup.

## 10. Create the matching FGM and OVL resources

Extract the donor or existing bridge FGM through Cobra Tools. In an FGM's editable XML, its root `shader_name` identifies the family. Change it to the registered custom family. Retain each expected texture binding, typed attribute, and the order and layout used by the donor effect.

For straight bridges, the original extrusion FGM layout remains suitable. For the round corner, use the regular-model stock FGM as the layout template. Copy bridge texture and customization settings into the matching attributes, introduce any required template attribute and omit the extrusion-only parameter. The rounded material build used the corresponding style's textures and shader name, plus the encoded default colors explained in step 5.4.

Bind the correct FGM name to the corresponding MS2 model material before repacking. Our 13 straight deck styles share the extrusion shader and private stock-derived color lookup. The 13 round styles use the rounded shader and matching texture bindings.

Keep private texture resources together in the mod's OVL group. The historical implementation used the `fpbridge00000001` group with one AUX file for the private textures. Validate the texture upload ranges, recorded buffer lengths and actual file lengths, and re-extract the packed material to verify the shader name, bindings and color values survived packaging.

The shader family selects how the GPU interprets these inputs. The material and model resources are what tell it which inputs to use.

## 11. Register the archive with the engine

This was the most important integration step. Simply placing an ARC inside the mod directory did not cause JWE3 to automatically register the new material families.

Working Bridges uses the game's own effect-file loading routine. The native implementation is in `src/Shared/bridge_materials.h` in the current source. In the earlier published source it was called `src/Shared/private_shader_trial.h`. Its verified archive manifest is in `src/Shared/private_shader_manifest.h`.

The registration sequence is:

1. Identify the running executable and resolve the known engine functions using the mod's compatibility profiles. Verify their entry bytes before any native call.
2. Wait for the engine renderer, graphics device, effect manager and effect owner's name registry to exist. Validate the relevant pointers and structure shape.
3. Derive the loader's name-table argument from the actual registry owner. Our reverse engineering found that the owner is reached through the effect owner at +0x28 and the loader receives the registry subobject at owner +8. This layout is specific to the verified game builds.
4. Verify the installed ARC's size and FNV-1a hash using the Windows file path, then supply the engine's virtual file path to the loader.
5. Call the loader once during the appropriate initialization phase while the current thread/fiber is allowed and its effect manager lock is not held.
6. Retain the resulting effects vector for the life of the process. Let the game's native loader create, finalize and register the effects through its normal routines.
7. Confirm that the call succeeds, four effect records are returned and the registry gains two family names.

The approximate recovered calling interface is shown here for orientation.

```c
BOOL EngineLoadEffectFile(
    void *manager,
    const char *virtualPath,
    FPFxVector *effects,
    void *nameRegistrySubobject
);
```

Our installed filename and engine-facing path are:

```text
Win64/ovldata/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc
/run_platform/ovldata/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc
```

There is a difference between the physical filename and the engine's file-system namespace. The file helper verified the physical file on disk. The engine loader requires a path in its own namespace with a leading slash. In the current source the loader, creator and finalizer are checked through resolver references 350–352, with guarded function entries. Other mods need their own verified initialization and engine-layout integration.

Never assume the same addresses, pointer offsets or thread state apply to a different executable. The compatibility code refuses an unrecognized layout. This is important because a wrong native registration call can affect the entire renderer or crash the game.

## 12. Verify the result in a test park

We used a visual style-comparison map with each native path continuing onto a bridge, including flat and angled spans, plus rounded joins. Under the same lighting and camera angle, check that:

- The new material is visible and the stock buildings and other objects display normally.
- The texture orientation and scale remain consistent between different span directions and corners.
- The bridge and matching terrain path use the expected color, normal detail and surface response.
- The corners match the corresponding straight deck in all 13 visible styles.
- Replacing or deleting bridges updates their dependent geometry, and saving and reloading restores the correct styles.

The last two operations also exercise the bridge's Lua and geometry lifecycle. Rendered geometry and its material can be correct while those independent game systems still need a fix.

### What failure symptoms taught us

| Symptom observed during development | Check |
| --- | --- |
| Stock buildings become dark or grayscale | Check for changes affecting shared stock effects and resource layouts. Confirm the private archive is loaded alongside the original. |
| Decks are invisible | Check native registration, effect name resolution, matching shader interfaces and FGM names. |
| Texture scale/orientation differs | Verify world-space X/Z reconstruction and projection scale. |
| Deck has normal detail but a white surface | Verify the two material color channels, override flags and path-derived color values. |
| Corners are darker than the deck | Verify encoded versus linear RGB and both the AO and normal calculations. |
| Colors are correct but the corner surface flashes | Check for overlapping geometry and stale corner instances. |

## 13. Maintain the shader after game updates

An executable patch can change shader resource bindings, effect records and native loader addresses. In our update to JWE3 1.6.2 the stock resource-interface checks exposed changes to three texture bindings (111/112/120 became 113/114/122). We updated the DXIL resource handles and declaration metadata, then validated that the edited program's SFI0, ISG1, OSG1 and PSV0 matched the corresponding updated stock shader. We rebuilt the two extrusion effect records from current stock records, retained the intended private shader logic and generated new keys. This restored the stock layout contract.

For each update, check both dimensions of compatibility. Compare current stock shader interfaces and effect records to the known-good ones, and resolve/verify the current executable's native functions and data layouts. If the archive and native references still match, the existing asset can potentially be retained. If an interface changes, port only the necessary private changes onto the updated donor and rebuild. Re-run offline pipeline creation, archive checks, startup registration and the visual style-comparison test.

## Implementation references in the companion pack

The accompanying AI context pack includes these original project scripts as reference material, with local development paths normalized for portability. Some scripts refer to intermediate research artifacts from earlier experiments and historical record offsets. They serve as the actual implementation evidence and are not an automated installer or a complete reproducible build environment.

| File | Stage it documents |
| --- | --- |
| `dxc_offline.py` | Offline DXIL disassembly, assembly and validation |
| `build_stock_occlusion_adapter.py` | Marker-gated alpha occlusion and FGM changes |
| `build_fp84_colour_adapter.py`, `validate_native_colour_packing.py` | Native path color encoding and validation |
| `prepare_fp105.py` | Shared HSV lookup and texture-resource packaging |
| `build_world_uv_candidate.py` | World-coordinate texture projection |
| `build_stock_normal_candidate.py` | Top-surface normal blend |
| `build_private_effect_archive.py` | Original private archive and relocatable name map |
| `build_fp102_effect_archive.py` | Private straight-deck archive with corrected normal |
| `build_fp119_shader.py` | Historical extrusion endpoint adaptation |
| `rebuild_effects_162.py` | Updated stock-effect and resource interface migration |
| `effect_base.py`, `port_corner.py`, `make_effect.py` | Rounded shader adaptation and two-family ARC construction |
| `assets.py`, `style_palette.py` | Corner model/material layout and encoded color defaults |
| `bridge_materials.h`, `private_shader_manifest.h` | Native registration and archive validation |
| `installed-arc-inspection.json` | Verified structure and pass mappings of the current installed ARC |

The public Working Bridges source is also available at [SeanB_WorkingBridges](https://github.com/SeanB-Mod/SeanB_WorkingBridges). The loader requires the wider project's native bridge and compatibility code. The research scripts require their corresponding game-derived inputs extracted locally. The pack contains source and structural inspection data, and omits the game's binaries, stock textures and compiled shader contents.



---
## Installed ARC inspection

```json
{
  "description": "Structural inspection of installed FloatingPathsBridgeEffects.arc, no shader bytecode included",
  "archive_bytes": 236318,
  "sha256": "3b7e5f0dbfdcc139cea545e914676400ab27c20a7335dc44050eed8829d336c3",
  "fnv1a64": "0xb9812022d026160b",
  "header": {
    "magic": "talfed",
    "compressed_bytes": 236302,
    "decompressed_bytes": 464320
  },
  "records": [
    {
      "type": "ahsd3f",
      "offset": 0,
      "length": 30096,
      "key": "b0ed3348ecd0181825ef57fe8db968db9d250bea",
      "dxbc_length": 29896,
      "debug_names": [
        "ps_FloatingPaths_BridgeDeck_GBuffer_0_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 30096,
      "length": 25048,
      "key": "92a9880ec7d0f7f73effb6009d43c86460c87564",
      "dxbc_length": 24848,
      "debug_names": [
        "ms_FloatingPaths_BridgeDeck_GBuffer_0_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 55144,
      "length": 30088,
      "key": "713603b6f61321b5bf5c9a0b24a51a1df646fd0b",
      "dxbc_length": 29884,
      "debug_names": [
        "ps_FloatingPaths_BridgeDeck_GBuffer_1_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 85232,
      "length": 24160,
      "key": "a91f037e915e4a893e114d7fdeecebd11ac2415f",
      "dxbc_length": 23956,
      "debug_names": [
        "vs_FloatingPaths_BridgeDeck_GBuffer_0_Win64_SM60"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 109392,
      "length": 30240,
      "key": "9dbf006a0ce8f821d49ad587e04fffd236cfe076",
      "dxbc_length": 30040,
      "debug_names": [
        "ps_FloatingPaths_BridgeDeck_GBuffer_0_Win64_SM60"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 139632,
      "length": 30232,
      "key": "d8732aa04fcf5a010e52640b9779c0d89186b4b6",
      "dxbc_length": 30028,
      "debug_names": [
        "ps_FloatingPaths_BridgeDeck_GBuffer_1_Win64_SM60"
      ]
    },
    {
      "type": "xfxd3f",
      "offset": 169864,
      "length": 32480,
      "effect_names": [
        "FloatingPaths_BridgeDeck_GBuffer",
        "FloatingPaths_BridgeDeck_GBuffer_MeshShader"
      ],
      "shader_references": [
        "713603b6f61321b5bf5c9a0b24a51a1df646fd0b",
        "92a9880ec7d0f7f73effb6009d43c86460c87564",
        "b0ed3348ecd0181825ef57fe8db968db9d250bea"
      ]
    },
    {
      "type": "xfxd3f",
      "offset": 202344,
      "length": 32264,
      "effect_names": [
        "FloatingPaths_BridgeDeck_GBuffer"
      ],
      "shader_references": [
        "9dbf006a0ce8f821d49ad587e04fffd236cfe076",
        "a91f037e915e4a893e114d7fdeecebd11ac2415f",
        "d8732aa04fcf5a010e52640b9779c0d89186b4b6"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 234608,
      "length": 34256,
      "key": "d837ba237b54bbc09ef26031b4d3f86d85ef6fca",
      "dxbc_length": 34068,
      "debug_names": [
        "ps_FloatingPaths_RoundedDeck_GBuffer_0_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 268864,
      "length": 13280,
      "key": "e481a1598f58ed9b00d3720855bf90c428871558",
      "dxbc_length": 13080,
      "debug_names": [
        "ms_Metallic_Roughness_MaterialCustomisation_Clip_Emissive_DoubleSided_GBuffer_0_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 282144,
      "length": 34240,
      "key": "990941bd79e145ef4a0b94bb5f275e5cd881a5b3",
      "dxbc_length": 34052,
      "debug_names": [
        "ps_FloatingPaths_RoundedDeck_GBuffer_1_Win64_SM65"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 316384,
      "length": 12920,
      "key": "99b2a61d1235dbc2ee6ca608d6b356eb68805eaf",
      "dxbc_length": 12720,
      "debug_names": [
        "vs_Metallic_Roughness_MaterialCustomisation_Clip_Emissive_DoubleSided_GBuffer_0_Win64_SM60"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 329304,
      "length": 34352,
      "key": "c096af64692a7f5f54c0ea5edcedc70755de47a2",
      "dxbc_length": 34164,
      "debug_names": [
        "ps_FloatingPaths_RoundedDeck_GBuffer_0_Win64_SM60"
      ]
    },
    {
      "type": "ahsd3f",
      "offset": 363656,
      "length": 34336,
      "key": "5f13ee924e02862f4be5c153a4c0e47a120d54bf",
      "dxbc_length": 34148,
      "debug_names": [
        "ps_FloatingPaths_RoundedDeck_GBuffer_1_Win64_SM60"
      ]
    },
    {
      "type": "xfxd3f",
      "offset": 397992,
      "length": 32416,
      "effect_names": [
        "FloatingPaths_RoundedDeck_GBuffer",
        "FloatingPaths_RoundedDeck_GBuffer_MeshShader"
      ],
      "shader_references": [
        "990941bd79e145ef4a0b94bb5f275e5cd881a5b3",
        "d837ba237b54bbc09ef26031b4d3f86d85ef6fca",
        "e481a1598f58ed9b00d3720855bf90c428871558"
      ]
    },
    {
      "type": "xfxd3f",
      "offset": 430408,
      "length": 32208,
      "effect_names": [
        "FloatingPaths_RoundedDeck_GBuffer"
      ],
      "shader_references": [
        "5f13ee924e02862f4be5c153a4c0e47a120d54bf",
        "99b2a61d1235dbc2ee6ca608d6b356eb68805eaf",
        "c096af64692a7f5f54c0ea5edcedc70755de47a2"
      ]
    }
  ],
  "name_map": {
    "offset": 462616,
    "blob_bytes": 1504,
    "relocation_count": 42,
    "families": {
      "FloatingPaths_BridgeDeck": [
        {
          "pass": "VisibilityBuffer",
          "effect": "Extrusion2D_Opaque_VisibilityBuffer"
        },
        {
          "pass": "IndexWrite",
          "effect": "ModelSystem_IndexWrite"
        },
        {
          "pass": "ClusterCulling",
          "effect": "Extrusion2D_Opaque_ClusterCulling"
        },
        {
          "pass": "RaytracingInstanceWrite",
          "effect": "ModelSystem_RaytracingInstanceWrite"
        },
        {
          "pass": "RaytracingVertexUnpack",
          "effect": "FloatingPaths_BridgeDeck_RaytracingVertexUnpack"
        },
        {
          "pass": "HightlightMask",
          "effect": "Extrusion2D_Opaque_HightlightMask"
        },
        {
          "pass": "PrecipitationOcclusion",
          "effect": "Extrusion2D_Opaque_PrecipitationOcclusion"
        },
        {
          "pass": "GBuffer",
          "effect": "FloatingPaths_BridgeDeck_GBuffer"
        },
        {
          "pass": "Shadow",
          "effect": "Extrusion2D_Opaque_Shadow"
        }
      ],
      "FloatingPaths_RoundedDeck": [
        {
          "pass": "VisibilityBuffer",
          "effect": "InstancedModel_Opaque_VisibilityBuffer"
        },
        {
          "pass": "IndexWrite",
          "effect": "ModelSystem_IndexWrite"
        },
        {
          "pass": "ClusterCulling",
          "effect": "InstancedModel_ClusterCulling"
        },
        {
          "pass": "HightlightMask",
          "effect": "Metallic_Roughness_MaterialCustomisation_Opaque_Weather_HightlightMask"
        },
        {
          "pass": "RaytracingInstanceWrite",
          "effect": "ModelSystem_RaytracingInstanceWrite"
        },
        {
          "pass": "RaytracingVertexUnpack",
          "effect": "Metallic_Roughness_MaterialCustomisation_Opaque_Weather_RaytracingVertexUnpack"
        },
        {
          "pass": "PrecipitationOcclusion",
          "effect": "InstancedModel_Opaque_WeatherOcclusion_PrecipitationOcclusion"
        },
        {
          "pass": "DepthVelocity",
          "effect": "Metallic_Roughness_MaterialCustomisation_Opaque_Weather_DepthVelocity"
        },
        {
          "pass": "Shadow",
          "effect": "InstancedModel_Opaque_Shadow"
        },
        {
          "pass": "GBuffer",
          "effect": "FloatingPaths_RoundedDeck_GBuffer"
        }
      ]
    }
  }
}
```


---
## Original implementation references


### reference/dxc/build_stock_occlusion_adapter.py


```python
"""Port stock normal-alpha occlusion into the existing extrusion interface.
Offline prototype only; colour lookup/terrain shader reuse is not complete.
"""
from pathlib import Path
import json,re,struct,hashlib,xml.etree.ElementTree as ET
from dxc_offline import assemble,validate,remove_stats,disassemble
d=Path(__file__).resolve().parent;r=d.parents[1]
raw=(r/'path-surface-research/effects-uncompressed.bin').read_bytes()
layout=raw[39410288:39410288+3576]
assert layout[2:8]==b'lbed3f'
names=[m.group()[:-1].decode()for m in re.finditer(rb'p[A-Za-z0-9_]+\0',layout)]
assert len(names)==64
params={n:struct.unpack_from('<BBHII',layout,0x4c+i*12)for i,n in enumerate(names)}
assert params['pCustomisation_Channel3RoughnessAdjust'][:3]==(3,1,208)
assert params['pCustomisation_Channel4RoughnessAdjust'][:3]==(3,1,248)
assert params['pAOTexture'][2]==264 and params['pNormalTexture'][2]==272
markers=[-19.5,-37.25]
bits=[struct.unpack('<i',struct.pack('<f',v))[0]for v in markers]
rows=[]
for row in json.loads((d/'original-variants.json').read_text(encoding='utf-8')):
    name=row['name'];text=(d/(name+'.ll')).read_text(encoding='utf-8');original=text
    uniform_pattern=r'(%\d+) = call %dx.types.ResRet.i32 @dx.op.(?:rawBufferLoad|bufferLoad).i32\(i32 (?:68|139), %dx.types.Handle %13, i32 (%\d+), i32 (\d+)'
    base=re.search(uniform_pattern,text)[2]
    indices={base:0}
    for ident,parent,increment in re.findall(r'(%\d+) = add i32 (%\d+), (\d+)',text):
        if parent==base:indices[ident]=int(increment)
    words={}
    for ret,index,offset in re.findall(uniform_pattern,text):
        if index not in indices:continue
        for ident,component in re.findall(r'(%\d+) = extractvalue %dx.types.ResRet.i32 '+re.escape(ret)+r', ([0-3])\b',text):
            words[indices[index]*64+int(offset)+int(component)*4]=ident
    marker_words=[words[208],words[248]];ao=words[264]
    start=text.index('\n',text.index(marker_words[1]+' ='))+1
    guard=(f'  %fpMarker3 = icmp eq i32 {marker_words[0]}, {bits[0]}\n'
           f'  %fpMarker4 = icmp eq i32 {marker_words[1]}, {bits[1]}\n'
           '  %fpBridgeMaterial = and i1 %fpMarker3, %fpMarker4\n')
    # Both uniform words are defined before the inserted predicate.
    assert text.index(marker_words[0]+' =')<start
    text=text[:start]+guard+text[start:]
    umin=re.search(r'(%\d+) = call i32 @dx.op.binary.i32\(i32 40, i32 '+re.escape(ao)+r', i32 24575\)',text)[1]
    add=re.search(r'(%\d+) = add i32 '+re.escape(umin)+r', 0',text)[1]
    handle=re.search(r'(%\d+) = call %dx.types.Handle @dx.op.createHandle\([^\n]*i32 '+re.escape(add)+r', i1 true\)',text)[1]
    sampled=re.search(r'(%\d+) = call %dx.types.ResRet.f32 @dx.op.sample.f32\(i32 60, %dx.types.Handle '+re.escape(handle)+r',',text)[1]
    extract=re.search(r'  (%\d+) = extractvalue %dx.types.ResRet.f32 '+re.escape(sampled)+r', 0\n',text)
    assert extract is not None
    destination=extract[1]
    replacement=(f'  %fpOriginalAO = extractvalue %dx.types.ResRet.f32 {sampled}, 0\n'
                 f'  %fpStockNormalAO = extractvalue %dx.types.ResRet.f32 {sampled}, 3\n'
                 f'  {destination} = select i1 %fpBridgeMaterial, float %fpStockNormalAO, float %fpOriginalAO\n')
    text=text[:extract.start()]+replacement+text[extract.end():]
    # A reversible source edit proves all other shader instructions unchanged.
    reverted=text.replace(guard,'').replace(replacement,extract[0]);assert reverted==original
    # Retain compact local symbol names in LLVM bitcode. These names are not
    # shader parameters; shorter symbols avoid growing the archive records.
    for a,b in zip(('fpMarker3','fpMarker4','fpBridgeMaterial','fpOriginalAO','fpStockNormalAO'),('A','B','C','D','E')):
        assert '%'+b not in original
        text=text.replace('%'+a,'%'+b)
    out=d/('adapter-'+name);out.with_suffix('.ll').write_text(text,encoding='utf-8')
    status,data,error=assemble(text.encode('utf-8'));assert status>=0,(name,error)
    status,data,error=remove_stats(data);assert status>=0,(name,error)
    status,data,error=validate(data,flags=1);assert status>=0,(name,error)
    assert any(data[4:20]),'Missing finalized container digest'
    out.with_suffix('.dxbc').write_bytes(data)
    def chunks(b):
        n=struct.unpack_from('<I',b,28)[0];result={}
        for i in range(n):
            at=struct.unpack_from('<I',b,32+i*4)[0];size=struct.unpack_from('<I',b,at+4)[0]
            result[b[at:at+4].decode()]=b[at+8:at+8+size]
        return result
    a,b=chunks((d/(name+'.dxbc')).read_bytes()),chunks(data)
    for part in('SFI0','ISG1','OSG1','PSV0'):assert a[part]==b[part],(name,part)
    rows.append(dict(name=name,validation='PASS',old_bytes=row['bytes'],new_bytes=len(data),
        byte_growth=len(data)-row['bytes'],original_source_recovered=True,
        interfaces_and_resources='SFI0/ISG1/OSG1/PSV0 byte-identical',
        marker_gpu_words=marker_words,ao_word=ao,sha256=hashlib.sha256(data).hexdigest()))
tree=ET.parse(r/'source-r80/Main/fp_bridgedeck_standard.fgm');root=tree.getroot()
for channel,value in zip((3,4),markers):
    assert root.findtext(f"./attributes/attribinfo[@name='pCustomisation_Channel{channel}EnableColour']/value")=='0'
    assert root.findtext(f"./attributes/attribinfo[@name='pCustomisation_Channel{channel}EnableRoughness']/value")=='0'
    root.find(f"./attributes/attribinfo[@name='pCustomisation_Channel{channel}RoughnessAdjust']/value").text=str(value)
ao=root.find("./textures/textureinfo[@name='pAOTexture']");ao.clear();ao.set('name','pAOTexture');ao.set('dtype','FgmDtype.TEXTURE')
v=ET.SubElement(ao,'value');ET.SubElement(v,'texindex',array_index='0')
ET.SubElement(ao,'dependency_name').text='fp_bridgedeck_standard.pnormaltexture.tex'
tree.write(d/'prototype-private-material.fgm',encoding='unicode')
report=dict(status='PASS: four offline shader adapters assembled and DirectX validated;not installed',
    scope='First stock surface component only:normal-alpha shading/weather occlusion. Colour conversion/lookup adaptation remains incomplete.',
    material_markers=dict(channel3=markers[0],channel4=markers[1],policy='Only the private prototype sets both reserved values;both colour/roughness channels remain disabled.'),
    unchanged='All vertex positioning,input/output signatures,resource binding layouts and non-marker AO behaviour.',
    variants=rows,
    limits='Validation is not a game/GPU render test. Shared archive integration must retain other materials and cover cache/record metadata. No archive replacement or executable patch performed.')
(d/'stock-occlusion-adapter.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
```


### reference/dxc/dxc_offline.py


```python
"""Local DXIL assembly/validation through Microsoft's documented DXC API.
No game process access, archive writes or automatic installation.
"""
from pathlib import Path
import ctypes as c,uuid,hashlib,json,sys
P=c.c_void_p;HR=c.c_int32
DLL=max(Path('C:/Program Files (x86)/Microsoft/Edge/Application').glob('*/dxcompiler.dll'),key=lambda p:tuple(map(int,p.parent.name.split('.'))))
lib=c.WinDLL(str(DLL))
guid=lambda s:(c.c_ubyte*16).from_buffer_copy(uuid.UUID(s).bytes_le)
create=lib.DxcCreateInstance;create.argtypes=[P,P,c.POINTER(P)];create.restype=HR
def method(p,i,ret,*args):return c.WINFUNCTYPE(ret,P,*args)(c.cast(p,c.POINTER(c.POINTER(P))).contents[i])
def instance(clsid,iid):
    p=P();h=create(guid(clsid),guid(iid),c.byref(p));assert h>=0,hex(h&0xffffffff);return p
def contents(p):
    return c.string_at(method(p,3,P)(p),method(p,4,c.c_size_t)(p))if p else b''
def release(p):
    if p:method(p,2,c.c_uint32)(p)
class Blob:
    def __init__(self,data):
        self.buffer=c.create_string_buffer(data)
        qi=c.WINFUNCTYPE(HR,P,P,c.POINTER(P));ref=c.WINFUNCTYPE(c.c_uint32,P)
        supported={uuid.UUID(s).bytes_le for s in('00000000-0000-0000-C000-000000000046','8BA5FB08-5195-40e2-AC58-0D989C3A0102')}
        def query(this,iid,out):
            if c.string_at(iid,16)in supported:out[0]=this;return 0
            out[0]=None;return -2147467262
        self.callbacks=[qi(query),ref(lambda _:1),ref(lambda _:1),c.WINFUNCTYPE(P,P)(lambda _:c.addressof(self.buffer)),c.WINFUNCTYPE(c.c_size_t,P)(lambda _:len(data))]
        self.vt=(P*5)(*[c.cast(f,P).value for f in self.callbacks]);self.blob=(P*1)(c.addressof(self.vt));self.ptr=c.cast(self.blob,P)
def operation(result):
    status=HR();assert method(result,3,HR,c.POINTER(HR))(result,c.byref(status))>=0
    output=P();errors=P()
    method(result,4,HR,c.POINTER(P))(result,c.byref(output));method(result,5,HR,c.POINTER(P))(result,c.byref(errors))
    data=contents(output);message=contents(errors).decode('utf-8',errors='replace').rstrip('\0')
    release(output);release(errors);release(result)
    return status.value,data,message
def assemble(data):
    obj=instance('d728db68-f903-4f80-94cd-dccf76ec7151','091f7a26-1c1f-4948-904b-e6e3a8a771d5')
    b=Blob(data);result=P();h=method(obj,3,HR,P,c.POINTER(P))(obj,b.ptr,c.byref(result));release(obj)
    assert h>=0,hex(h&0xffffffff)
    return operation(result)
def validate(data,flags=0):
    obj=instance('8ca3e215-f728-4cf3-8cdd-88af917587a1','a6e82bd2-1fd7-4826-9811-2857e797f49a')
    b=Blob(data);result=P();h=method(obj,3,HR,P,c.c_uint32,c.POINTER(P))(obj,b.ptr,flags,c.byref(result));release(obj)
    assert h>=0,hex(h&0xffffffff)
    return operation(result)
def disassemble(data):
    obj=instance('73e22d93-e6ce-47f3-b5bf-f0664f39c1b0','8c210bf3-011f-4422-8d70-6f9acb8db617')
    b=Blob(data);result=P();h=method(obj,5,HR,P,c.POINTER(P))(obj,b.ptr,c.byref(result));release(obj)
    assert h>=0,hex(h&0xffffffff)
    text=contents(result).decode('utf-8').rstrip('\0');release(result);return text
def remove_stats(data):
    obj=instance('94134294-411f-4574-b4d0-8741e25240d2','334b1f50-2292-4b35-99a1-25588d8c17fe')
    b=Blob(data);h=method(obj,3,HR,P)(obj,b.ptr);assert h>=0
    h=method(obj,5,HR,c.c_uint32)(obj,int.from_bytes(b'STAT','little'));assert h>=0
    result=P();h=method(obj,6,HR,c.POINTER(P))(obj,c.byref(result));release(obj);assert h>=0
    return operation(result)
if __name__=='__main__':
    root=Path(__file__).resolve().parents[2]
    source=root/'visible-deck-research/ps_Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D_GBuffer_0_Win64_SM60.ll'
    status,data,errors=assemble(source.read_bytes())
    row=dict(assembly_status=hex(status&0xffffffff),assembly_errors=errors,dll=str(DLL),dll_sha256=hashlib.sha256(DLL.read_bytes()).hexdigest(),bytes=len(data),api='https://raw.githubusercontent.com/microsoft/DirectXShaderCompiler/main/include/dxc/dxcapi.h')
    if status>=0:
        out=Path(__file__).parent/'baseline-reassembled.dxbc';out.write_bytes(data)
        vs,_,ve=validate(data);row.update(validation_status=hex(vs&0xffffffff),validation_errors=ve)
        out.with_suffix('.ll').write_text(disassemble(data),encoding='utf-8')
    (Path(__file__).parent/'assembly-baseline.json').write_text(json.dumps(row,indent=2),encoding='utf-8')
    print(json.dumps(row,indent=2))
```


### reference/dxc/test_d3d12_pipeline.py


```python
"""Create disposable D3D12 PSOs,no drawing,game access,or archive mutation.
Uses Microsoft D3D12_GRAPHICS_PIPELINE_STATE_DESC and root-signature ABI.
"""
from pathlib import Path
import ctypes as c,struct,json,re
from dxc_offline import guid,method,contents,release,validate
P=c.c_void_p;U=c.c_uint32;I=c.c_int32;S=c.c_size_t;F=c.c_float
class Bytecode(c.Structure):_fields_=[('ptr',P),('size',S)]
class StreamOutput(c.Structure):_fields_=[('decl',P),('num',U),('strides',P),('nstrides',U),('raster',U)]
class BlendTarget(c.Structure):_fields_=[('enabled',I),('logic',I),('src',U),('dest',U),('op',U),('srca',U),('desta',U),('opa',U),('logicop',U),('mask',c.c_ubyte)]
class Blend(c.Structure):_fields_=[('alpha',I),('independent',I),('target',BlendTarget*8)]
class Raster(c.Structure):_fields_=[('fill',U),('cull',U),('ccw',I),('bias',I),('biasclamp',F),('slope',F),('clip',I),('ms',I),('aaline',I),('forced',U),('conservative',U)]
class Stencil(c.Structure):_fields_=[('fail',U),('depthfail',U),('passed',U),('func',U)]
class Depth(c.Structure):_fields_=[('enabled',I),('write',U),('func',U),('stencil',I),('readmask',c.c_ubyte),('writemask',c.c_ubyte),('front',Stencil),('back',Stencil)]
class InputLayout(c.Structure):_fields_=[('ptr',P),('count',U)]
class Sample(c.Structure):_fields_=[('count',U),('quality',U)]
class PSO(c.Structure):
    _fields_=[('root',P),('vs',Bytecode),('ps',Bytecode),('ds',Bytecode),('hs',Bytecode),('gs',Bytecode),('so',StreamOutput),('blend',Blend),('samplemask',U),('raster',Raster),('depth',Depth),('input',InputLayout),('strip',U),('topology',U),('nrt',U),('rt',U*8),('dsv',U),('sample',Sample),('node',U),('cached',Bytecode),('flags',U)]
class Element(c.Structure):_fields_=[('name',c.c_char_p),('index',U),('format',U),('slot',U),('offset',U),('classification',U),('step',U)]
class Range(c.Structure):_fields_=[('kind',U),('num',U),('base',U),('space',U),('offset',U)]
class Table(c.Structure):_fields_=[('num',U),('ptr',P)]
class ParamUnion(c.Union):_fields_=[('table',Table),('storage',c.c_ubyte*16)]
class Param(c.Structure):_fields_=[('kind',U),('data',ParamUnion),('visibility',U)]
class RootDesc(c.Structure):_fields_=[('num',U),('params',P),('nstatic',U),('statics',P),('flags',U)]
class AdapterDesc(c.Structure):_fields_=[('name',c.c_wchar*128),('vendor',U),('device',U),('subsys',U),('revision',U),('video',S),('system',S),('shared',S),('luid',c.c_int64),('flags',U)]
assert (c.sizeof(PSO),c.sizeof(Param),c.sizeof(RootDesc),c.sizeof(Depth))==(656,32,40,52)
d=Path(__file__).resolve().parent;r=d.parents[1]
dxgi=c.WinDLL('dxgi.dll');api=c.WinDLL('d3d12.dll')
create_factory=dxgi.CreateDXGIFactory1;create_factory.argtypes=[P,c.POINTER(P)];create_factory.restype=I
factory=P();assert create_factory(guid('770aae78-f26f-4dba-a829-253c83d1b387'),c.byref(factory))>=0
adapter=P();adapter_info=None
for index in range(8):
    candidate=P();hr=method(factory,12,I,U,c.POINTER(P))(factory,index,c.byref(candidate))
    if hr<0:break
    desc=AdapterDesc();hr=method(candidate,10,I,c.POINTER(AdapterDesc))(candidate,c.byref(desc));assert hr>=0
    if desc.vendor==0x10de:
        adapter=candidate;adapter_info=dict(name=desc.name,vendor=desc.vendor,device=desc.device);break
    release(candidate)
assert adapter,'NVIDIA adapter unavailable;do not infer game-device pipeline acceptance'
create=api.D3D12CreateDevice;create.argtypes=[P,U,P,c.POINTER(P)];create.restype=I
device=P();hr=create(adapter,0xb000,guid('189819f1-1db6-4b57-be54-1821339b85f7'),c.byref(device));assert hr>=0,hex(hr&0xffffffff)
vs_name='vs_Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D_GBuffer_0_Win64_SM60'
vs=(r/'visible-deck-research'/(vs_name+'.dxbc')).read_bytes();vstext=(r/'visible-deck-research'/(vs_name+'.ll')).read_text(encoding='utf-8')
pstext=(d/'ps_Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D_GBuffer_0_Win64_SM60.ll').read_text(encoding='utf-8')
ms_name='ms_Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D_GBuffer_0_Win64_SM65'
mstext=(d/(ms_name+'.ll')).read_text(encoding='utf-8')
bindings={}
for text in(vstext,pstext,mstext):
    for line in text.splitlines():
        m=re.search(r'\s(cb|[tus])(\d+)(?:,space(\d+))?\s+(\d+)\s*$',line)
        if m:
            kind,base,space,n=m[1],int(m[2]),int(m[3]or 0),int(m[4]);bindings[(kind,space)]=max(bindings.get((kind,space),0),base+n)
assert ('t',1)in bindings and ('cb',0)in bindings
ranges=(Range*len(bindings))();params=(Param*len(bindings))()
for i,((kind,space),n)in enumerate(sorted(bindings.items())):
    ranges[i]=Range({'t':0,'u':1,'cb':2,'s':3}[kind],n,0,space,0xffffffff)
    params[i].kind=0;params[i].data.table=Table(1,c.cast(c.byref(ranges,c.sizeof(Range)*i),P));params[i].visibility=0
rootdesc=RootDesc(len(bindings),c.cast(params,P),0,None,1)
serialize=api.D3D12SerializeRootSignature;serialize.argtypes=[c.POINTER(RootDesc),U,c.POINTER(P),c.POINTER(P)];serialize.restype=I
blob=P();errors=P();hr=serialize(c.byref(rootdesc),1,c.byref(blob),c.byref(errors));assert hr>=0,(hex(hr&0xffffffff),contents(errors));release(errors)
root=P();hr=method(device,16,I,U,P,S,P,c.POINTER(P))(device,0,method(blob,3,P)(blob),method(blob,4,S)(blob),guid('c54a6b66-72df-4ee8-8be5-a946a1429214'),c.byref(root));assert hr>=0,hex(hr&0xffffffff);release(blob)
vb=c.create_string_buffer(vs);element=Element(b'UMRNONINDEXEDCLUSTEROFFSET',0,42,0,0,1,1)
desc=PSO();desc.root=root;desc.vs=Bytecode(c.cast(vb,P),len(vs));desc.samplemask=0xffffffff
desc.raster=Raster(3,1,0,0,0,0,1,0,0,0,0)
desc.depth.func=8;desc.depth.readmask=desc.depth.writemask=255;desc.depth.front=desc.depth.back=Stencil(1,1,1,8)
for target in desc.blend.target:target.src=target.srca=2;target.dest=target.desta=1;target.op=target.opa=1;target.logicop=5;target.mask=15
desc.input=InputLayout(c.cast(c.pointer(element),P),1);desc.topology=3;desc.nrt=5
desc.rt[:5]=(42,10,42,42,34);desc.sample=Sample(1,0)
results=[]
for row in json.loads((d/'original-variants.json').read_text(encoding='utf-8')):
    n=row['name']
    for kind in('original','fp81','signed'):
        data=(d/((''if kind=='original'else 'staged-')+n+'.dxbc')).read_bytes()
        if kind=='signed':
            status,data,error=validate(data,flags=1);assert status>=0,error
            assert any(data[4:20]);(d/('signed-'+n+'.dxbc')).write_bytes(data)
        pb=c.create_string_buffer(data);desc.ps=Bytecode(c.cast(pb,P),len(data));pso=P()
        hr=method(device,10,I,c.POINTER(PSO),P,c.POINTER(P))(device,c.byref(desc),guid('765a30f3-f624-4c6f-a828-ace948622445'),c.byref(pso));release(pso)
        results.append(dict(name=n,kind=kind,hresult=hex(hr&0xffffffff),pass_pipeline=hr>=0,digest=data[4:20].hex()))
        print(n[-22:],kind,hex(hr&0xffffffff),flush=True)
device2=P();hr=method(device,0,I,P,c.POINTER(P))(device,guid('30baa41e-b15b-475c-a0bb-1af5c5b64328'),c.byref(device2));assert hr>=0,hex(hr&0xffffffff)
class PipelineStream(c.Structure):_fields_=[('size',S),('ptr',P)]
ms=(d/(ms_name+'.dxbc')).read_bytes();mb=c.create_string_buffer(ms)
class RTArray(c.Structure):_fields_=[('formats',U*8),('num',U)]
rt=RTArray(desc.rt,desc.nrt)
def stream_part(kind,value):
    b=bytearray(struct.pack('<I',kind));alignment=c.alignment(type(value));b+=bytes((-len(b))%alignment)
    b+=c.string_at(c.byref(value),c.sizeof(value));b+=bytes((-len(b))%8);return bytes(b)
for row in json.loads((d/'original-variants.json').read_text(encoding='utf-8')):
    n=row['name']
    if not n.endswith('SM65'):continue
    for kind in('original','fp81','signed'):
        data=(d/((''if kind=='original'else 'staged-')+n+'.dxbc')).read_bytes()
        if kind=='signed':
            status,data,error=validate(data,flags=1);assert status>=0,error
        pb=c.create_string_buffer(data)
        parts=[(0,P(root.value)),(25,Bytecode(c.cast(mb,P),len(ms))),(2,Bytecode(c.cast(pb,P),len(data))),
            (8,desc.blend),(9,U(desc.samplemask)),(10,desc.raster),(11,desc.depth),(14,U(3)),(15,rt),(16,U(0)),(17,Sample(1,0)),(18,U(0)),(20,U(0))]
        body=b''.join(stream_part(k,v)for k,v in parts);buf=c.create_string_buffer(body);stream=PipelineStream(len(body),c.cast(buf,P));pso=P()
        hr=method(device2,47,I,c.POINTER(PipelineStream),P,c.POINTER(P))(device2,c.byref(stream),guid('765a30f3-f624-4c6f-a828-ace948622445'),c.byref(pso));release(pso)
        results.append(dict(name=n,kind='mesh-'+kind,hresult=hex(hr&0xffffffff),pass_pipeline=hr>=0,digest=data[4:20].hex()))
        print(n[-22:],'mesh-'+kind,hex(hr&0xffffffff),flush=True)
release(device2);release(root);release(device);release(adapter);release(factory)
report=dict(adapter=adapter_info,results=results,scope='Disposable no-draw PSO test using original extrusion VS and resource-compatible synthetic root signature/RT formats,no cached PSO.',
    limits='Does not reproduce game root signature/cache/execution;original baseline must pass before interpreting changed shaders.',api='https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_graphics_pipeline_state_desc')
(d/'d3d12-pipeline-results.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
```


### reference/native/bridge_materials.h


```c
/* One startup-only registration trial. No guest/render hooks are added.
   The stock file-loader wrapper owns stream creation and finalisation. */
#include <intrin.h>
#include "private_shader_manifest.h"
typedef struct {uint64_t count;void **items;uint64_t capacity,reserved;} FPFxVector;
typedef BOOL (*FPFxLoad)(void*,const char*,FPFxVector*,void*);
static FPFxVector fp_fx_retained;
static int fp_fx_accessible(const void *p,size_t n){
    uintptr_t at=(uintptr_t)p,end=at+n;
    if(at<65536||!n||end<at)return 0;
    for(uintptr_t cur=at;cur<end;){
        MEMORY_BASIC_INFORMATION m;
        if(!VirtualQuery((void*)cur,&m,sizeof(m))||m.State!=MEM_COMMIT||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
        uintptr_t next=(uintptr_t)m.BaseAddress+m.RegionSize;
        if(next<=cur)return 0;cur=next;
    }
    return 1;
}
static int fp_fx_read(const void *p,void *out,size_t n){
    if(!fp_fx_accessible(p,n))return 0;memcpy(out,p,n);return 1;
}
static int fp_fx_pointer(uintptr_t at,uintptr_t *out){return fp_fx_read((void*)at,out,sizeof(*out))&&*out>=65536;}
static uint64_t fp_fx_hash(const unsigned char *p,size_t n){
    uint64_t h=UINT64_C(14695981039346656037);
    for(size_t i=0;i<n;i++)h=(h^p[i])*UINT64_C(1099511628211);
    return h;
}
static int fp_fx_thread_allowed(int32_t current,uint32_t lock_owner,unsigned char worker_flag){
    return (uint32_t)current!=lock_owner&&current>=-1&&current<256&&worker_flag==0xff;
}
static int fp_fx_guards(uintptr_t base){
    IMAGE_DOS_HEADER dos;IMAGE_NT_HEADERS64 nt;
    if(!fp_fx_read((void*)base,&dos,sizeof(dos))||dos.e_magic!=IMAGE_DOS_SIGNATURE||
       dos.e_lfanew<0||dos.e_lfanew>4096||!fp_fx_read((void*)(base+dos.e_lfanew),&nt,sizeof(nt))||
       nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.TimeDateStamp!=FP_EXPECTED_TIMESTAMP||
       nt.OptionalHeader.SizeOfImage!=FP_EXPECTED_IMAGE_SIZE)return 0;
    unsigned char actual[24];
    const uintptr_t offsets[3]={wb_refs[350],wb_refs[351],wb_refs[352]};
    const unsigned char *expected[3]={fp_fx_load_guard,fp_fx_create_guard,fp_fx_finalize_guard};
    for(unsigned i=0;i<3;i++)if(!fp_fx_read((void*)(base+offsets[i]),actual,sizeof(actual))||memcmp(actual,expected[i],sizeof(actual)))return 0;
    return 1;
}
static const char *fp_fx_engine_path(void){
    return "/run_platform/ovldata/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc";
}
typedef struct {
    uint32_t references,padding;
    uint64_t opaque,count,capacity;
    void *storage;
    float load_factor;
    uint32_t padding2;
    void *manager;
} FPFxNameOwner;
_Static_assert(sizeof(FPFxNameOwner)==0x38,"stock registry owner size");
_Static_assert(offsetof(FPFxNameOwner,count)==0x10,"stock registry count offset");
static uint64_t fp_fx_family_before,fp_fx_family_after;
static int fp_fx_owner_shape(const FPFxNameOwner *owner,void *manager){
    return owner->references>0&&owner->references<1000000&&owner->manager==manager&&
        owner->count>0&&owner->count<=owner->capacity&&owner->capacity<=65536&&
        !(owner->capacity&(owner->capacity-1))&&owner->storage&&
        owner->load_factor>0&&owner->load_factor<1;
}
static BOOL fp_fx_invoke(FPFxLoad load,void *manager,const char *path,FPFxVector *effects,void *name_owner){
    /* Stock constructor 0x1418fdea0 allocates the0x38-byte owner at context+28.
       Stock loader 0x1419002b0 supplies owner+8,not context+8. */
    return load(manager,path,effects,(char*)name_owner+8);
}
static const char *fp_fx_register(HMODULE module){
    wchar_t path[MAX_PATH];DWORD chars=GetModuleFileNameW(module,path,MAX_PATH);
    if(!chars||chars>=MAX_PATH)return "module path unavailable";
    wchar_t *end=wcsrchr(path,L'\\');if(!end)return "module folder unavailable";
    size_t prefix=(size_t)(end+1-path);
    const wchar_t filename[]=L"FloatingPathsBridgeEffects.arc";
    if(prefix+sizeof(filename)/sizeof(wchar_t)>MAX_PATH)return "module path too long";
    memcpy(end+1,filename,sizeof(filename));
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return "archive unavailable";
    LARGE_INTEGER size;BOOL sized=GetFileSizeEx(file,&size);
    if(!sized||size.QuadPart!=FP_FX_BYTES){CloseHandle(file);return "archive size mismatch";}
    unsigned char *bytes=HeapAlloc(GetProcessHeap(),0,FP_FX_BYTES);
    if(!bytes){CloseHandle(file);return "archive check allocation failed";}
    DWORD got=0;BOOL ok=ReadFile(file,bytes,FP_FX_BYTES,&got,NULL);CloseHandle(file);
    uint64_t hash=ok&&got==FP_FX_BYTES?fp_fx_hash(bytes,FP_FX_BYTES):0;
    HeapFree(GetProcessHeap(),0,bytes);
    if(hash!=FP_FX_HASH)return "archive fingerprint mismatch";
    uintptr_t base=(uintptr_t)GetModuleHandleW(NULL);
    if(!fp_fx_guards(base))return "loader code mismatch";
    uintptr_t owner,renderer,device,manager,fx_owner,other,vtable;
    if(!fp_fx_pointer(base+wb_refs[389],&owner)||!fp_fx_pointer(owner+0x88,&renderer)||
       !fp_fx_pointer(renderer,&vtable)||vtable!=base+wb_refs[358]||
       !fp_fx_pointer(renderer+0x260,&device)||!fp_fx_pointer(device+0xe0,&manager)||
       !fp_fx_pointer(manager,&vtable)||vtable!=base+wb_refs[387]||
       !fp_fx_pointer(device+0x118,&fx_owner)||!fp_fx_pointer(fx_owner+0x30,&other)||other!=manager)return "renderer chain unavailable";
    uintptr_t name_owner;
    FPFxNameOwner snapshot;
    if(!fp_fx_pointer(fx_owner,&vtable)||vtable!=base+wb_refs[386]||
       !fp_fx_pointer(fx_owner+0x28,&name_owner)||
       !fp_fx_read((void*)name_owner,&snapshot,sizeof(snapshot))||
       !fp_fx_owner_shape(&snapshot,(void*)manager))return "material registry shape mismatch";
    size_t table_bytes=((snapshot.capacity+63)/64)*8+snapshot.capacity*0x58;
    if(!fp_fx_accessible(snapshot.storage,table_bytes))return "material registry storage unavailable";
    if(snapshot.capacity-snapshot.count<2)return "insufficient material slots";
    fp_fx_family_before=snapshot.count;
    int32_t current=-1;
    if(IsThreadAFiber()){
        uintptr_t fiber=(uintptr_t)__readgsqword(0x20),context;
        if(!fp_fx_pointer(fiber,&context)||!fp_fx_read((void*)context,&current,sizeof(current)))return "fiber context unavailable";
    }
    if(current < -1||current>=256)return "fiber index outside known bounds";
    uint32_t lock_owner;unsigned char worker_flag;
    if(!fp_fx_read((void*)(manager+0x38),&lock_owner,sizeof(lock_owner))||
       !fp_fx_read((void*)(base+wb_refs[390]+(intptr_t)current),&worker_flag,1)||
       !fp_fx_thread_allowed(current,lock_owner,worker_flag))return "not in permitted effects-loading context";
    /* The verified engine helper at 0x141767035 rejects a drive-letter
       path before opening: first character must be / or backslash.
       Stock platform assets are mounted beneath /run_platform/. The absolute
       module path above remains solely for our Windows integrity check. */
    const char *engine_path=fp_fx_engine_path();
    /* Correct registry owner verified against the stock constructor and a live
      154-entry/256-slot table. Engine code performs the actual insertion. */
    FPFxLoad load=(FPFxLoad)(base+wb_refs[350]);
    if(!fp_fx_invoke(load,(void*)manager,engine_path,&fp_fx_retained,(void*)name_owner))return "engine archive load returned false";
    if(fp_fx_retained.count!=4||!fp_fx_retained.items)return "unexpected registered-effect count";
    if(!fp_fx_read((void*)(name_owner+0x10),&fp_fx_family_after,sizeof(fp_fx_family_after))||
       fp_fx_family_after!=fp_fx_family_before+2)return "unexpected material-family count";
    return "registered private bridge material family";
}
static BOOL fp_private_shader_trial(HMODULE module){
    const char *status=fp_fx_register(module);char line[240];
    snprintf(line,sizeof(line),"Working Bridges 1.1: private materials: %s;effects=%llu;families=%llu->%llu;thread=%lu\r\n",status,
             (unsigned long long)fp_fx_retained.count,(unsigned long long)fp_fx_family_before,(unsigned long long)fp_fx_family_after,(unsigned long)GetCurrentThreadId());
    failure_log_line(line);
    return !strcmp(status,"registered private bridge material family");
}
```


### reference/native/private_shader_manifest.h


```c
/* Generated from the exact supported game build and private archive. */
#define FP_FX_BYTES 236318u
#define FP_FX_HASH UINT64_C(0xb9812022d026160b)
static const unsigned char fp_fx_load_guard[24]={0x48,0x89,0x5c,0x24,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x48,0x83,0xec,0x70,0x49,0x8b,0xe9,0x48,0xc7,0x44,0x24,0x20};
static const unsigned char fp_fx_create_guard[24]={0x4c,0x89,0x4c,0x24,0x20,0x4c,0x89,0x44,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x41,0x54};
static const unsigned char fp_fx_finalize_guard[24]={0x44,0x88,0x44,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x41,0x56,0x41,0x57,0x48,0x8d,0xac};
```


### reference/rounded-deck/assets.py


```python
from setup import *
import importlib.util
spec=importlib.util.spec_from_file_location('stock_mesh_chunks',base/'cobra-tools/plugin/modules_export/mesh_chunks.py')
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
assets=d/'assets';assets.mkdir(exist_ok=True)
def material(f):
    # Regular Model instances have no extrusion transforms. Use the matching
    # stock layout, retaining each bridge texture, channel and surface value.
    stock=ET.parse(d/'inspect/po_digsite_plasticglossy01.fgm').getroot()
    root=ET.parse(f).getroot()
    root.set('shader_name',stock.get('shader_name'))
    for group,template in zip(root,stock):
        items={a.get('name'):a for a in group}
        group[:]=[]
        for attr in template:
            key=attr.get('name')
            if key=='pPerturbationViewFlag':
                assert attr.findtext('value')=='0'
                group.append(attr)
            else:
                assert group.tag=="textures" or items[key].get('dtype')==attr.get('dtype')
                group.append(items.pop(key))
        assert not set(items)-{'pExtrusionScaling'}
    name=f.stem.replace('fp_bridgedeck_','wb_corner_')
    ET.ElementTree(root).write(assets/(name+'.fgm'),encoding='unicode')
    return name

def mesh_for(mat,width):
    name=mat+'_'+str(width)
    m=Ms2File();m.load(str(d/'sbwb_round_cap_standard_small.ms2'),read_editable=True)
    info=m.model_infos[0];info.name=info.model.name=name;info.model.materials[0].name=mat
    mesh=info.model.meshes[0].mesh
    # Full disc underlaps the two straight end faces, exposing only the outside arc.
    N=48;radius=width/2;top=.001;bottom=-.040
    ang=2*np.pi*np.arange(N)/N;ring=np.column_stack([radius*np.cos(ang),radius*np.sin(ang)])
    xy=np.vstack(([0,0],ring));layer=lambda a,z:np.column_stack((a,np.full(len(a),z)))
    v=np.vstack((layer(xy,top),layer(xy,bottom),layer(ring,top),layer(ring,bottom))).astype(np.float32)
    n=N+1;tris=[]
    for i in range(N):
        k=(i+1)%N;a=2*n+i;b=2*n+k
        tris.extend([(0,1+i,1+k),(n,n+1+k,n+1+i),(a,a+N,b),(b,a+N,b+N)])
    old_v,old_t=mesh.vert_chunks[0],mesh.tri_chunks[0]
    mesh.shell_index=int(old_t.shell_index);mesh.shell_count=int(old_t.shell_count)
    mesh.material_effects=bool(old_v.weights_flag.material_effects);mesh.pack_base=old_v.pack_base;mesh.precision=old_v.precision
    arrays=('vertices','normals','normals_custom','tangents','use_blended_weights','shape_residues','negate_bitangents','wind','whatever','uvs','colors','center_keys','lod_keys','bone_indices','bone_weights')
    for key in arrays:setattr(mesh,key,np.repeat(getattr(mesh,key)[:1],len(v),axis=0))
    mesh.vertices[:]=v
    mesh.normals[:n]=[0,0,1];mesh.normals[n:2*n]=[0,0,-1]
    mesh.normals[2*n:]=layer(np.vstack((ring,ring))/radius,0)
    mesh.normals_custom[:]=mesh.normals
    mesh.tangents[:]=[0,1,0];mesh.tangents[2*n:]=[0,0,1]
    mesh.uvs[:,0,:]=.5+v[:,[1,0]]/4
    chunks=[];order=[]
    module.ChunkedMesh(tris,list(range(len(v))),chunks,order,0,False).partition()
    for key in arrays:setattr(mesh,key,getattr(mesh,key)[order].copy())
    mesh.vertex_count=len(order);mesh.tris=chunks;indices=[];offset=0
    for _,chunk in chunks:
        chunk=np.array(chunk,dtype=np.uint16);assert chunk.max()<60 and len(chunk)<=60
        indices.extend(chunk+offset);offset+=int(chunk.max())+1
    assert offset==len(order)
    mesh.tri_indices=np.flip(np.asarray(indices),axis=-1).reshape(-1).copy()
    engine=v[:,[0,2,1]];lo=engine.min(0);hi=engine.max(0)
    for key in ('bounds_min','bounds_min_repeat'):getattr(info,key).set(lo)
    for key in ('bounds_max','bounds_max_repeat'):getattr(info,key).set(hi)
    info.center.set((lo+hi)/2);info.radius=float(np.linalg.norm((hi-lo)/2))
    mesh.pack_verts();file=assets/(name+'.ms2');m.save(str(file))
    check=Ms2File();check.load(str(file),read_editable=True);obj=check.model_infos[0].model
    assert obj.materials[0].name.lower()==mat
    x=obj.meshes[0].mesh;assert len(x.tris)==4*N
    assert np.allclose(x.vertices,v[order],atol=.001)
    assert np.allclose(x.uvs[:,0,:],.5+x.vertices[:,[1,0]]/4,atol=.002)
    t=x.vertices[x.tris];norm=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0])
    assert np.all(np.sum(norm*x.normals[x.tris[:,0]],axis=1)>0)
if __name__=='__main__':
    for f in sorted(d.glob('fp_bridgedeck_*.fgm')):
        mat=material(f)
        for w in (4,6,8):mesh_for(mat,w)
    print('verified 39 corner models')
```


### reference/rounded-deck/effect_base.py


```python
from pathlib import Path
import hashlib, re, struct, sys, zlib
research=Path(r'YOUR_RESEARCH_ROOT/FloatingPathsResearch')
sys.path.insert(0,str(research/'colour-ui-research/shader-adaptation'))
from dxc_offline import assemble, validate, disassemble, remove_stats
stage=Path(__file__).parent
def read(path):
    return zlib.decompress(Path(path).read_bytes()[16:],-15)
stage_root=Path(__file__).resolve().parent.parent
stock=read('Win64/Effects/Effects_Final_Win64_SM60.arc')
private=read(stage_root/'Working-Bridges-1.0/Package/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc')
def u32(b,i):
    return struct.unpack_from('<I',b,i)[0]
def chunks(b):
    out={}
    for i in range(u32(b,28)):
        p=u32(b,32+4*i)
        out[b[p:p+4]]=b[p+8:p+8+u32(b,p+4)]
    return out
def shaders(data):
    out={}
    for match in re.finditer(b'ahsd3f',data):
        start=match.start()-2
        if data[start+64:start+68]!=b'DXBC':
            continue
        out[data[start+16:start+36]]=start
    return out
def dxbc(data,start):
    return data[start+64:start+64+u32(data,start+88)]
def checked(result):
    status,output,error=result
    assert status>=0,error
    return output
def fit(b,n):
    padding=n-len(b)
    assert padding>=0 and padding%4==0,(n,len(b))
    count=u32(b,28)
    head=bytearray(b[:32+4*count])
    head[4:20]=bytes(16)
    body=bytearray()
    for i in range(count):
        p=u32(b,32+4*i)
        tag=b[p:p+4]; payload=b[p+8:p+8+u32(b,p+4)]
        if tag==b'DXIL':
            payload+=bytes(padding)
        struct.pack_into('<I',head,32+4*i,len(head)+len(body))
        body+=tag+struct.pack('<I',len(payload))+payload
    out=head+body
    assert len(out)==n
    struct.pack_into('<I',out,24,n)
    return checked(validate(bytes(out),flags=1))
old_name=b'Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D'
new_name=b'FloatingPaths_BridgeDeck'

stage=Path(__file__).resolve().parent
old=b'Metallic_Roughness_MaterialCustomisation_Opaque_Weather'
new=b'FloatingPaths_RoundedDeck'
refs=shaders(stock)
def ids(at):
    record=stock[at:at+u32(stock,at+8)]
    return sorted((record.find(k),k,v)for k,v in refs.items() if k in record)
```


### reference/rounded-deck/make_effect.py


```python
from port_corner import *
from pathlib import Path
import json
def getmap(b):
    rec=b[b.rfind(b'snmd3f')-2:]
    sz,count=struct.unpack_from('<II',rec,24)
    assert len(rec)==32+sz+4*count
    data=rec[32:32+sz]
    string=lambda p:data[p:data.index(b'\0',p)]
    table={}
    for i in range(u32(rec,8)):
        name,pairs,n=struct.unpack_from('<QQQ',data,i*24)
        table[string(name)]=[(string(a),string(c)) for a,c in (struct.unpack_from('<QQ',data,pairs+j*16) for j in range(n))]
    return table
def packmap(table):
    blob=bytearray(len(table)*24);fix=[]
    def emit(s):
        off=len(blob);blob.extend(s+b'\0');return off
    def align():blob.extend(bytes((-len(blob))%8))
    for i,(key,pairs) in enumerate(table.items()):
        root=emit(key);align();start=len(blob);blob.extend(bytes(16*len(pairs)))
        struct.pack_into('<QQQ',blob,i*24,root,start,len(pairs));fix.extend([i*24,i*24+8])
        for j,(a,b) in enumerate(pairs):
            off=start+j*16
            ia=emit(a);ib=emit(b)
            struct.pack_into('<QQ',blob,off,ia,ib);fix.extend([off,off+8])
        align()
    fix.sort()
    h=private[private.rfind(b'snmd3f')-2:]
    return h[:8]+struct.pack('<II',len(table),0)+h[16:24]+struct.pack('<II',len(blob),len(fix))+blob+struct.pack('<'+'I'*len(fix),*fix)
def rename(b):
    for m in reversed(list(re.finditer(rb'[ -~]{8,200}\0',b))):
        if old in m[0]:b[m.start():m.end()]=m[0].replace(old,new).ljust(len(m[0]),bytes(1))
    assert old not in b
    return b
programs=[];effects=[]
for at in (41205152,41304864):
    fx=bytearray(stock[at:at+u32(stock,at+8)])
    assert old+b'_GBuffer' in fx and len(ids(at))==3
    for off,key,v in ids(at):
        rec=bytearray(stock[v:v+u32(stock,v+8)])
        n=u32(rec,48);assert n==len(dxbc(stock,v)) and u32(rec,12)==64+(n+7)//8*8
        if v in (41237568,41271224,41138032,41171600):
            shader=port(v)
            assert len(shader)%8==n%8
            rec[64:64+n]=shader
            for loc in (8,12,48):struct.pack_into('<I',rec,loc,u32(rec,loc)+len(shader)-n)
            assert len(rec)==u32(rec,8)
            rename(rec)
        else:
            assert v in (30681432,30760896)
        uid=hashlib.sha1(b'WorkingBridges/RoundedDeck/1'+rec[36:]).digest()
        assert uid not in stock and uid not in private
        rec[16:36]=uid;fx[off:off+20]=uid
        programs.append(bytes(rec))
    effects.append(rename(fx))
# Retain the original complete extrusion family and all its references.
mapping=getmap(private)
mapping[new]=[(a,new+b'_GBuffer' if a==b'GBuffer' else b) for a,b in getmap(stock)[old]]
assert len(mapping)==2 and (b'GBuffer',new+b'_GBuffer') in mapping[new]
prefix=private[:private.rfind(b'snmd3f')-2]
data=prefix+b''.join(programs+effects)+packmap(mapping)
assert getmap(data)==mapping
keys=shaders(data);assert len(keys)==12
for fx in effects:assert sum(k in fx for k in keys)==3
i=0
while i<len(data) and data[i+2:i+8]!=b'snmd3f':
    assert data[i+2:i+8] in (b'ahsd3f',b'xfxd3f') and u32(data,i+8)>0
    i+=u32(data,i+8)
assert i==data.rfind(b'snmd3f')-2
c=zlib.compressobj(1,zlib.DEFLATED,-15);body=c.compress(data)+c.flush()
blob=struct.pack('<BB6sII',0,1,b'talfed',len(body),len(data))+body
assert zlib.decompress(blob[16:],-15)==data
dest=stage/'Candidate/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc'
dest.write_bytes(blob)
h=14695981039346656037
for b in blob:h=((h^b)*1099511628211)&0xffffffffffffffff
p=stage/'Source/src/Shared/private_shader_manifest.h'
s=re.sub(r'FP_FX_BYTES [0-9]+u',f'FP_FX_BYTES {len(blob)}u',p.read_text())
s=re.sub(r'FP_FX_HASH UINT64_C\(0x[0-9a-f]+\)',f'FP_FX_HASH UINT64_C(0x{h:016x})',s)
p.write_text(s)
print('Verified archive',len(blob),hex(h))
```


### reference/rounded-deck/port_corner.py


```python
from effect_base import *
def insert_world_uv(text,uv,world):
    lines=text.splitlines(keepends=True)
    expected=[(6,0),(6,1),(4,0),(4,2)]
    for ident,(semantic,component) in zip((*uv,*world),expected):
        line,=[l for l in lines if l.startswith(f'  %{ident} =')]
        assert f'@dx.op.loadInput.f32(i32 4, i32 {semantic}, i32 0, i8 {component},' in line,line
    # Introduce the bridge UVs immediately after the stock input loads. The
    # view origin is the same register used by the current stock shader.
    assert re.search(r'cbufferLoadLegacy.*Handle %31, i32 72\)',text)
    idx=max(i for i,l in enumerate(lines) if re.match(r'  %\d+ = call float @dx.op.loadInput.f32',l))+1
    head,tail=''.join(lines[:idx]),''.join(lines[idx:])
    code=f'''  %deckView = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %31, i32 72)
  %deckOriginX = extractvalue %dx.types.CBufRet.f32 %deckView, 0
  %deckOriginZ = extractvalue %dx.types.CBufRet.f32 %deckView, 2
  %deckWorldX = fadd fast float %deckOriginX, %{world[0]}
  %deckWorldZ = fadd fast float %deckOriginZ, %{world[1]}
  %deckU = fmul fast float %deckWorldX, 2.500000e-01
  %deckV = fmul fast float %deckWorldZ, -2.500000e-01
'''
    for ident,axis in zip(uv,('U','V')):
        tail,count=re.subn(rf'%{ident}\b',f'%deck{axis}',tail)
        assert count>0,ident
    return head+code+tail

def insert_top_normal(text):
    signature=r'  %(\d+) = fadd fast float %(\d+), 0xBFEFFFDFE0000000\n  %(\d+) = fadd fast float %(\d+), 0xBFEFFFDFE0000000\n  %(\d+) = call float @dx.op.dot2.f32[^\n]+\n(?:[^\n]*\n){3}  %(\d+) = call float @dx.op.unary.f32\(i32 24, float %\d+\)[^\n]*\n'
    m=re.search(signature,text);assert m[1]=='2155' and m[3]=='2156'
    n=re.search(r'  %\d+ = call float @dx.op.dot3.f32\(i32 55, float %(\d+), float %(\d+), float %(\d+), float %\1, float %\2, float %\3\)',text[m.end():])
    idx=m.end()+n.start()
    assert re.search(r'^  %287 = fmul fast float',text,re.M)
    code=f'  %deckUp = fcmp fast ogt float %287, 0.000000e+00\n  %deckNormalZ = fsub fast float -0.000000e+00, %{m[3]}\n'
    tail=text[idx:]
    for i,(prior,val) in enumerate(zip(n.groups(),('%'+m[1],'1.000000e+00','%deckNormalZ'))):
        tag=f'deckNormal{i}'
        code+=f'  %{tag} = select i1 %deckUp, float {val}, float %{prior}\n'
        tail=re.sub(rf'%{prior}\b',f'%{tag}',tail)
    return text[:idx]+code+tail

def add_occlusion(text):
    uniform_pattern=r'(%\d+) = call %dx.types.ResRet.i32 @dx.op.(?:rawBufferLoad|bufferLoad).i32\(i32 (?:68|139), %dx.types.Handle %20, i32 (%\d+), i32 (\d+)'
    base=re.search(uniform_pattern,text)[2]
    indices={base:0}
    for ident,parent,increment in re.findall(r'(%\d+) = add i32 (%\d+), (\d+)',text):
        if parent==base:indices[ident]=int(increment)
    words={}
    for ret,index,offset in re.findall(uniform_pattern,text):
        if index not in indices:continue
        for ident,component in re.findall(r'(%\d+) = extractvalue %dx.types.ResRet.i32 '+re.escape(ret)+r', ([0-3])\b',text):
            words[indices[index]*64+int(offset)+int(component)*4]=ident
    marker_words=[words[200],words[240]];ao=words[256]
    bits=[struct.unpack("<i",struct.pack("<f",v))[0] for v in (-19.5,-37.25)]
    start=text.index('\n',text.index(marker_words[1]+' ='))+1
    guard=(f'  %fpMarker3 = icmp eq i32 {marker_words[0]}, {bits[0]}\n'
           f'  %fpMarker4 = icmp eq i32 {marker_words[1]}, {bits[1]}\n'
           '  %deckMaterial = and i1 %fpMarker3, %fpMarker4\n')
    # Both uniform words are defined before the inserted predicate.
    assert text.index(marker_words[0]+' =')<start
    text=text[:start]+guard+text[start:]
    umin=re.search(r'(%\d+) = call i32 @dx.op.binary.i32\(i32 40, i32 '+re.escape(ao)+r', i32 24575\)',text)[1]
    add=re.search(r'(%\d+) = add i32 '+re.escape(umin)+r', 0',text)[1]
    handle=re.search(r'(%\d+) = call %dx.types.Handle @dx.op.createHandle\([^\n]*i32 '+re.escape(add)+r', i1 true\)',text)[1]
    sampled=re.search(r'(%\d+) = call %dx.types.ResRet.f32 @dx.op.sample.f32\(i32 60, %dx.types.Handle '+re.escape(handle)+r',',text)[1]
    extract=re.search(r'  (%\d+) = extractvalue %dx.types.ResRet.f32 '+re.escape(sampled)+r', 0\n',text)
    assert extract is not None
    destination=extract[1]
    replacement=(f'  %fpOriginalAO = extractvalue %dx.types.ResRet.f32 {sampled}, 0\n'
                 f'  %fpStockNormalAO = extractvalue %dx.types.ResRet.f32 {sampled}, 3\n'
                 f'  {destination} = select i1 %deckMaterial, float %fpStockNormalAO, float %fpOriginalAO\n')
    text=text[:extract.start()]+replacement+text[extract.end():]
    return text

def add_picker_conversion(text):
    original=text
    norm=0.9561932269867481
    def literal(v):
        return '0x'+struct.pack('>d',struct.unpack('<f',struct.pack('<f',v))[0]).hex().upper()
    # First two colour channels correspond to the path floor and detail.
    matches=list(re.finditer(r'  (%\d+) = fdiv fast float (%\d+), (%\d+)\n  (%\d+) = fdiv fast float 1.000000e\+00, (%\d+)',text))
    assert len(matches)==4
    edits=[]
    for channel,m in enumerate(matches[:2]):
        s=m[1];prefix=text[:m.start()];h=re.findall(r'(%\d+) = call float @dx.op.unary.f32\(i32 22, float %\d+\)',prefix)[-1]
        vm,maximum=re.findall(r'(%\d+) = fadd fast float (%\d+), -1.000000e\+00',prefix)[-1]
        edits.append(dict(channel=channel,h=h,s=s,maximum=maximum,value_minus_one=vm))
    # Work back to front to preserve the patterns and scope of earlier matches.
    for e in reversed(edits):
        c=e['channel'];h=e['h'];s=e['s'];maximum=e['maximum'];vm=e['value_minus_one'];tag='q'+str(c)
        # Quantise H/S exactly as the native 5-bit encoder. The native 6-bit
        # squared-value decode is normalized at505050 to retain its visual pass.
        insertion=''
        for key,ident in [('h',h),('s',s)]:
            line=re.search(r'^  '+re.escape(ident)+r' = .*$',text,re.M)[0]
            old='%'+tag+key+'o';renamed=line.replace(ident+' =',old+' =',1)
            code=(renamed+'\n'+f'  %{tag}{key}a = fmul fast float {old}, 3.100000e+01\n'
                f'  %{tag}{key}b = call float @dx.op.unary.f32(i32 26, float %{tag}{key}a)\n'
                f'  %{tag}{key}c = fmul fast float %{tag}{key}b, {literal(1/31)}\n'
                f'  {ident} = select i1 %deckMaterial, float %{tag}{key}c, float {old}')
            text=text.replace(line,code,1)
        line=re.search(r'^  '+re.escape(s)+r' = .*$',text,re.M);at=line.end()
        tail=text[at:]
        # Preserve the max/min arithmetic used to calculate saturation earlier.
        tail=re.sub(re.escape(maximum)+r'\b','%'+tag+'v',tail)
        tail=re.sub(re.escape(vm)+r'\b','%'+tag+'vm',tail)
        code=(f'\n  %{tag}va = call float @dx.op.unary.f32(i32 24, float {maximum})\n'
            f'  %{tag}vb = fmul fast float %{tag}va, 6.300000e+01\n'
            f'  %{tag}vc = call float @dx.op.unary.f32(i32 26, float %{tag}vb)\n'
            f'  %{tag}vd = fmul fast float %{tag}vc, {literal(1/63)}\n'
            f'  %{tag}ve = fmul fast float %{tag}vd, %{tag}vd\n'
            f'  %{tag}vf = fmul fast float %{tag}ve, {literal(norm)}\n'
            f'  %{tag}v = select i1 %deckMaterial, float %{tag}vf, float {maximum}\n'
            f'  %{tag}vm = fadd fast float %{tag}v, -1.000000e+00')
        text=text[:at]+code+tail
    recovered=text
    for e in edits:
        tag='q'+str(e['channel'])
        recovered=re.sub(r'\n  %'+tag+r'va = .*?\n  %'+tag+r'vm = [^\n]*','',recovered,flags=re.S)
        for key in ('h','s'):
            ident=e[key]
            recovered=re.sub(r'^  %'+tag+key+r'[abc] = [^\n]*\n','',recovered,flags=re.M)
            recovered=re.sub(r'^  '+re.escape(ident)+r' = select i1 %deckMaterial,[^\n]*\n','',recovered,flags=re.M)
            recovered=recovered.replace('%'+tag+key+'o =',ident+' =')
        recovered=re.sub('%'+tag+r'vm\b',e['value_minus_one'],recovered)
        recovered=re.sub('%'+tag+r'v\b',e['maximum'],recovered)
    assert recovered==original,'Non-colour shader instructions changed'
    return text


def port(v):
    data=dxbc(stock,v);text=disassemble(data)
    uv,world=((42,43),(47,49)) if v in (41237568,41271224) else ((38,39),(45,47))
    edited=add_picker_conversion(add_occlusion(insert_top_normal(insert_world_uv(text,uv,world))))
    blob=checked(validate(checked(remove_stats(checked(assemble(edited.encode())))),flags=1))
    print(v,len(data),len(blob))
    for tag in (b'SFI0',b'ISG1',b'OSG1',b'PSV0'):
        assert chunks(blob)[tag]==chunks(data)[tag],tag
    (stage/f'corner{v}.ll').write_text(edited)
    return fit(blob,len(data)+max(0,(len(blob)-len(data)+7)//8)*8)
if __name__=='__main__':
    for v in (41237568,41271224,41138032,41171600):port(v)
```


### reference/rounded-deck/setup.py


```python
from pathlib import Path
import sys,logging,json,re,hashlib,shutil,struct,xml.etree.ElementTree as ET
d=Path(__file__).resolve().parent
out=d.parent/'Working-Bridges-1.0'
base=Path('YOUR_RESEARCH_ROOT')
r=base/'FloatingPathsResearch'
mod=out/'Package/SeanB_WorkingBridges'
sys.path[:0]=[str(base/'cobra-tools'),str(base/'binary-inspection-libs')]
import numpy as np
from generated.formats.ovl import OvlFile
from generated.formats.ms2 import Ms2File
logging.success=logging.info
logging.disable(logging.CRITICAL)
def read(f):
 o=OvlFile();o.load_hash_table();o.load(str(f.resolve()),{'game':'Jurassic World Evolution 3'});return o
def text(ptr):
 p,at=ptr;return p.data.getvalue()[at:].split(b'\0')[0].decode()
def component(x):
 root=x.stack[x.root_ptr]
 return {text(ptr):x.stack[root[24]][key]for key,ptr in x.stack[root[8]].items()}['CivilEngElement']
```


### reference/rounded-deck/style_palette.py


```python
from setup import *
import sqlite3
def material_input(hexcolour):
    # Standalone FGM constants are encoded RGB. The picker constructor's
    # saturation adjustment does not apply to stored overlay defaults.
    return tuple(int(hexcolour[i:i+2],16)/255 for i in (0,2,4))

def palette():
    db=sqlite3.connect((base/'research/path-database/c0paths.fdb').as_uri()+'?mode=ro',uri=True)
    styles={}
    for f in sorted((d/'sectors').glob('*.fgm')):
        stem=f.stem[len('wb_corner_'):]
        suffix='' if stem=='standard' else '_'+stem
        rows=[db.execute('SELECT OverlayColour0, OverlayColour1 FROM Elements WHERE Element=? COLLATE NOCASE',('PAT_'+width+suffix+'_Element',)).fetchone() for width in ['Small','Medium','Large']]
        assert all(x and (x[0],x[1] or None)==(rows[0][0],rows[0][1] or None) for x in rows),rows
        a,b=rows[0];styles[f.name]=[a,b or a]
    assert len(styles)==13
    db.close()
    return styles
def apply():
    styles=palette()
    target=d/'coloured';target.mkdir(exist_ok=True)
    for name,colours in styles.items():
        tree=ET.parse(d/'sectors'/name)
        tree.getroot().set('shader_name','FloatingPaths_RoundedDeck')
        fields={a.get('name'):a.find('value') for a in tree.getroot()[1]}
        for i,hexcolour in enumerate(colours,1):
            key='pCustomisation_Channel'+str(i)
            fields[key+'Colour'].text=' '.join(format(x,'.9f') for x in material_input(hexcolour))
            fields[key+'AllowInstanceColour'].text='0'
        tree.write(target/name,encoding='unicode')
    (d/'style-palette.json').write_text(json.dumps(styles,indent=2))
if __name__=='__main__':apply()
```


### reference/straight-deck/BRIDGE_MATERIAL_POLICY.md


```text
# Bridge material policy

All13 visible bridge styles share FloatingPaths_BridgeDeck and one private stock-derived colour lookup. Style textures and user colour controls remain separate. Invisible paths have no visible material.

Keep every private texture in fpbridge00000001,with one AUX file. Flush writes before recording AUX length. Verify contiguous,non-overlapping upload ranges and exact recorded/file byte sizes.

A compiled archive round trip alone does not prove runtime texture binding. Preserve the single-group rule from FP86/FP104. Do not copy the old Standard-specific contrast curve into new styles.

FP105 removes the old calibrated Standard lookup and the temporary tiled lookup;all13 material references point to fp_bridgedeck_shared.pcustomisation_hsvoffsettexture.tex. Native DLL,shader ARC,geometry,guest routing and save behaviour remain unchanged.
```


### reference/straight-deck/build_fp102_effect_archive.py


```python
from pathlib import Path
import struct,re,hashlib,json,zlib
r=Path.cwd();d=r/'guest-height-r102/private-archive';d.mkdir(parents=True,exist_ok=True)
raw=(r/'path-surface-research/effects-uncompressed.bin').read_bytes();records=json.loads((r/'colour-ui-research/shader-adaptation/archive-records.json').read_text());index={x['offset']:x for x in records}
old=b'Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D';new=b'FloatingPaths_BridgeDeck';keymap={};payloads=[];audit=[]
shader_offsets=(39413864,39443408,39468456,39529744,39553904,39583600)
variant_rows=json.loads((r/'colour-ui-research/shader-adaptation/original-variants.json').read_text());variants={x['offset']-64:x for x in variant_rows}
for at in shader_offsets:
 record=bytearray(raw[at:at+index[at]['size']]);assert record[2:8]==b'ahsd3f';key=bytes(record[16:36]);assert len(key)==20
 if at in variants:
  v=variants[at];data=(r/'path-surface-research/stock-normal'/('staged-'+v['name']+'.dxbc')).read_bytes();assert len(data)==v['bytes'];record[64:64+len(data)]=data
 # Debug name strings keep their original storage length and offsets.
 for m in reversed(list(re.finditer(rb'[\x20-\x7e]{8,180}\0',record))):
  text=m.group()[:-1]
  if old in text:
   replacement=text.replace(old,new);record[m.start():m.end()]=replacement+b'\0'*(len(text)+1-len(replacement))
 newkey=hashlib.sha1(b'FloatingPaths/stock-normal/v2\0'+key+bytes(record[36:])).digest();record[16:36]=newkey;keymap[key]=newkey;payloads.append(bytes(record));audit.append({'source_offset':at,'kind':'ahsd3f','bytes':len(record),'key':newkey.hex(),'shader_replaced':at in variants})
for at in (39497984,39613280):
 record=bytearray(raw[at:at+index[at]['size']]);assert record[2:8]==b'xfxd3f';refs=[]
 for oldkey,newkey in keymap.items():
  count=record.count(oldkey)
  if count:record=bytearray(record.replace(oldkey,newkey));refs.append({'key':newkey.hex(),'references':count})
 assert len(refs)==3,(at,refs)
 renamed=0
 for m in reversed(list(re.finditer(rb'[\x20-\x7e]{8,180}\0',record))):
  text=m.group()[:-1]
  if old in text:
   replacement=text.replace(old,new);record[m.start():m.end()]=replacement+b'\0'*(len(text)+1-len(replacement));renamed+=1
 assert renamed>0
 payloads.append(bytes(record));audit.append({'source_offset':at,'kind':'xfxd3f','bytes':len(record),'references':refs,'renamed_strings':renamed})
# Decode the stock name/pass map's PtrMov blob. Header count is not byte size.
snmd=raw[48519528:];size,count=struct.unpack_from('<II',snmd,24);source=snmd[32:32+size];relocations=struct.unpack_from('<'+'I'*count,snmd,32+size)
assert len(snmd)==32+size+4*count
string=lambda p:source[p:source.index(b'\0',p)]
matched=[]
for i in range(struct.unpack_from('<I',snmd,8)[0]):
 name,pairs,n=struct.unpack_from('<QQQ',source,i*24)
 if string(name)==old:matched=[(string(a),string(b))for a,b in(struct.unpack_from('<QQ',source,pairs+j*16)for j in range(n))]
assert len(matched)==9
blob=bytearray(24);fixups=[]
def text(s):
 at=len(blob);blob.extend(s+b'\0');return at
def align():blob.extend(bytes((-len(blob))%8))
rootname=text(new);align();pairs=len(blob);blob.extend(bytes(16*len(matched)))
struct.pack_into('<QQQ',blob,0,rootname,pairs,len(matched));fixups.extend((0,8))
for i,(passname,effect) in enumerate(matched):
 a=text(passname);b=text(effect.replace(old,new));struct.pack_into('<QQ',blob,pairs+i*16,a,b);fixups.extend((pairs+i*16,pairs+i*16+8))
align()
name_record=snmd[:8]+struct.pack('<II',1,0)+snmd[16:24]+struct.pack('<II',len(blob),len(fixups))+blob+struct.pack('<'+'I'*len(fixups),*fixups)
assert name_record[2:8]==b'snmd3f'
for offset in fixups:
 value=struct.unpack_from('<Q',blob,offset)[0];assert value<len(blob)
# Re-read all strings and pointer pairs; no reference into the old archive.
root,ps,n=struct.unpack_from('<QQQ',blob)
read=lambda p:blob[p:blob.index(0,p)]
assert read(root)==new and n==9
assert [(read(a),read(b))for a,b in(struct.unpack_from('<QQ',blob,ps+i*16)for i in range(n))]==[(a,b.replace(old,new))for a,b in matched]
payload=b''.join(payloads)+name_record
c=zlib.compressobj(1,zlib.DEFLATED,-15);compressed=c.compress(payload)+c.flush();arc=struct.pack('<BB6sII',0,1,b'talfed',len(compressed),len(payload))+compressed
assert zlib.decompress(arc[16:],-15)==payload
(d/'FloatingPathsBridgeEffects.arc').write_bytes(arc)
report={'status':'Offline candidate;not loaded or installed','bytes':len(arc),'uncompressed':len(payload),'private_material':new.decode(),'records':audit,'name_record_passes':[(a.decode(),b.replace(old,new).decode())for a,b in matched],'pointer_fixups':len(fixups),'source_pointer_fixups':count,'source_snmd_bytes':len(snmd),'dependencies':'Non-GBuffer passes reuse existing stock effect names;no source archive records overwritten.','remaining':'Engine loader invocation and record-name registration untested;do not distribute yet.'}
(d/'verification.json').write_text(json.dumps(report,indent=2));print('Private bundle prepared:',len(arc),'bytes;6 shader records,2 effect records,1 private name map;all references checked.')
```


### reference/straight-deck/build_fp119_shader.py


```python
from pathlib import Path
import sys,re,json,struct,zlib,hashlib
import numpy as np
r=Path.cwd();d=r/'guest-height-r119/shader';d.mkdir(parents=True,exist_ok=True);sys.path.insert(0,str(r/'colour-ui-research/shader-adaptation'))
from dxc_offline import assemble,remove_stats,validate,disassemble
raw=zlib.decompress((r/'guest-height-r118/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc').read_bytes()[16:],-15)
records=json.loads((r/'guest-height-r102/private-archive/verification.json').read_text())['records'];patch=bytearray(raw);offset=0;keymap={};rows=[]
def chunks(b):return {b[p:p+4]:b[p+8:p+8+struct.unpack_from('<I',b,p+4)[0]]for p in struct.unpack_from('<'+'I'*struct.unpack_from('<I',b,28)[0],b,32)}
def fit(b,n):
 count=struct.unpack_from('<I',b,28)[0];head=bytearray(b[:32+4*count]);head[4:20]=bytes(16);body=bytearray();padding=n-len(b);assert padding>=0 and padding%4==0,(len(b),n)
 for i in range(count):
  p=struct.unpack_from('<I',b,32+4*i)[0];size=struct.unpack_from('<I',b,p+4)[0];tag=b[p:p+4];part=b[p+8:p+8+size]
  if tag==b'DXIL':part+=bytes(padding)
  struct.pack_into('<I',head,32+4*i,len(head)+len(body));body+=tag+struct.pack('<I',len(part))+part
 out=head+body;assert len(out)==n;struct.pack_into('<I',out,24,n);status,out,error=validate(bytes(out),flags=1);assert status>=0,error;return out
for rec in records:
 n=rec['bytes'];record=raw[offset:offset+n]
 if rec['source_offset'] in (39443408,39529744):
  assert record[64:68]==b'DXBC';window=struct.unpack_from('<I',record,64+24)[0];old=record[64:64+window];original=disassemble(old);text=original
  pattern=r'^  (%\d+) = select i1 (%\d+), float 0.000000e\+00, float (%\d+)$';edits=[]
  for j,m in reversed(list(enumerate(re.finditer(pattern,text,re.M)))):
   out,flag,z=m.groups();tag='sbcap'+str(j)
   code=(f'  %{tag}a = call float @dx.op.unary.f32(i32 6, float {z})\n'
    f'  %{tag}b = fadd fast float %{tag}a, -2.000000e+00\n'
    f'  %{tag}g = fcmp ogt float %{tag}b, 0.000000e+00\n'
    f'  %{tag}c = select i1 %{tag}g, float %{tag}b, float 0.000000e+00\n'
    f'  %{tag}d = fcmp ogt float {z}, 0.000000e+00\n'
    f'  %{tag}e = fsub fast float 0.000000e+00, %{tag}c\n'
    f'  %{tag}f = select i1 %{tag}d, float %{tag}c, float %{tag}e\n'
    f'  {out} = select i1 {flag}, float %{tag}f, float {z}')
   edits.append({'output':out,'endpoint_collapse_flag':flag,'longitudinal_position':z});text=text[:m.start()]+code+text[m.end():]
  assert len(edits)==2,edits
  # Removing the inserted instructions reconstructs the exact original IR.
  recovered=re.sub(r'^  %sbcap\d+[a-g] = [^\n]*\n','',text,flags=re.M)
  for e in edits:recovered=recovered.replace(f"  {e['output']} = select i1 {e['endpoint_collapse_flag']}, float %sbcap{1-edits.index(e)}f, float {e['longitudinal_position']}",f"  {e['output']} = select i1 {e['endpoint_collapse_flag']}, float 0.000000e+00, float {e['longitudinal_position']}")
  assert recovered==original,'Unexpected shader changes'
  types=re.findall(r'^(%(?:"[^\"]+"|[\w.]+)) = type ',text,re.M)
  for j,t in sorted(enumerate(types),key=lambda v:-len(v[1])):
   if not t.startswith('%dx.'):text=re.sub(re.escape(t)+r'(?![\w.])','%T'+str(j),text)
  status,b,error=assemble(text.encode());assert status>=0,error
  status,b,error=remove_stats(b);assert status>=0,error
  b=fit(b,window);name='ms'if rec['source_offset']==39443408 else'vs';(d/(name+'.ll')).write_text(text);(d/(name+'.dxbc')).write_bytes(b);(d/(name+'-original.dxbc')).write_bytes(old)
  before,after=chunks(old),chunks(b)
  for k in (b'SFI0',b'ISG1',b'OSG1',b'PSV0'):
   if k in before:assert before[k]==after[k],(name,k)
  newrecord=bytearray(record);newrecord[64:64+window]=b;oldkey=bytes(newrecord[16:36]);newkey=hashlib.sha1(b'SeanB/endpoint-extension/v1'+bytes(newrecord[36:])).digest();newrecord[16:36]=newkey;patch[offset:offset+n]=newrecord;keymap[oldkey]=newkey;rows.append({'stage':name,'record_offset':offset,'window':window,'edits':edits,'interface':'Identical','validation':'PASS'})
 offset+=n
# Update only the private effect records that reference these stage keys.
offset=0
for rec in records:
 n=rec['bytes']
 if rec['kind']=='xfxd3f':
  record=bytes(patch[offset:offset+n])
  for oldkey,newkey in keymap.items():record=record.replace(oldkey,newkey)
  patch[offset:offset+n]=record
 offset+=n
assert len(raw)==len(patch)
c=zlib.compressobj(1,zlib.DEFLATED,-15);compressed=c.compress(patch)+c.flush();arc=struct.pack('<BB6sII',0,1,b'talfed',len(compressed),len(patch))+compressed;(d/'FloatingPathsBridgeEffects.arc').write_bytes(arc)
# Reproduce the traced collapsed-coordinate branch for the entire current mesh.
sys.path.insert(0,str(r.parent/'cobra-tools'));from generated.formats.ms2 import Ms2File
m=Ms2File();m.load(str(r/'guest-height-r118/roundtrip/fp_bridge_deck_standard.ms2'),read_editable=True);v=m.model_infos[0].model.meshes[0].mesh.vertices.copy();z=v[:,1];extension=np.sign(z)*np.maximum(np.abs(z)-2.,0.);bank=np.where(z>0,20.,0.);oldz=bank;newz=bank+extension
assert oldz.min()==0 and oldz.max()==20 and newz.min()<-1.99 and newz.max()>21.99
assert np.all(np.abs(extension[np.abs(z)<=2.001])<.00001)
report={'status':'PASS','changes':rows,'scope':'Private VS and MS longitudinal collapse output only;PS bytes and all remaining archive records unchanged except key references','formula':'when collapse flag set: sign(z)*max(abs(z)-2,0);otherwise retain z','cpu_reproduction':{'bank_distance':20,'original_output_longitudinal_bounds':[float(oldz.min()),float(oldz.max())],'new_output_longitudinal_bounds':[float(newz.min()),float(newz.max())],'core_unchanged':True},'runtime_limit':'Active GPU flag and endpoint-only behaviour not live-confirmed;internal segment cap overlap must be checked','sha256':hashlib.sha256(arc).hexdigest(),'bytes':len(arc)};(d/'verification.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
```


### reference/straight-deck/build_fp84_colour_adapter.py


```python
"""Bridge-only native colour packing; retain fixed-size archive windows."""
from pathlib import Path
import sys,re,json,struct,zlib,hashlib
r=Path(__file__).resolve().parent;a=r/'colour-ui-research/shader-adaptation';sys.path.insert(0,str(a))
from dxc_offline import assemble,remove_stats,validate,disassemble
d=r/'colour-ui-research/fp84';d.mkdir(exist_ok=True)
norm=json.loads((r/'colour-ui-research/fp83/native-packing-reproduction.json').read_text(encoding='utf-8'))['grey_anchor_normalisation']
def literal(v):return '0x'+struct.pack('>d',struct.unpack('<f',struct.pack('<f',v))[0]).hex().upper()
rows=[]
for row in json.loads((a/'original-variants.json').read_text(encoding='utf-8')):
    name=row['name'];text=(a/('adapter-'+name+'.ll')).read_text(encoding='utf-8');original=text
    # First two colour channels correspond to the path floor and detail.
    matches=list(re.finditer(r'  (%\d+) = fdiv fast float (%\d+), (%\d+)\n  (%\d+) = fdiv fast float 1.000000e\+00, (%\d+)',text))
    assert len(matches)==4
    edits=[]
    for channel,m in enumerate(matches[:2]):
        s=m[1];prefix=text[:m.start()];h=re.findall(r'(%\d+) = call float @dx.op.unary.f32\(i32 22, float %\d+\)',prefix)[-1]
        vm,maximum=re.findall(r'(%\d+) = fadd fast float (%\d+), -1.000000e\+00',prefix)[-1]
        edits.append(dict(channel=channel,h=h,s=s,maximum=maximum,value_minus_one=vm))
    # Work back to front to preserve the patterns and scope of earlier matches.
    for e in reversed(edits):
        c=e['channel'];h=e['h'];s=e['s'];maximum=e['maximum'];vm=e['value_minus_one'];tag='q'+str(c)
        # Quantise H/S exactly as the native 5-bit encoder. The native 6-bit
        # squared-value decode is normalized at505050 to retain its visual pass.
        insertion=''
        for key,ident in [('h',h),('s',s)]:
            line=re.search(r'^  '+re.escape(ident)+r' = .*$',text,re.M)[0]
            old='%'+tag+key+'o';renamed=line.replace(ident+' =',old+' =',1)
            code=(renamed+'\n'+f'  %{tag}{key}a = fmul fast float {old}, 3.100000e+01\n'
                f'  %{tag}{key}b = call float @dx.op.unary.f32(i32 26, float %{tag}{key}a)\n'
                f'  %{tag}{key}c = fmul fast float %{tag}{key}b, {literal(1/31)}\n'
                f'  {ident} = select i1 %C, float %{tag}{key}c, float {old}')
            text=text.replace(line,code,1)
        line=re.search(r'^  '+re.escape(s)+r' = .*$',text,re.M);at=line.end()
        tail=text[at:]
        # Preserve the max/min arithmetic used to calculate saturation earlier.
        tail=re.sub(re.escape(maximum)+r'\b','%'+tag+'v',tail)
        tail=re.sub(re.escape(vm)+r'\b','%'+tag+'vm',tail)
        code=(f'\n  %{tag}va = call float @dx.op.unary.f32(i32 24, float {maximum})\n'
            f'  %{tag}vb = fmul fast float %{tag}va, 6.300000e+01\n'
            f'  %{tag}vc = call float @dx.op.unary.f32(i32 26, float %{tag}vb)\n'
            f'  %{tag}vd = fmul fast float %{tag}vc, {literal(1/63)}\n'
            f'  %{tag}ve = fmul fast float %{tag}vd, %{tag}vd\n'
            f'  %{tag}vf = fmul fast float %{tag}ve, {literal(norm)}\n'
            f'  %{tag}v = select i1 %C, float %{tag}vf, float {maximum}\n'
            f'  %{tag}vm = fadd fast float %{tag}v, -1.000000e+00')
        text=text[:at]+code+tail
    recovered=text
    for e in edits:
        tag='q'+str(e['channel'])
        recovered=re.sub(r'\n  %'+tag+r'va = .*?\n  %'+tag+r'vm = [^\n]*','',recovered,flags=re.S)
        for key in ('h','s'):
            ident=e[key]
            recovered=re.sub(r'^  %'+tag+key+r'[abc] = [^\n]*\n','',recovered,flags=re.M)
            recovered=re.sub(r'^  '+re.escape(ident)+r' = select i1 %C,[^\n]*\n','',recovered,flags=re.M)
            recovered=recovered.replace('%'+tag+key+'o =',ident+' =')
        recovered=re.sub('%'+tag+r'vm\b',e['value_minus_one'],recovered)
        recovered=re.sub('%'+tag+r'v\b',e['maximum'],recovered)
    assert recovered==original,'Non-colour shader instructions changed'
    # Type identifiers are not GPU binding names. Shortening them makes room
    # for the arithmetic while preserving every archive record's exact size.
    types=re.findall(r'^(%(?:"[^"]+"|[\w.]+)) = type ',text,re.M)
    renamed_types={}
    for i,t in enumerate(types):
        if t.startswith('%dx.'):continue
        renamed_types[t]='%T'+str(i)
    for old,new in sorted(renamed_types.items(),key=lambda x:-len(x[0])):
        text=re.sub(re.escape(old)+r'(?![\w.])',lambda _:new,text)
    (d/(name+'.ll')).write_text(text,encoding='utf-8')
    status,b,err=assemble(text.encode('utf-8'));assert status>=0,(name,err)
    status,b,err=remove_stats(b);assert status>=0,err
    status,b,err=validate(b,flags=1);assert status>=0,(name,err)
    assert len(b)<=row['bytes'],(name,len(b),row['bytes'])
    (d/(name+'.dxbc')).write_bytes(b)
    rows.append(dict(name=name,bytes=len(b),window=row['bytes'],offset=row['offset'],edits=edits,renamed_types=renamed_types))
(d/'adapter-verification.json').write_text(json.dumps(dict(status='Assembled and validated; archive/GPU tests pending',variants=rows,grey_normalisation=norm),indent=2),encoding='utf-8')
print(json.dumps([dict(name=x['name'],bytes=x['bytes'],window=x['window'])for x in rows],indent=2))
```


### reference/straight-deck/build_private_effect_archive.py


```python
from pathlib import Path
import struct,re,hashlib,json,zlib
r=Path.cwd();d=r/'packaging-research/shader-folder/private-archive';d.mkdir(exist_ok=True)
raw=(r/'path-surface-research/effects-uncompressed.bin').read_bytes();records=json.loads((r/'colour-ui-research/shader-adaptation/archive-records.json').read_text());index={x['offset']:x for x in records}
old=b'Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D';new=b'FloatingPaths_BridgeDeck';keymap={};payloads=[];audit=[]
shader_offsets=(39413864,39443408,39468456,39529744,39553904,39583600)
variant_rows=json.loads((r/'colour-ui-research/shader-adaptation/original-variants.json').read_text());variants={x['offset']-64:x for x in variant_rows}
for at in shader_offsets:
 record=bytearray(raw[at:at+index[at]['size']]);assert record[2:8]==b'ahsd3f';key=bytes(record[16:36]);assert len(key)==20
 if at in variants:
  v=variants[at];data=(r/'path-surface-research/world-uv'/('staged-'+v['name']+'.dxbc')).read_bytes();assert len(data)==v['bytes'];record[64:64+len(data)]=data
 # Debug name strings keep their original storage length and offsets.
 for m in reversed(list(re.finditer(rb'[\x20-\x7e]{8,180}\0',record))):
  text=m.group()[:-1]
  if old in text:
   replacement=text.replace(old,new);record[m.start():m.end()]=replacement+b'\0'*(len(text)+1-len(replacement))
 newkey=hashlib.sha1(b'FloatingPaths/world-uv/v1\0'+key+bytes(record[36:])).digest();record[16:36]=newkey;keymap[key]=newkey;payloads.append(bytes(record));audit.append({'source_offset':at,'kind':'ahsd3f','bytes':len(record),'key':newkey.hex(),'shader_replaced':at in variants})
for at in (39497984,39613280):
 record=bytearray(raw[at:at+index[at]['size']]);assert record[2:8]==b'xfxd3f';refs=[]
 for oldkey,newkey in keymap.items():
  count=record.count(oldkey)
  if count:record=bytearray(record.replace(oldkey,newkey));refs.append({'key':newkey.hex(),'references':count})
 assert len(refs)==3,(at,refs)
 renamed=0
 for m in reversed(list(re.finditer(rb'[\x20-\x7e]{8,180}\0',record))):
  text=m.group()[:-1]
  if old in text:
   replacement=text.replace(old,new);record[m.start():m.end()]=replacement+b'\0'*(len(text)+1-len(replacement));renamed+=1
 assert renamed>0
 payloads.append(bytes(record));audit.append({'source_offset':at,'kind':'xfxd3f','bytes':len(record),'references':refs,'renamed_strings':renamed})
# Decode the stock name/pass map's PtrMov blob. Header count is not byte size.
snmd=raw[48519528:];size,count=struct.unpack_from('<II',snmd,24);source=snmd[32:32+size];relocations=struct.unpack_from('<'+'I'*count,snmd,32+size)
assert len(snmd)==32+size+4*count
string=lambda p:source[p:source.index(b'\0',p)]
matched=[]
for i in range(struct.unpack_from('<I',snmd,8)[0]):
 name,pairs,n=struct.unpack_from('<QQQ',source,i*24)
 if string(name)==old:matched=[(string(a),string(b))for a,b in(struct.unpack_from('<QQ',source,pairs+j*16)for j in range(n))]
assert len(matched)==9
blob=bytearray(24);fixups=[]
def text(s):
 at=len(blob);blob.extend(s+b'\0');return at
def align():blob.extend(bytes((-len(blob))%8))
rootname=text(new);align();pairs=len(blob);blob.extend(bytes(16*len(matched)))
struct.pack_into('<QQQ',blob,0,rootname,pairs,len(matched));fixups.extend((0,8))
for i,(passname,effect) in enumerate(matched):
 a=text(passname);b=text(effect.replace(old,new));struct.pack_into('<QQ',blob,pairs+i*16,a,b);fixups.extend((pairs+i*16,pairs+i*16+8))
align()
name_record=snmd[:8]+struct.pack('<II',1,0)+snmd[16:24]+struct.pack('<II',len(blob),len(fixups))+blob+struct.pack('<'+'I'*len(fixups),*fixups)
assert name_record[2:8]==b'snmd3f'
for offset in fixups:
 value=struct.unpack_from('<Q',blob,offset)[0];assert value<len(blob)
# Re-read all strings and pointer pairs; no reference into the old archive.
root,ps,n=struct.unpack_from('<QQQ',blob)
read=lambda p:blob[p:blob.index(0,p)]
assert read(root)==new and n==9
assert [(read(a),read(b))for a,b in(struct.unpack_from('<QQ',blob,ps+i*16)for i in range(n))]==[(a,b.replace(old,new))for a,b in matched]
payload=b''.join(payloads)+name_record
c=zlib.compressobj(1,zlib.DEFLATED,-15);compressed=c.compress(payload)+c.flush();arc=struct.pack('<BB6sII',0,1,b'talfed',len(compressed),len(payload))+compressed
assert zlib.decompress(arc[16:],-15)==payload
(d/'FloatingPathsBridgeEffects.arc').write_bytes(arc)
report={'status':'Offline candidate;not loaded or installed','bytes':len(arc),'uncompressed':len(payload),'private_material':new.decode(),'records':audit,'name_record_passes':[(a.decode(),b.replace(old,new).decode())for a,b in matched],'pointer_fixups':len(fixups),'source_pointer_fixups':count,'source_snmd_bytes':len(snmd),'dependencies':'Non-GBuffer passes reuse existing stock effect names;no source archive records overwritten.','remaining':'Engine loader invocation and record-name registration untested;do not distribute yet.'}
(d/'verification.json').write_text(json.dumps(report,indent=2));print('Private bundle prepared:',len(arc),'bytes;6 shader records,2 effect records,1 private name map;all references checked.')
```


### reference/straight-deck/build_stock_normal_candidate.py


```python
from pathlib import Path
import re,json,sys
r=Path.cwd();out=r/'path-surface-research/stock-normal';out.mkdir(exist_ok=True);sys.path.insert(0,str(r/'colour-ui-research/shader-adaptation'));from dxc_offline import assemble,remove_stats,validate
rows=[]
for row in json.loads((r/'colour-ui-research/shader-adaptation/original-variants.json').read_text()):
 name=row['name'];s=(r/'path-surface-research/world-uv'/(name+'.ll')).read_text()
 # Locate the normal-map decode followed by tangent-space to lighting-space transform.
 pattern=r'  %(\d+) = fadd fast float %(\d+), 0xBFEFFFDFE0000000\n  %(\d+) = fadd fast float %(\d+), 0xBFEFFFDFE0000000\n  %(\d+) = call float @dx.op.dot2.f32[^\n]+\n(?:[^\n]*\n){3}  %(\d+) = call float @dx.op.unary.f32\(i32 24, float %\d+\)[^\n]*\n'
 matches=list(re.finditer(pattern,s));assert len(matches)==1,(name,len(matches));m=matches[0];nx,ny,nz=m.group(1),m.group(3),m.group(6)
 tail=s[m.end():];dot=re.search(r'  %\d+ = call float @dx.op.dot3.f32\(i32 55, float %(\d+), float %(\d+), float %(\d+), float %\1, float %\2, float %\3\)',tail);assert dot
 ids=dot.groups();anchor=m.end()+dot.start();before=s[:anchor];after=s[anchor:]
 code=f'  %bridgeNormalZ = fsub fast float -0.000000e+00, %{ny}\n  %bridgeUpFacing = fcmp fast ogt float %281, 0.000000e+00\n  %bridgeNormalScope = and i1 %C, %bridgeUpFacing\n'
 for axis,(old,val) in enumerate(zip(ids,('%'+nx,'1.000000e+00','%bridgeNormalZ'))):
  code+=f'  %bridgeNormal{axis} = select i1 %bridgeNormalScope, float {val}, float %{old}\n'
  after=re.sub('%'+old+r'\b',f'%bridgeNormal{axis}',after)
 s=before+code+after;(out/(name+'.ll')).write_text(s)
 status,data,error=assemble(s.encode());assert status>=0,(name,error)
 status,data,error=remove_stats(data);assert status>=0,error
 status,data,error=validate(data,flags=1);assert status>=0,(name,error)
 (out/(name+'.dxbc')).write_bytes(data);rows.append({'name':name,'normal_components':[nx,nz,ny],'old_output':ids,'status':'DXC validated'})
(out/'verification.json').write_text(json.dumps({'variants':rows,'scope':'Private sentinel only;Stock flat-surface blend normalize(decodedRed,1,-decodedGreen);up-facing only;all other instructions retained'},indent=2));print(json.dumps(rows,indent=2))
```


### reference/straight-deck/build_world_uv_candidate.py


```python
from pathlib import Path
import re,json,sys,struct,hashlib,math
r=Path.cwd();sys.path.insert(0,str(r/'colour-ui-research/shader-adaptation'))
from dxc_offline import assemble,remove_stats,validate
out=r/'path-surface-research/world-uv';out.mkdir(exist_ok=True)
styles=json.loads((r/'path-ui-research/fp85/style-assets.json').read_text())['styles'];assert all(x.get('stock_scale',.25)==.25 for x in styles if not x['invisible'])
rows=[]
for row in json.loads((r/'colour-ui-research/shader-adaptation/original-variants.json').read_text()):
 name=row['name'];original=(r/'colour-ui-research/fp84'/(name+'.ll')).read_text();text=original
 uv=(34,35) if name.endswith('SM65') else (36,37);world=(38,40) if name.endswith('SM65') else (41,43)
 anchor='  %C = and i1 %A, %B\n';assert text.count(anchor)==1
 a,b=text.split(anchor)
 code='''  %bridgeView = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %24, i32 72)
  %bridgeOriginX = extractvalue %dx.types.CBufRet.f32 %bridgeView, 0
  %bridgeOriginZ = extractvalue %dx.types.CBufRet.f32 %bridgeView, 2
  %bridgeWorldX = fadd fast float %bridgeOriginX, %WX
  %bridgeWorldZ = fadd fast float %bridgeOriginZ, %WZ
  %bridgeWorldU = fmul fast float %bridgeWorldX, 2.500000e-01
  %bridgeWorldV = fmul fast float %bridgeWorldZ, -2.500000e-01
  %bridgeU = select i1 %C, float %bridgeWorldU, float %OU
  %bridgeV = select i1 %C, float %bridgeWorldV, float %OV
'''.replace('%WX','%'+str(world[0])).replace('%WZ','%'+str(world[1])).replace('%OU','%'+str(uv[0])).replace('%OV','%'+str(uv[1]))
 changed=b
 for old,new in zip(uv,('bridgeU','bridgeV')):changed=re.sub(r'%'+str(old)+r'\b','%'+new,changed)
 text=a+anchor+code+changed
 recovered=changed
 for old,new in zip(uv,('bridgeU','bridgeV')):recovered=re.sub('%'+new+r'\b','%'+str(old),recovered)
 assert a+anchor+recovered==original
 (out/(name+'.ll')).write_text(text)
 status,data,error=assemble(text.encode());assert status>=0,(name,error)
 status,data,error=remove_stats(data);assert status>=0,error
 status,data,error=validate(data,flags=1);assert status>=0,(name,error)
 assert any(data[4:20]);(out/(name+'.dxbc')).write_bytes(data)
 rows.append({'name':name,'status':'DXC validated and signed','bytes':len(data),'old_window':row['bytes'],'sha256':hashlib.sha256(data).hexdigest(),'original_instructions_recover_exactly':True})
checks=0
for point in ((0,0),(123.25,-44.75),(-453.3,987.12)):
 expected=(point[0]*.25,-point[1]*.25)
 for angle in (0,15,45,90,180,270):
  for origin in ((0,0),(100,-100),(-10000,10000)):
   relative=(point[0]-origin[0],point[1]-origin[1]);result=((relative[0]+origin[0])*.25,-(relative[1]+origin[1])*.25)
   assert all(math.isclose(x,y,abs_tol=1e-10)for x,y in zip(result,expected));checks+=1
report={'status':'Offline shader candidate only;not installed','variants':rows,'math_checks':checks,'stock_formula':'U=(lightingPosition.x+viewOrigin.x)*0.25;V=-(lightingPosition.z+viewOrigin.z)*0.25','all13_styles_scale':.25,'scope':'Only private sentinel materials select world UV;original instruction stream otherwise exact FP84. FP96 native helper and installed files unchanged.','remaining':'Actual rendering and own-folder effect loading unverified.'}
(out/'verification.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
```


### reference/straight-deck/prepare_fp105.py


```python
from pathlib import Path
import shutil,json,hashlib,logging,sys,xml.etree.ElementTree as E,types,os
r=Path.cwd();d=r/'guest-height-r105';pkg=d/'FloatingPathsProbe';src=r/'source-r105/Main';src.mkdir(parents=True,exist_ok=True);shutil.copytree(r/'guest-height-r104/FloatingPathsProbe',pkg,dirs_exist_ok=True)
sys.path.insert(0,str(r.parent/'cobra-tools'));from generated.formats.ovl import OvlFile
logging.success=logging.info;logging.disable(logging.CRITICAL);o=OvlFile();o.load_hash_table();o.cfg['dds_use_gpu']=False;o.load(str(r/'guest-height-r104/FloatingPathsProbe/Main.ovl'),{'game':'Jurassic World Evolution 3'})
name='fp_bridgedeck_shared.pcustomisation_hsvoffsettexture';old_luts={'fp_bridgedeck_tiled.pcustomisation_hsvoffsettexture.tex','fp_bridgedeck_standard.pcustomisation_hsvoffsettexture.tex'};shutil.copy2(r/'source-r104/Main/fp_bridgedeck_tiled.pcustomisation_hsvoffsettexture.dds',src/(name+'.dds'));t=E.parse(r/'source-r104/Main/fp_bridgedeck_tiled.pcustomisation_hsvoffsettexture.tex');assert t.getroot().get('texel')=='fpbridge00000001';t.write(src/(name+'.tex'),encoding='unicode')
materials=sorted(n for n in o.loaders if n.endswith('.fgm'));assert len(materials)==13;ex=d/'original-materials';ex.mkdir(exist_ok=True)
for n in materials:
 o.loaders[n].extract(lambda n:str(ex/n));t=E.parse(ex/n);dep=t.find("./textures/textureinfo[@name='pCustomisation_HSVOffsetTexture']/dependency_name");assert dep.text in old_luts,(n,dep.text);dep.text=name+'.tex';t.write(src/n,encoding='unicode')
p=src/'Database.FloatingPathsProbeLuaDatabase.lua';p.write_text((r/'source-r104/Main'/p.name).read_text().replace('FP104:','FP105:'))
o.add_files([str(src/(name+'.tex')),*[str(src/n)for n in materials],str(p)],str(src));o.remove(sorted(old_luts))
def flushed_aux_size(self,suffix):
 h=self.aux_handles[suffix];h.flush();return os.fstat(h.fileno()).st_size
for loader in o.loaders.values():
 if loader.name.endswith('.texel'):loader.get_aux_size=types.MethodType(flushed_aux_size,loader)
o.save(str(pkg/'Main.ovl'),commands={'update_aux':True})
p=pkg/'Manifest.xml';p.write_text(p.read_text().replace('<Version>104</Version>','<Version>105</Version>'))
(pkg/'README.txt').write_text('FP105: shared stock colour response for all13 visible Bridge Path materials.\nOne private stock-derived lookup,one private shader family,one texel group.\nEach style retains its own base/normal/roughness/mask textures and colour controls. Widths,meshes,navigation and collision unchanged.\nUnused Standard-specific and tiled-specific lookups removed. Native DLL and shader ARC retain exact FP102 bytes;native log prefix remains FP102.\nDrag-and-drop FloatingPathsProbe folder;no installer or base-game file patches.\nCompare all styles and colour controls in game;visual verification pending.\n')
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest();old=json.loads((r/'guest-height-r104/release.json').read_text());game=Path('D:/SteamLibrary/steamapps/common/Jurassic World Evolution 3')
for name,h in old['base_files'].items():assert sha(game/name)==h,name
for name,h in old['files'].items():
 assert sha(game/'Win64/ovldata'/name)==h,name
 p=d/'previous-files'/name;p.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(game/'Win64/ovldata'/name,p);assert sha(p)==h,name
policy={'materials':materials,'shader_family':'FloatingPaths_BridgeDeck','shared_colour_lookup':'fp_bridgedeck_shared.pcustomisation_hsvoffsettexture.tex','lookup_data':'Exact working FP104 stock LUT mip0;32x4 RGBA16_FLOAT;resident single mip','texel_group':'fpbridge00000001','aux_groups':1,'retained_per_style':['base colour','normal and AO data','roughness','colour masks and texture value data'],'widths':['Small','Medium','Wide'],'rule':'All visible bridge materials use this shared lookup;no style-specific contrast calibration or separate texture group'}
(d/'material-policy.json').write_text(json.dumps(policy,indent=2));(r/'BRIDGE_MATERIAL_POLICY.md').write_text('# Bridge material policy\n\nAll13 visible bridge styles share FloatingPaths_BridgeDeck and one private stock-derived colour lookup. Style textures and user colour controls remain separate. Invisible paths have no visible material.\n\nKeep every private texture in fpbridge00000001,with one AUX file. Flush writes before recording AUX length. Verify contiguous,non-overlapping upload ranges and exact recorded/file byte sizes.\n\nA compiled archive round trip alone does not prove runtime texture binding. Preserve the single-group rule from FP86/FP104. Do not copy the old Standard-specific contrast curve into new styles.\n\nFP105 removes the old calibrated Standard lookup and the temporary tiled lookup;all13 material references point to fp_bridgedeck_shared.pcustomisation_hsvoffsettexture.tex. Native DLL,shader ARC,geometry,guest routing and save behaviour remain unchanged.\n')
report={'version':105,'status':'Prepared;not installed','purpose':'One shared stock lookup across all13 visible bridge styles;remove obsolete style-specific lookups','files':{str(p.relative_to(d)).replace('\\','/'):sha(p)for p in pkg.rglob('*')if p.is_file()},'base_files':old['base_files'],'runtime':'Pending:broad style and palette validation','native':'Exact FP102 DLL and ARC;native logs retain FP102 prefix','scope':'13 private lookup references;one shared LUT resource;remove2 obsolete LUT assets;build label only'};(d/'release.json').write_text(json.dumps(report,indent=2));print('FP105 prepared;all13 visible bridge materials share one lookup;exact FP104 recovery preserved.')
```


### reference/straight-deck/prepare_private_material_switch.py


```python
from pathlib import Path
import sys,logging,shutil,xml.etree.ElementTree as E,json
r=Path.cwd();src=r/'source-r100/Main';src.mkdir(parents=True,exist_ok=True)
for p in (r/'source-r99/Main').glob('*.lua'):shutil.copy2(p,src/p.name)
sys.path.insert(0,str(r.parent/'cobra-tools'));from generated.formats.ovl import OvlFile
logging.success=logging.info;logging.disable(logging.CRITICAL)
o=OvlFile();o.load_hash_table();o.load(str(r/'guest-height-r99/FloatingPathsProbe/Main.ovl'),{'game':'Jurassic World Evolution 3'})
rows=[]
for name,loader in o.loaders.items():
 if not name.endswith('.fgm'):continue
 loader.extract(lambda n:str(src/n));p=src/name;tree=E.parse(p);root=tree.getroot();assert root.get('shader_name')=='Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D'
 root.set('shader_name','FloatingPaths_BridgeDeck');tree.write(p,encoding='utf-8');rows.append(name)
assert len(rows)==13
(r/'packaging-research/shader-folder/private-material-switch.json').write_text(json.dumps({'status':'Source-only candidate;not installed','fgms':rows,'change':'Only shader_name in13 private FGM sources','dependency':'Verified material-family registry required before drawing;do not install yet'},indent=2));print('Prepared13 private material sources;game paths and installed assets unchanged.')
```


### reference/straight-deck/validate_native_colour_packing.py


```python
from pathlib import Path
import sys,ctypes as c,struct,json,colorsys,random,hashlib,math
r=Path(__file__).resolve().parent;sys.path.insert(0,str(r.parent/'binary-inspection-libs'))
import pefile,capstone
p=pefile.PE('D:/SteamLibrary/steamapps/common/Jurassic World Evolution 3/JWE3.exe',fast_load=True);base=p.OPTIONAL_HEADER.ImageBase;start=0x14150fe00
b=bytearray(p.get_data(start-base,0x23c));dis=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);dis.detail=True
instructions=list(dis.disasm(bytes(b),start));assert instructions[-1].mnemonic=='ret';assert not any(i.mnemonic=='call'for i in instructions)
for i in instructions:
    for op in i.operands:
        if op.type==capstone.x86.X86_OP_MEM and op.mem.base==capstone.x86.X86_REG_RIP:
            data=p.get_data(i.address+i.size+op.mem.disp-base,16);b.extend(bytes((-len(b))%16));at=len(b);b.extend(data)
            assert i.disp_offset+4==i.size;struct.pack_into('<i',b,i.address-start+i.disp_offset,at-(i.address-start+i.size))
k=c.WinDLL('kernel32',use_last_error=True);k.VirtualAlloc.argtypes=[c.c_void_p,c.c_size_t,c.c_uint32,c.c_uint32];k.VirtualAlloc.restype=c.c_void_p;k.VirtualProtect.argtypes=[c.c_void_p,c.c_size_t,c.c_uint32,c.POINTER(c.c_uint32)];k.VirtualFree.argtypes=[c.c_void_p,c.c_size_t,c.c_uint32]
mem=k.VirtualAlloc(None,len(b),0x3000,4);assert mem;c.memmove(mem,bytes(b),len(b));old=c.c_uint32();assert k.VirtualProtect(mem,len(b),0x20,c.byref(old))
F4=c.c_float*4;fn=c.WINFUNCTYPE(c.c_uint32,c.POINTER(c.c_float))(mem)
def run(rgb):
    storage=c.create_string_buffer(32);at=(c.addressof(storage)+15)&~15
    c.memmove(at,struct.pack('<4f',*rgb,1),16)
    return fn(c.cast(at,c.POINTER(c.c_float)))
def model(rgb):
    h,l,s=colorsys.rgb_to_hls(*rgb);v=max(rgb)
    return round(h*31)|(round(s*31)<<5)|(round(math.sqrt(v)*63)<<10)
random.seed(84);samples=[tuple(random.random()for _ in range(3))for _ in range(1000)]
for rgb in samples:
    actual=run(rgb);expected=model(rgb);assert actual==expected,(rgb,actual,expected)
rows=[];prior=json.loads((r/'colour-ui-research/fp83/native-conversion-reproduction.json').read_text(encoding='utf-8'))
grey=(80/255)**2.2;grey_q=(round(math.sqrt(grey)*63)/63)**2;normalisation=grey/grey_q
for x in prior['samples']:
    rgb=tuple((v/255)**2.2 for v in x['encoded_material_rgb']);packed=run(rgb);h=(packed&31)/31;s=((packed>>5)&31)/31;v=(((packed>>10)&63)/63)**2
    rows.append(dict(picker=x['picker'],packed=hex(packed),stock_decoded_hsv=[h,s,v],bridge_corrected_hsv=[h,s,v*normalisation],grey_anchor_normalisation=normalisation))
k.VirtualFree(mem,0,0x8000)
out=dict(status='PASS',native_function=hex(start),random_native_pack_matches=len(samples),grey_anchor_normalisation=normalisation,samples=rows,limits='Packing parity proven; native stock lookup contents and final lighting parity are not established. Brightness normalized to preserve user-confirmed grey.')
(r/'colour-ui-research/fp83/native-packing-reproduction.json').write_text(json.dumps(out,indent=2),encoding='utf-8');print(json.dumps(out,indent=2))
```


### reference/update/rebuild_effects_162.py


```python
from pathlib import Path
import hashlib, re, struct, sys, zlib
research=Path(r'YOUR_RESEARCH_ROOT/FloatingPathsResearch')
sys.path.insert(0,str(research/'colour-ui-research/shader-adaptation'))
from dxc_offline import assemble, validate, disassemble, remove_stats
stage=Path(__file__).parent
def read(path):
    return zlib.decompress(Path(path).read_bytes()[16:],-15)
stock=read('Win64/Effects/Effects_Final_Win64_SM60.arc')
private=read('Win64/ovldata/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc')
def u32(b,i):
    return struct.unpack_from('<I',b,i)[0]
def chunks(b):
    out={}
    for i in range(u32(b,28)):
        p=u32(b,32+4*i)
        out[b[p:p+4]]=b[p+8:p+8+u32(b,p+4)]
    return out
def shaders(data):
    out={}
    for match in re.finditer(b'ahsd3f',data):
        start=match.start()-2
        if data[start+64:start+68]!=b'DXBC':
            continue
        out[data[start+16:start+36]]=start
    return out
def dxbc(data,start):
    return data[start+64:start+64+u32(data,start+88)]
def checked(result):
    status,output,error=result
    assert status>=0,error
    return output
def fit(b,n):
    padding=n-len(b)
    assert padding>=0 and padding%4==0,(n,len(b))
    count=u32(b,28)
    head=bytearray(b[:32+4*count])
    head[4:20]=bytes(16)
    body=bytearray()
    for i in range(count):
        p=u32(b,32+4*i)
        tag=b[p:p+4]; payload=b[p+8:p+8+u32(b,p+4)]
        if tag==b'DXIL':
            payload+=bytes(padding)
        struct.pack_into('<I',head,32+4*i,len(head)+len(body))
        body+=tag+struct.pack('<I',len(payload))+payload
    out=head+body
    assert len(out)==n
    struct.pack_into('<I',out,24,n)
    return checked(validate(bytes(out),flags=1))
old_name=b'Metallic_Roughness_MaterialCustomisation_Opaque_Weather_Extrusion2D'
new_name=b'FloatingPaths_BridgeDeck'
old_shaders,new_shaders=shaders(private),shaders(stock)
effects=[]
replacements={}
for old_at,current_at,old_refs,current_refs in [(0x28ee8,0x26f41a8,21000,21400),(0x30af8,0x27105b8,20784,21184)]:
    effect=bytearray(stock[current_at:current_at+u32(stock,current_at+8)])
    assert effect[2:8]==b'xfxd3f'
    for i in range(3):
        old_key=private[old_at+old_refs+20*i:old_at+old_refs+20*i+20]
        current_key=bytes(effect[current_refs+20*i:current_refs+20*i+20])
        a,b=old_shaders[old_key],new_shaders[current_key]
        original,reference=dxbc(private,a),dxbc(stock,b)
        old_parts,new_parts=chunks(original),chunks(reference)
        updated=original
        if old_parts[b'PSV0']!=new_parts[b'PSV0']:
            ll=disassemble(original)
            for rid,(old,new) in enumerate(((111,113),(112,114),(120,122)),12):
                handles=[rf'(createHandle\(i32 57, i8 0, i32 {rid}, i32 ){old}(\b)',
                         rf'(createHandleFromBinding\(i32 217, %dx.types.ResBind \{{ i32 ){old}, i32 {old}(, i32 0, i8 0 \}}, i32 ){old}(\b)']
                ll, count=re.subn(handles[0],lambda m:m[1]+str(new)+m[2],ll)
                if not count:
                    ll,count=re.subn(handles[1],lambda m:m[1]+f'{new}, i32 {new}'+m[2]+str(new)+m[3],ll)
                assert count>=1,(rid,a)
                ll,count=re.subn(rf'(!\{{i32 {rid}, [^\n]+? undef, !"", i32 0, i32 ){old}(, i32 1,)',lambda m:m[1]+str(new)+m[2],ll)
                assert count==1,(rid,a)
            updated=fit(checked(remove_stats(checked(assemble(ll.encode())))),len(original))
        actual=chunks(updated)
        for k in (b'SFI0',b'ISG1',b'OSG1',b'PSV0'):
            assert actual[k]==new_parts[k],(k,a)
        rec=bytearray(private[a:a+u32(private,a+8)])
        assert rec[2:8]==b'ahsd3f'
        rec[64:64+len(updated)]=updated
        key=hashlib.sha1(b'WorkingBridges JWE3 1.6.2\0'+rec[36:]).digest()
        assert key not in stock
        rec[16:36]=key
        replacements[a]=bytes(rec)
        effect[current_refs+20*i:current_refs+20*i+20]=key
    for m in reversed(list(re.finditer(rb'[\x20-\x7e]{8,180}\0',effect))):
        if old_name not in m[0]:
            continue
        updated=m[0].replace(old_name,new_name)
        effect[m.start():m.end()]=updated.ljust(len(m[0]),bytes(1))
    assert old_name not in effect
    effects.append(effect)
name_map=private[private.rfind(b'snmd3f')-2:]
payload=b''.join([*map(replacements.get,sorted(replacements)),*effects,name_map])
assert len(replacements)==6 and len(effects)==2
c=zlib.compressobj(1,zlib.DEFLATED,-15)
compressed=c.compress(payload)+c.flush()
archive=struct.pack('<BB6sII',0,1,b'talfed',len(compressed),len(payload))+compressed
assert zlib.decompress(archive[16:],-15)==payload
(stage/'FloatingPathsBridgeEffects.arc').write_bytes(archive)
print('Validated six shader interfaces and rebuilt two current effect records',len(archive))
```
