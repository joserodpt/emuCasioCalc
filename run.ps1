# Rebuilds emucasiocalc if the sources changed, then runs it (Windows; run.sh
# does the same on Linux and macOS).
#   .\run.ps1 [emucasiocalc options] [addin.g3a]
# Without an add-in the window opens empty (File > Open loads one).
# e.g. .\run.ps1 --scale 3 build\gint-hello\GintHello.g3a
# SDL3 has to be found by CMake: with its development package unpacked, set
# $env:CMAKE_PREFIX_PATH to that folder before the first run (see README.md).

# CMake's warnings on stderr aren't errors: its exit code tells.
$ErrorActionPreference = "Continue"
$root = $PSScriptRoot
$build = Join-Path $root "build"
$config = "RelWithDebInfo" # for generators with several, such as Visual Studio's
$cache = Join-Path $build "CMakeCache.txt"

if (-not (Test-Path -LiteralPath $cache)) {
    $out = & cmake -S $root -B $build 2>&1
    if ($LASTEXITCODE -ne 0) {
        $out | ForEach-Object { [Console]::Error.WriteLine("$_") }
        # configure again next time
        Remove-Item -LiteralPath $cache -ErrorAction SilentlyContinue
        exit 1
    }
}
# Incremental: only recompiles what changed. Quiet unless something fails.
$out = & cmake --build $build --config $config --target emucasiocalc emucasiocalcw --parallel 2>&1
if ($LASTEXITCODE -ne 0) {
    $out | ForEach-Object { [Console]::Error.WriteLine("$_") }
    exit 1
}

$exe = Join-Path $build "$config\emucasiocalc.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    $exe = Join-Path $build "emucasiocalc.exe"
}
# PowerShell reads an unquoted EXE,EXIT as a list: put it back together.
$arguments = @(foreach ($a in $args) { if ($a -is [array]) { $a -join "," } else { "$a" } })
& $exe @arguments
exit $LASTEXITCODE
