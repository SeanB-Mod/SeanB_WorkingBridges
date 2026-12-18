# Working Bridges 1.0

Working Bridges adds elevated paths to Jurassic World Evolution 3. The path tool supports straight spans, rounded junctions, height adjustment with Alt and replacement of existing bridge styles. Guests, ranger vehicles and dinosaurs use separate movement and deck-support systems.

This repository contains the native helper, Lua scripts, manifest, tests and packaging tools. You can compile and test the DLL from this checkout. Packaging a playable mod also requires an existing Working Bridges asset pack. The game, prebuilt meshes, textures and material archives are excluded.

## Custom shaders

The [Custom Shaders](Custom%20Shaders) folder provides documentation and implementation references for JWE3 modders who want to create their own shader effects. It covers adapting DXIL shader programs, building a separate ARC, configuring FGM materials and registering the new material family with the game engine.

- [Step-by-step shader guide](Custom%20Shaders/Working-Bridges-Custom-Shader-Guide.md) — a concise, general tutorial for modders.
- [AI implementation pack](Custom%20Shaders/Working-Bridges-Shader-Implementation-AI-Pack.zip) — original scripts, native integration code and archive structure documentation for technical reference.
- [Single-file AI context](Custom%20Shaders/Working-Bridges-Shader-Implementation-AI-Context.md) — the detailed guide and implementation references in one document for use with AI assistants such as Claude or GPT.

The implementation references require locally extracted game assets and development dependencies to run.

## Build on Windows x64

Use PowerShell 7 and Zig 0.13.0 for Windows x86-64. Run these commands at the repository root. Put Zig on PATH or supply the absolute path to zig.exe with the -Zig option.

    .\build.ps1

The build runs the native regression tests, then writes out\FloatingPathsGuestHeight.dll. It does not change your game directory. To run the additional offline layout checks against a local copy of JWE3 1.6.4, use the following command with your own path.

    .\build.ps1 -GameExe 'D:\Games\Jurassic World Evolution 3\JWE3.exe'

For the full historical test, put private copies of JWE3.exe under four folders named 1.5.6, 1.6.2, 1.6.3 and 1.6.4 inside a local archive directory. Then run the following command.

    .\build.ps1 -Archive 'D:\LocalGameArchive'

The expected result is a safe rejection of 1.5.6 and successful checks of 143 hook sites on each of the three 1.6 builds. The tests use local file data without starting the game. Live play was checked on 1.6.4 with the resolver test build.

## Package Lua changes and the DLL

Use Python 3.11 and a checkout of [Cobra Tools](https://github.com/OpenNaja/cobra-tools). These commands use the revision tested during development.

    git clone https://github.com/OpenNaja/cobra-tools.git ..\cobra-tools
    git -C ..\cobra-tools checkout 2dd9d1445608d6171c1ec1f2333cefb4d81a1317
    py -3.11 -m venv out\venv
    .\out\venv\Scripts\python.exe -m pip install "imageio>=2.26" "numpy>=1.26.4,<2" "pillow>=10.0.1" "bitarray~=2.9.2"
    .\out\venv\Scripts\python.exe package.py 'D:\Templates\SeanB_WorkingBridges' ..\cobra-tools

Use an unpacked copy of the matching 1.0 mod as the template. The script needs Main.ovl, Init.ovl, V0A32DWSCA0BH_.aux, FloatingPathsBridgeEffects.arc and both English Localised folders. It checks all 12 Lua scripts, repacks changed scripts, verifies the payloads and creates out\SeanB_WorkingBridges-1.0.zip. The input template stays untouched. The generated native profile registry is checked in, so no historical game files are required for a normal compile.

## Test in game

1. Close the game and back up your mod folder and park save. Use a separate test save.
2. With ACSE installed, extract the packaged SeanB_WorkingBridges folder under Win64\ovldata in the game directory. Keep just one copy of the mod there.
3. At the main menu, inspect the latest startup block in FloatingPathsGuestHeight.log inside the mod folder. Check for 357 code references, 38 data references, 143 attached sites and four effects with two new material families.
4. Check bridge placement, replacement and removal, then reload the test park. Check guest turns, ranger round trips and dinosaur deck support.

If compatibility verification fails, avoid opening or saving parks that depend on bridges until a compatible build is available. The warning does not block saving.

## Source map

| Path | Responsibility |
| --- | --- |
| src/guest_height.c | Native entry point and shared translation unit |
| src/Shared | Startup, executable verification, span cache, material loading and hook installation |
| src/Guest | Guest navigation and support across deck junctions |
| src/Vehicle | Ranger route planning and vehicle support |
| src/Dinosaur | Roaming, navigation regions, deck contact and animation |
| src/Tests | Offline tests for layout compatibility, allocation and movement |
| lua/Init.ovl | Early initialization |
| lua/Main.ovl | Path tool, placement, persistence, junctions and navigation |
| Manifest.xml | Content pack identity and 1.0 version |

The resolver checks three engine sections and searches for unique instruction sequences. A changed timestamp can pass if the checked layout still matches. A new engine layout needs review before activation. Keep the checks in place when updating profiles.

## License

The original Working Bridges code and documentation are available under the [MIT License](LICENSE). This grant includes the original code in the version 1.0 release. Third-party game assets, trademarks and framework components remain subject to their respective owners' terms.
