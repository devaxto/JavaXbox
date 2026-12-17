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

$lock = Get-Content (Join-Path $root "config/oneclient-1.8.9-ornithe.json") -Raw | ConvertFrom-Json
$mixin = $lock.loaderLibraries | Where-Object { $_.coordinate -like "net.fabricmc:sponge-mixin:*" }
$mixinJar = Join-Path (Get-ConfigPath "GameDir") "libraries/$($mixin.path)"
if (!(Test-Path -LiteralPath $mixinJar) -or (Get-FileHash -LiteralPath $mixinJar -Algorithm SHA1).Hash -ne $mixin.sha1) {
    Ensure-Dir (Split-Path $mixinJar -Parent)
    Invoke-WebRequest -UseBasicParsing -Uri $mixin.url -OutFile $mixinJar -TimeoutSec 120
    if ((Get-FileHash -LiteralPath $mixinJar -Algorithm SHA1).Hash -ne $mixin.sha1) {
        throw "OneClient Mixin SHA-1 verification failed."
    }
}

$javaHome = Resolve-JavaHome
$javac = Join-Path $javaHome "bin\javac.exe"
$jar = Join-Path $javaHome "bin\jar.exe"
if (-not (Test-Path $javac)) { throw "javac.exe not found at $javac" }

Remove-Item -Recurse -Force $buildRoot -ErrorAction SilentlyContinue
Ensure-Dir $classesDir, $OutputDir
$sources = @(Get-ChildItem $src -Recurse -Filter "*.java" | ForEach-Object { $_.FullName })
$sources += Get-ProjectPath "controller_mod/core/src/main/java/banditvault/controllercore/ServerKeyboard.java"
& $javac --release 21 -proc:none -cp "$loaderJar;$mixinJar" -d $classesDir $sources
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
