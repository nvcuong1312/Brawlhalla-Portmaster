param([string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$kitRoot = Join-Path $projectRoot 'brawlhalla'
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $projectRoot 'build/portmaster/brawlhalla' }
$outputRoot = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $outputRoot) { throw "Output already exists: $outputRoot. Choose a new -OutputDirectory." }
$paths = @(
    'Brawlhalla.sh', 'brawlhalla/README.md', 'brawlhalla/brawlhalla_host64',
    'brawlhalla/setup/setup-apk.py', 'brawlhalla/setup/run-client.sh',
    'brawlhalla/runtime/README.md', 'brawlhalla/data/obb/.gitkeep'
)
$paths += Get-ChildItem -LiteralPath (Join-Path $kitRoot 'brawlhalla/licenses') -File |
    Where-Object { $_.Extension -in '.txt', '.md' } |
    ForEach-Object { 'brawlhalla/licenses/' + $_.Name }
foreach ($relative in $paths) {
    $item = Get-Item -LiteralPath (Join-Path $kitRoot $relative)
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a regular kit file: $relative"
    }
}
$binary = [IO.File]::ReadAllBytes((Join-Path $kitRoot 'brawlhalla/brawlhalla_host64'))
if ($binary.Length -lt 20 -or $binary[0] -ne 127 -or $binary[1] -ne 69 -or $binary[2] -ne 76 -or $binary[3] -ne 70 -or $binary[4] -ne 2 -or $binary[5] -ne 1 -or $binary[18] -ne 183 -or $binary[19] -ne 0) {
    throw 'Build the ARM64 host using tools/build.ps1 first.'
}
foreach ($relative in $paths) {
    $target = Join-Path $outputRoot $relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $kitRoot $relative) -Destination $target
}
Write-Output "Prepared experimental unpacked kit: $outputRoot. No APK, OBB, player data or ZIP included."
