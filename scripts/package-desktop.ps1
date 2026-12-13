param(
    [string]$QtRoot,
    [string]$Generator = 'Visual Studio 16 2019'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$distribution = Join-Path $root 'build/distribution'
New-Item -ItemType Directory -Force -Path $distribution | Out-Null
$distribution = (Resolve-Path -LiteralPath $distribution).Path
$stage = Join-Path $distribution ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null

try {
    $folder = Join-Path $stage 'FootController'
    & (Join-Path $PSScriptRoot 'build-desktop.ps1') -QtRoot $QtRoot -Generator $Generator -OutputDirectory $folder
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $required = @('foot-controller.exe', 'foot-device-listener.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll',
                  'platforms/qwindows.dll', 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')
    foreach ($file in $required) {
        if (-not (Test-Path -LiteralPath (Join-Path $folder $file) -PathType Leaf)) {
            throw "Missing portable runtime file: $file"
        }
    }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archiveName = 'FootController-Windows-x64.zip'
    $temporaryArchive = Join-Path $stage $archiveName
    [System.IO.Compression.ZipFile]::CreateFromDirectory($folder, $temporaryArchive, 'Optimal', $true)

    $archive = Join-Path $distribution $archiveName
    Move-Item -LiteralPath $temporaryArchive -Destination $archive -Force
    $exe = Join-Path $distribution 'foot-controller.exe'
    Copy-Item -LiteralPath (Join-Path $folder 'foot-controller.exe') -Destination $exe -Force
    $listener = Join-Path $distribution 'foot-device-listener.exe'
    Copy-Item -LiteralPath (Join-Path $folder 'foot-device-listener.exe') -Destination $listener -Force
    Write-Output $archive
    Write-Output $exe
    Write-Output $listener
} finally {
    $stagePath = (Resolve-Path -LiteralPath $stage).Path
    $distributionPrefix = $distribution + [IO.Path]::DirectorySeparatorChar
    if ($stagePath.StartsWith($distributionPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $stagePath -Recurse -Force
    }
}
