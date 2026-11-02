<#
.SYNOPSIS
Copies the parts of Epic's Game Animation Sample that the hero's motion matching uses into Content/.

.DESCRIPTION
The hero's locomotion runs on the Game Animation Sample's animation blueprint, motion-matching databases and UEFN
mannequin animations. Those are Fab content, so they are not committed: get the sample from Fab (Epic Games Launcher,
Unreal Engine > Samples > Game Animation Sample > Create Project, engine 5.8, in this project's Local folder, which git
ignores), then run this script once per clone.

The packages copied are listed in GameAnimationSampleFiles.txt (the hard dependencies of the animation blueprint, the
UEFN mannequin mesh, the UEFN-to-UE5-mannequin retargeter and the pawn interface). They keep their sample paths under
/Game, which none of Ironveil's own folders use, and .gitignore keeps them out of git.

The sample's prebuilt derived data (DerivedDataCache/Compressed.ddp) is copied too, so the editor reads the compressed
animations and search indices instead of rebuilding them into the local cache on the system drive.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools\ImportGameAnimationSample.ps1
#>
param(
    # The sample project; by default the one in this project's Local folder.
    [string]$Sample = (Join-Path (Split-Path $PSScriptRoot -Parent) "Local\GameAnimationSample"),
    [switch]$SkipDerivedData
)

$ErrorActionPreference = "Stop"
$Project = Split-Path $PSScriptRoot -Parent
$ListFile = Join-Path $PSScriptRoot "GameAnimationSampleFiles.txt"

# Only these sample folders may be written; anything else in the list would overwrite Ironveil's own content.
$AllowedRoots = @(
    "/Game/Audio/",
    "/Game/Blueprints/",
    "/Game/Misc/",
    "/Game/Characters/UEFN_Mannequin/",
    "/Game/Characters/UE5_Mannequins/"
)

$SampleProject = Join-Path $Sample "GameAnimationSample.uproject"
if (-not (Test-Path $SampleProject)) {
    throw "No Game Animation Sample at '$Sample' (expected GameAnimationSample.uproject there)."
}
$Association = (Get-Content $SampleProject -Raw | ConvertFrom-Json).EngineAssociation
if ($Association -ne "5.8") {
    throw "The sample at '$Sample' is for engine $Association; Ironveil needs the 5.8 version."
}

$Packages = Get-Content $ListFile | Where-Object { $_.Trim() -ne "" }
$Copied = 0
$Bytes = 0
foreach ($Package in $Packages) {
    if (-not ($AllowedRoots | Where-Object { $Package.StartsWith($_) })) {
        throw "Refusing to import '$Package': it is outside the sample folders this script may write."
    }
    $Relative = $Package.Substring("/Game/".Length).Replace("/", "\")
    $SourceDir = Join-Path $Sample ("Content\" + (Split-Path $Relative -Parent))
    $DestDir = Join-Path $Project ("Content\" + (Split-Path $Relative -Parent))
    $ShortName = Split-Path $Relative -Leaf

    # A package is its .uasset or .umap plus any side files (.uexp, .ubulk, .m.ubulk, .uptnl).
    $Files = @(Get-ChildItem -LiteralPath $SourceDir -Filter "$ShortName.*" -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Name.Substring(0, $_.Name.IndexOf(".")) -eq $ShortName })
    if (-not ($Files | Where-Object { $_.Extension -in ".uasset", ".umap" })) {
        throw "The sample is missing $Package (looked in $SourceDir)."
    }
    New-Item -ItemType Directory -Force -Path $DestDir | Out-Null
    foreach ($File in $Files) {
        Copy-Item -LiteralPath $File.FullName -Destination (Join-Path $DestDir $File.Name) -Force
        $Bytes += $File.Length
    }
    $Copied++
}
"Imported {0} packages ({1:N0} MB) from the Game Animation Sample." -f $Copied, ($Bytes / 1MB)

if (-not $SkipDerivedData) {
    $SourcePak = Join-Path $Sample "DerivedDataCache\Compressed.ddp"
    $DestPak = Join-Path $Project "DerivedDataCache\Compressed.ddp"
    if (Test-Path $SourcePak) {
        if ((Test-Path $DestPak) -and ((Get-Item $DestPak).Length -eq (Get-Item $SourcePak).Length)) {
            "Derived data pak already in place."
        } else {
            New-Item -ItemType Directory -Force -Path (Split-Path $DestPak -Parent) | Out-Null
            Copy-Item -LiteralPath $SourcePak -Destination $DestPak -Force
            "Copied the sample's derived data pak ({0:N0} MB)." -f ((Get-Item $DestPak).Length / 1MB)
        }
    }
}
