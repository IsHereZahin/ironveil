<#
.SYNOPSIS
Copies the "Quantum Modular Character Free Sample" soldier (Fab, by Quantum Assets) into Content/QuantumCharacter.

.DESCRIPTION
The hero's realistic body. It is Fab content, so it is not committed: add it to your Fab library, download it in the
Epic Games Launcher (Fab > the item > Download only, Unreal Engine format), then run this script once per clone. Only the
meshes, materials and textures are copied; the demo map and animations are not used. .gitignore keeps them out of git.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools\ImportQuantumCharacter.ps1
#>
param(
    # The item's Content folder: the launcher's download cache, or Content in any project it was added to.
    [string]$Source = "C:\ProgramData\Epic\EpicGamesLauncher\VaultCache\QuantumMfb9fb897041bV1\data\Content"
)

$ErrorActionPreference = "Stop"
$Project = Split-Path $PSScriptRoot -Parent
$SourceRoot = Join-Path $Source "QuantumCharacter"
$DestRoot = Join-Path $Project "Content\QuantumCharacter"

if (-not (Test-Path (Join-Path $SourceRoot "Mesh\SKM_QuantumCharacter.uasset"))) {
    throw "No Quantum character at '$SourceRoot' (expected Mesh\SKM_QuantumCharacter.uasset)."
}

$Bytes = 0
$Count = 0
foreach ($Folder in "Mesh", "Materials", "Textures") {
    $From = Join-Path $SourceRoot $Folder
    foreach ($File in Get-ChildItem -LiteralPath $From -Recurse -File) {
        $Target = Join-Path (Join-Path $DestRoot $Folder) $File.FullName.Substring($From.Length + 1)
        New-Item -ItemType Directory -Force -Path (Split-Path $Target -Parent) | Out-Null
        Copy-Item -LiteralPath $File.FullName -Destination $Target -Force
        $Bytes += $File.Length
        $Count++
    }
}
"Imported {0} files ({1:N0} MB) of the Quantum character." -f $Count, ($Bytes / 1MB)
