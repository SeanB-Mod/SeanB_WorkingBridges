# Working Bridges 1.2.1

This patch updates automatic Ranger and Maintenance patrols. Parks without bridges use the original vehicle checks. Loading a park clears pending bridge requests and the HUD can resume a stalled visit check. The native DLL and dinosaur behaviour remain at 1.2.

Working Bridges adds elevated paths to Jurassic World Evolution 3. The path tool supports straight spans, rounded junctions, height adjustment with Alt and replacement of existing bridge styles. Guests, ranger vehicles and dinosaurs use separate movement and deck-support systems.

This repository contains the native helper, Lua scripts, manifest, tests and packaging tools. You can compile and test the DLL from this checkout. Packaging a playable mod also requires an existing Working Bridges asset pack. The game, prebuilt meshes, textures and material archives are excluded.

Each bridge section uses one span. The registry starts with 128 slots and grows to 256 and then 512. Replacement can reuse slots in a full park. The connected path survey allows up to 1,024 total connections, including ordinary paths. Some worker caches are sized for the maximum even in smaller parks. A 315-section park has been loaded successfully in game. Offline tests cover the full 512-section limit and the native worker stack.

Keep a separate copy of your park before testing. Saves above 128 sections require 1.2 or later. Restore the original save if you go back to 1.1.

## Build on Windows x64

Use PowerShell 7 and Zig 0.13.0 for Windows x86-64. Run these commands at the repository root. Put Zig on PATH or supply the absolute path to zig.exe with the -Zig option.

    .\build.ps1

For the Lua and native integration tests, add the path to a Lua 5.3 interpreter.

    .\build.ps1 -Lua 'D:\Tools\lua.exe'

The build runs the native regression tests, then writes out\FloatingPathsGuestHeight.dll. It does not change your game directory. To run the additional offline layout checks against a local copy of JWE3 1.6.4, use the following command with your own path.

    .\build.ps1 -GameExe 'D:\Games\Jurassic World Evolution 3\JWE3.exe'

For the full historical test, put private copies of JWE3.exe under four folders named 1.5.6, 1.6.2, 1.6.3 and 1.6.4 inside a local archive directory. Then run the following command.

    .\build.ps1 -Archive 'D:\LocalGameArchive'

The expected result is a safe rejection of 1.5.6 and successful checks of 144 hook sites on each of the three 1.6 builds. The tests use local file data without starting the game. The previous 1.1 release was checked live on 1.6.4, including guests crossing raised and submerged lagoon bridges and routes through aviaries. First Person View was also checked through both enclosure types.

## Package Lua changes and the DLL

