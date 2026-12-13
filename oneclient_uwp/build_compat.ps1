param(
    [Parameter(Mandatory = $true)][string]$OutputDir
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "../scripts/common.ps1")

$root = Resolve-RepoRoot
$src = Join-Path $PSScriptRoot "compat/src"
$resources = Join-Path $PSScriptRoot "compat/resources"
$buildRoot = Join-Path (Get-ConfigPath "BuildDir") "oneclient_uwp_compat"
$classesDir = Join-Path $buildRoot "classes"
$jarName = "banditvault-oneclient-uwp-1.0.0.jar"
$jarPath = Join-Path $buildRoot $jarName
$loaderVersion = "0.20.1"
$loaderJar = Join-Path (Get-ConfigPath "GameDir") "libraries\net\fabricmc\fabric-loader\$loaderVersion\fabric-loader-$loaderVersion.jar"
if (-not (Test-Path $loaderJar)) {
    throw "Fabric Loader $loaderVersion is required to compile the OneClient UWP compat mod."
}

$javaHome = Resolve-JavaHome
$javac = Join-Path $javaHome "bin\javac.exe"
$jar = Join-Path $javaHome "bin\jar.exe"
if (-not (Test-Path $javac)) { throw "javac.exe not found at $javac" }

Remove-Item -Recurse -Force $buildRoot -ErrorAction SilentlyContinue
Ensure-Dir $classesDir, $OutputDir
$sources = @(Get-ChildItem $src -Recurse -Filter "*.java" | ForEach-Object { $_.FullName })
& $javac --release 21 -cp $loaderJar -d $classesDir $sources
if ($LASTEXITCODE -ne 0) { throw "OneClient UWP compat mod compile failed." }

Copy-Item -Recurse (Join-Path $resources "*") $classesDir -Force
Push-Location $classesDir
try {
    & $jar cf $jarPath *
    if ($LASTEXITCODE -ne 0) { throw "OneClient UWP compat mod pack failed." }
} finally {
    Pop-Location
}

Copy-Item $jarPath (Join-Path $OutputDir $jarName) -Force
Write-Host "Packaged OneClient UWP compat mod: $jarName"
