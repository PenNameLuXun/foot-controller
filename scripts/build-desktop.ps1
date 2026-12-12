param(
    [string]$QtRoot,
    [string]$Generator = 'Visual Studio 16 2019',
    [string]$OutputDirectory,
    [switch]$ExeOnly
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $QtRoot) {
    $QtRoot = Join-Path $root '.tools/Qt/6.5.3/msvc2019_64'
}
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$build = Join-Path $root 'build/desktop'
$package = if ($OutputDirectory) { $OutputDirectory } else { Join-Path $build 'app' }

cmake -S (Join-Path $root 'desktop') -B $build -G $Generator -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build $build --config Release
if ($LASTEXITCODE) { exit $LASTEXITCODE }

if ($ExeOnly) {
    Write-Output (Join-Path $build 'Release/foot-controller.exe')
    return
}
cmake --install $build --config Release --prefix $package
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$app = Join-Path $package 'foot-controller.exe'
& (Join-Path $QtRoot 'bin/windeployqt.exe') --release --no-translations --no-opengl-sw --no-compiler-runtime $app
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Write-Output $app
