# Builds the Windows x64 release of ccminer, one binary per CUDA toolkit.
#
#   .\build-win.ps1                    -> CUDA 12.8 and 11.8, one after the other
#   .\build-win.ps1 -Cuda 11.8         -> one variant
#   .\build-win.ps1 -Cuda 11.6 -Clean  -> full rebuild
#
# Output: Release\x64-cuda<version>\ccminer.exe
#
# Needs Visual Studio with the v142 toolset and the CUDA toolkit of every version to
# build. The build customization files are taken from the toolkit folder
# (extras\visual_studio_integration\MSBuildExtensions), nothing has to be copied
# into the Visual Studio folder.

param(
    [string[]]$Cuda = @("12.8", "11.8"),
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

# 'pwsh -File build-win.ps1 -Cuda 12.8,11.8' hands the list over as one string
$Cuda = @($Cuda | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })

$VsWhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $VsWhere)) { throw "vswhere.exe not found - is Visual Studio installed?" }

$VsPath = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.ComponentGroup.VC.Tools.142.x86.x64 -property installationPath | Select-Object -First 1
if (-not $VsPath) { throw "No Visual Studio with the v142 toolset found (component Microsoft.VisualStudio.ComponentGroup.VC.Tools.142.x86.x64)" }

$MsBuild = Join-Path $VsPath "MSBuild\Current\Bin\amd64\MSBuild.exe"
if (-not (Test-Path $MsBuild)) { throw "MSBuild not found at $MsBuild" }

$Solution = Join-Path $PSScriptRoot "ccminer.sln"
$Failed   = @()

foreach ($Version in $Cuda) {
    $EnvName    = "CUDA_PATH_V$($Version -replace '\.','_')"
    $ToolkitDir = [Environment]::GetEnvironmentVariable($EnvName, "Machine")
    if (-not $ToolkitDir) { $ToolkitDir = [Environment]::GetEnvironmentVariable($EnvName, "Process") }
    if (-not $ToolkitDir -or -not (Test-Path (Join-Path $ToolkitDir "bin\nvcc.exe"))) {
        Write-Warning "CUDA ${Version}: toolkit not found ($EnvName is not set or has no nvcc.exe) - skipped"
        $Failed += $Version
        continue
    }

    # the build customization reads the toolkit location from these
    Set-Item -Path "env:$EnvName" -Value $ToolkitDir
    $env:CUDA_PATH = $ToolkitDir

    $Target = if ($Clean) { "Rebuild" } else { "Build" }
    $Log    = Join-Path $PSScriptRoot "Release\build-cuda$Version.log"
    $null   = New-Item -ItemType Directory -Force -Path (Split-Path $Log)

    Write-Host "== CUDA $Version ($ToolkitDir)"
    & $MsBuild $Solution "/t:$Target" /p:Configuration=Release /p:Platform=x64 "/p:CudaVersion=$Version" /m /nologo /v:minimal "/flp:logfile=$Log;verbosity=normal"

    $Exe = Join-Path $PSScriptRoot "Release\x64-cuda$Version\ccminer.exe"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $Exe)) {
        Write-Warning "CUDA ${Version}: build failed (exit code $LASTEXITCODE), see $Log"
        $Failed += $Version
    } else {
        Write-Host "== CUDA ${Version}: $Exe"
    }
}

if ($Failed.Count) { Write-Warning "Failed: $($Failed -join ', ')"; exit 1 }
