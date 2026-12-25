param(
    [string]$GameExe,
    [string]$Archive,
    [string]$Lua,
    [string]$Zig = 'zig'
)
$ErrorActionPreference = 'Stop'
if ($GameExe) { $game = (Resolve-Path -LiteralPath $GameExe).Path }
if ($Archive) { $archiveRoot = (Resolve-Path -LiteralPath $Archive).Path }
$q = Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Path $q -Force | Out-Null
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $q 'zig-global'
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $q 'zig-local'
$flags = @('-lbcrypt','-DFP_DINOSAUR_WATER_ROUTE_PROBE=1', '-DFP_DINO_REGION_DECK=1', '-DFP_DINO_JOINT_DECK=1', '-DFP_DINO_DECK_ANIMATION=1', '-Werror=format')

if ($Lua) {
    Push-Location $PSScriptRoot
    try {
        foreach ($test in 'test_bridge_camera','test_lifecycle_safety','test_environment_isolation','test_bridge_capacity','test_vehicle_reload') {
            & $Lua "src/Tests/$test.lua" out
            if ($LASTEXITCODE) { throw "$test failed" }
        }
    } finally { Pop-Location }
}
$nativeSources = @('Shared/resolver.c','Shared/patch_transaction.c')
Push-Location (Join-Path $PSScriptRoot 'src')
try {
    & $Zig cc -std=c11 -O2 @flags Tests/test_update.c @nativeSources -o ../out/test_update.exe
    if ($LASTEXITCODE) { throw 'preflight compile failed' }
    if ($GameExe) {
        & ../out/test_update.exe $game 1.6.4
        if ($LASTEXITCODE) { throw "Game preflight failed $LASTEXITCODE" }
    }
    if ($Archive) {
        foreach ($ver in '1.5.6','1.6.2','1.6.3','1.6.4') {
            $exe=Join-Path $archiveRoot "$ver/JWE3.exe"
            $expected=if ($ver -eq '1.5.6') {'reject'} else {$ver}
            & ../out/test_update.exe $exe $expected
            if ($LASTEXITCODE) { throw "preflight $ver failed $LASTEXITCODE" }
        }
    }
    foreach ($t in 'test_ranger_capacity','test_native_exit','test_dino_depth','test_region_deck','test_patch_transaction') {
        $sources = @()
        if ($t -eq 'test_dino_depth') {$sources = @('Shared/resolver.c','-lbcrypt')}
        if ($t -eq 'test_patch_transaction') {$sources = @('Shared/patch_transaction.c','-DWB_TEST_THREAD_START=1')}
        & $Zig cc -std=c11 -O2 -UNDEBUG "Tests/$t.c" @sources -o "../out/$t.exe"
        if ($LASTEXITCODE) { throw "$t compile failed" }
        & "../out/$t.exe"
        if ($LASTEXITCODE) { throw "$t failed" }
        Write-Output "$t passed"
    }
    & $Zig cc -std=c11 -O2 -UNDEBUG @flags Tests/test_crowd_turn.c @nativeSources -o ../out/test_crowd_turn.exe
    if ($LASTEXITCODE) { throw 'turn compile failed' }
    if ($Lua) { & ../out/test_crowd_turn.exe fixture } else { & ../out/test_crowd_turn.exe }
    if ($LASTEXITCODE) { throw 'turn test failed' }
    & $Zig cc -std=c11 -O2 -UNDEBUG @flags Tests/test_allocation.c @nativeSources -o ../out/test_allocation.exe
    if ($LASTEXITCODE) { throw 'allocator compile failed' }
    & ../out/test_allocation.exe
    if ($LASTEXITCODE) { throw "allocator test failed $LASTEXITCODE" }
    # Game workers can have 128 KiB total, shared with the engine and nested calls.
    & $Zig cc -std=c11 -O2 @flags -Wframe-larger-than=49152 -shared guest_height.c @nativeSources -o ../out/FloatingPathsGuestHeight.dll
    if ($LASTEXITCODE) { throw 'build failed' }
    (Get-FileHash ../out/FloatingPathsGuestHeight.dll).Hash
} finally {
    Pop-Location
}
