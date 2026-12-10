param(
    [switch]$BuildImage,
    [string]$DockerContext,
    [string]$Image = 'brawlhalla-apk-build:arm64'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$dockerArguments = @()
if ($DockerContext) { $dockerArguments += @('--context', $DockerContext) }
if ($BuildImage) {
    & docker @dockerArguments build --platform linux/arm64 -t $Image -f (Join-Path $PSScriptRoot 'Dockerfile') $projectRoot
    if ($LASTEXITCODE -ne 0) { throw 'ARM64 build image failed.' }
}
& docker @dockerArguments run --rm --platform linux/arm64 --mount "type=bind,source=$projectRoot,target=/work" -w /work $Image bash tools/build-native.sh
if ($LASTEXITCODE -ne 0) { throw 'ARM64 runtime build failed.' }
