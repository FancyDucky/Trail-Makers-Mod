param([ValidateSet('install','uninstall','restore')][string]$Action, [string]$Game, [string]$Documents = [Environment]::GetFolderPath('MyDocuments'), [string]$Pick, [switch]$Yes)
$ErrorActionPreference = 'Stop'
$mod = Join-Path (Split-Path $PSScriptRoot) 'version.dll'
if (Get-Process Trailmakers -ErrorAction SilentlyContinue) { Write-Host 'Close Trailmakers first, then run this again.'; exit 1 }
if ($Action -ne 'restore') {
  if (-not $Game) {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    $libs = @($steam) + @(Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+?)"' -ErrorAction SilentlyContinue | ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\','\' })
    $Game = $libs | Where-Object { $_ } | ForEach-Object { Join-Path $_ 'steamapps\common\Trailmakers' } | Where-Object { Test-Path "$_\GameAssembly.dll" } | Select-Object -First 1
  }
  if (-not $Game -or -not (Test-Path "$Game\GameAssembly.dll")) { Write-Host 'Could not find the Trailmakers folder.'; exit 1 }
  $target = Join-Path $Game 'version.dll'
  $isOurs = (Test-Path $target) -and ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($target)).Contains('ShareMod 1.'))
  if ((Test-Path $target) -and -not $isOurs) { Write-Host "Another mod's version.dll is already in $Game. Nothing was changed."; exit 1 }
  if ($Action -eq 'install') {
    $ui = Join-Path $Documents 'TrailMakersShareMod\ui'
    New-Item -ItemType Directory $ui -Force | Out-Null; Copy-Item (Join-Path (Split-Path $PSScriptRoot) 'ui\*') $ui -Force
    Copy-Item $mod $target -Force; Write-Host "Installed to $Game"
  }
  elseif ($isOurs) { Remove-Item $target; Write-Host 'Uninstalled. Your saves and backups were not touched.' }
  else { Write-Host 'The mod is not installed.' }
  exit 0
}
$root = Join-Path $Documents 'TrailMakersShareMod\backups'
$list = @(Get-ChildItem $root -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^20\d\d-' } | Sort-Object Name -Descending | Select-Object -First 20)
if (-not $list) { Write-Host "No backups in $root"; exit 1 }
for ($i = 0; $i -lt $list.Count; $i++) { Write-Host ('{0,3}. {1}' -f ($i + 1), $list[$i].Name) }
if (-not $Pick) { $Pick = Read-Host 'Number of the backup to restore (Enter to cancel)' }
if ($Pick -notmatch '^\d+$' -or [int]$Pick -lt 1 -or [int]$Pick -gt $list.Count) { Write-Host 'Cancelled.'; exit 0 }
$src = Join-Path $list[[int]$Pick - 1].FullName 'TrailMakers\SaveGames'
$dst = Join-Path $Documents 'TrailMakers\SaveGames'
if (-not $Yes -and (Read-Host "Replace your current save games with this backup? Type yes") -ne 'yes') { Write-Host 'Cancelled.'; exit 0 }
$safety = Join-Path $root ('before-restore_' + (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'))
if (Test-Path $dst) { New-Item -ItemType Directory $safety | Out-Null; Copy-Item $dst $safety -Recurse }
New-Item -ItemType Directory $dst -Force | Out-Null
Copy-Item "$src\*" $dst -Recurse -Force
Write-Host "Restored. What you had before is in $safety"
Write-Host 'If Steam reports a cloud conflict on next launch, choose the LOCAL files.'