Use Python 3.11 and a checkout of [Cobra Tools](https://github.com/OpenNaja/cobra-tools). These commands use the revision tested during development.

    git clone https://github.com/OpenNaja/cobra-tools.git ..\cobra-tools
    git -C ..\cobra-tools checkout 2dd9d1445608d6171c1ec1f2333cefb4d81a1317
    py -3.11 -m venv out\venv
    .\out\venv\Scripts\python.exe -m pip install "imageio>=2.26" "numpy>=1.26.4,<2" "pillow>=10.0.1" "bitarray~=2.9.2"
    .\out\venv\Scripts\python.exe package.py 'D:\Templates\SeanB_WorkingBridges' ..\cobra-tools

Use an unpacked copy of the released 1.1 mod as the template. The script needs Main.ovl, Init.ovl, V0A32DWSCA0BH_.aux, FloatingPathsBridgeEffects.arc and both English Localised folders. It checks the Lua script inventory, including the separate first-person camera module, repacks changed scripts, verifies the payloads and creates out\SeanB_WorkingBridges-1.2.1.zip. The input template stays untouched. The generated native profile registry is checked in, so no historical game files are required for a normal compile.

## Install and verify in game

1. Close the game and back up your mod folder and park save. Use a separate test save.
2. With ACSE installed, extract the packaged SeanB_WorkingBridges folder under Win64\ovldata in the game directory. Keep just one copy of the mod there.
3. At the main menu, inspect the latest startup block in FloatingPathsGuestHeight.log inside the mod folder. Check for the verified layout profile, 144 attached sites and four effects with two new material families.
4. Check bridge placement, replacement and removal, then reload the test park. Check guest turns, crossings through lagoons and aviaries, ranger round trips, dinosaur deck support and first-person camera crossings.

5. With ACSE and Working Bridges alone, open Environment before and after Paths. Check category names, thumbnails and controls, edit water and vegetation, then reload and repeat.
6. Test a long chain with ordinary paths on both ends. Check sections 129, 257 and 512 after save and reload. Try replacing a section at the limit, then remove one and build another.

If compatibility verification fails, avoid opening or saving parks that depend on bridges until a compatible build is available. The warning does not block saving.

## Source map

| Path | Responsibility |
| --- | --- |
| src/guest_height.c | Native entry point and shared translation unit |
| src/Shared | Startup, separately compiled executable resolver and patch transaction, common geometry, logging and span cache |
| src/Shared/Installation | Native layout validation, relay setup and cleanup |
| src/Guest | Guest navigation and support across deck junctions |
| src/Vehicle | Ranger route planning and vehicle support |
| src/Dinosaur | Roaming, navigation regions, deck contact and animation |
| src/Tests | Offline tests for layout compatibility, allocation and movement |
| lua/Init.ovl | Early initialization |
| lua/Main.ovl | Path tool, placement, persistence, junctions, navigation and first-person camera |
| Manifest.xml | Content pack identity and 1.2.1 version |

The compatibility layer verifies the executable layout with SHA-256 and uses the matching address profile. The installer checks the live bytes and all 144 patch ranges. A changed timestamp can pass if the checked layout still matches. A new layout requires review before activation. The guest source-classifier cleanup call is derived from the existing slope-classifier anchor and checked against its complete local instruction sequence for each supported profile.

The 1.2 installer opens worker handles before pausing any thread, prepares exact replacement bytes, pauses other threads during the patch transaction and defers installation when a thread is executing inside an affected range or its stack contains a possible return into one. A thread start notification during preparation can defer the attempt. A narrow race remains during the final write. Main-menu retries remain bounded.

The Lua lifecycle workaround is still needed for older game dispatchers that incorrectly attempt to yield on the main thread. Where Lua stack inspection is available, the temporary coroutine override is limited to that dispatcher and helpers defined inside it. With no stack inspection, the fallback covers main-thread callbacks during dispatch. The wrapper remains installed for the lifetime of the Lua state.

Run the standalone Lua regression test with a Lua 5.3 interpreter from the repository root.

    lua src/Tests/test_lifecycle_safety.lua
    lua src/Tests/test_bridge_camera.lua

## License

The original Working Bridges code and documentation are available under the [MIT License](LICENSE). This grant includes the original code in the version 1.0 release. Third-party game assets, trademarks and framework components remain subject to their respective owners' terms.

## Preparing compatibility updates

Use the offline discovery tool with a verified local baseline executable and the updated executable. It derives instruction windows from the local baseline, compares nearby and wider instruction context, and proposes data-table relocations. It writes a report for review without modifying the game or the registry.

    python tools/discover.py 1.6.4 'D:\Archive\1.6.4\JWE3.exe' 'D:\Games\Jurassic World Evolution 3\JWE3.exe' out\discovery.json

The report identifies unresolved references. Review candidate addresses, hook instruction boundaries, original bytes, called functions, native data references and structure layouts before constructing a new profile. The current runtime still requires a verified layout. Keep the previous profile and retest all supported versions.

The hook metadata in src/Shared/relay_allocation.h records the width, kind and relay offset for each shared site index. Profiles supply the resolved address, exact original bytes and surrounding guards. src/Shared/hook_installation.h builds the replacement bytes in memory, then submits them to src/Shared/patch_transaction.c for one guarded transaction.

### Native integration boundaries

The resolver and patch transaction have independent implementation files and public internal headers. The actor-specific guest, vehicle and dinosaur callback implementations retain their shared native ABI state and include order in src/guest_height.c. Common geometry and the per-worker span cache stay in Shared. The executable layout validation is called by both production startup and the offline test, so the two sets of checks cannot drift apart.

The camera has an independent FloatingPaths.Camera Lua module. The collision module supplies committed spans and rendered corner sectors; the camera module owns height selection, safe edge movement and stock camera hooks.

The superseded narrow navigation strip and legacy water-depth fallback were removed from the release source. Test-only detour planning helpers live in Tests/Fixtures. Existing diagnostics for startup, junctions, first-person movement and ranger path validation remain available. Historical implementations remain in the preceding Git commits.
