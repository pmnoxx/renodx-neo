param(
  [Parameter(Mandatory)]
  [string]$ReleaseDirectory
)

$ErrorActionPreference = 'Stop'

$addons = @(Get-ChildItem -LiteralPath $ReleaseDirectory -File |
  Where-Object { $_.Extension -in '.addon32', '.addon64' } |
  Sort-Object Name)
if ($addons.Count -eq 0) { throw 'No snapshot add-ons were staged.' }

$releaseJson = gh api "repos/$env:GITHUB_REPOSITORY/releases/tags/snapshot"
if ($LASTEXITCODE -ne 0) { throw 'Could not read the snapshot release.' }
$release = $releaseJson | ConvertFrom-Json

$versions = [ordered]@{}
foreach ($addon in $addons) {
  $sha256 = (Get-FileHash -LiteralPath $addon.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
  $asset = $release.assets | Where-Object { $_.name -eq $addon.Name -and $_.state -eq 'uploaded' }
  if ($asset.digest -ne "sha256:$sha256") {
    throw "The snapshot does not contain the signed $($addon.Name) from this build."
  }

  $fileVersion = $addon.VersionInfo.FileVersion
  if (-not $fileVersion) { throw "Missing Windows file version in $($addon.Name)." }

  $game = $addon.BaseName -replace '^renodx-', ''
  $versionPath = Join-Path $PSScriptRoot "../src/games/$game/version.txt"
  $version = $fileVersion
  if (Test-Path -LiteralPath $versionPath -PathType Leaf) {
    $version = (Get-Content -LiteralPath $versionPath -Raw).Trim()
    if (-not $version) { throw "Empty version file for $game." }
  }
  $versions[$addon.Name] = [ordered]@{
    version = $version
    file_version = $fileVersion
    sha256 = $sha256
  }
}

$manifestPath = Join-Path $env:RUNNER_TEMP 'snapshot-versions.json'
$versions | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath $manifestPath -Encoding utf8
$uploads = @($manifestPath)

$azurVersion = $versions['renodx-azur-promilia.addon64']
if ($azurVersion) {
  $azurPath = Join-Path $env:RUNNER_TEMP 'renodx-azur-promilia-version.txt'
  Set-Content -LiteralPath $azurPath -Value $azurVersion.version -Encoding utf8
  $uploads += $azurPath
}

gh release upload snapshot @uploads --repo $env:GITHUB_REPOSITORY --clobber
if ($LASTEXITCODE -ne 0) { throw 'Could not publish the snapshot versions.' }
