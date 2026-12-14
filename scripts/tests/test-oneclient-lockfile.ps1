$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "../common.ps1")

$root = Resolve-RepoRoot
$lock = Get-Content -LiteralPath (Get-ProjectPath "config/oneclient-1.8.9-ornithe.json") -Raw | ConvertFrom-Json
$catalog = @(Import-Csv -Path (Get-ProjectPath "config/versions.tsv") -Delimiter "`t")
$row = $catalog | Where-Object { $_.minecraftVersion -eq "1.8.9" -and $_.loader -eq "fabric" } | Select-Object -First 1

if ($lock.minecraftVersion -ne "1.8.9") { throw "Lockfile minecraftVersion is $($lock.minecraftVersion)." }
if ($lock.fabricLoaderVersion -ne "0.20.1") { throw "Lockfile Fabric Loader is $($lock.fabricLoaderVersion)." }
if ($lock.javaMajor -ne 25) { throw "Lockfile Java major is $($lock.javaMajor)." }
if ($lock.mainClass -ne "net.fabricmc.loader.impl.launch.knot.KnotClient") { throw "Unexpected OneClient main class." }
if ($lock.launchVersion -ne "fabric-loader-0.20.1-1.8.9-ornithe-gen2") { throw "Unexpected Ornithe launch version." }
if ($lock.bundledTinyRemapperVersion -ne "0.15.0") { throw "Unexpected TinyRemapper version." }
if ($lock.legacyLwjgl3.version -ne "1.2.11+1.8.9") { throw "Unexpected Legacy LWJGL3 version." }
if ($lock.legacyLwjgl3.nestedJars -notcontains "lwjgl-glfw-3.4.1.jar") { throw "Legacy LWJGL3 is missing LWJGL 3.4.1 GLFW." }
if (-not ($lock.loaderLibraries | Where-Object { $_.coordinate -eq "net.ornithemc:calamus-intermediary-gen2:1.8.9" })) {
    throw "Lockfile is missing Calamus Intermediary Gen 2."
}

$mods = @($lock.mods)
if ($mods.Count -lt 70) { throw "Expected the official OneClient pack, found $($mods.Count) mods." }
foreach ($id in @("pylon", "oneconfig", "polycompose", "polyplus")) {
    if (-not ($mods | Where-Object { $_.id -eq $id })) { throw "Official pack is missing $id." }
}
$pylon = $mods | Where-Object { $_.id -eq "pylon" } | Select-Object -First 1
$oneconfig = $mods | Where-Object { $_.id -eq "oneconfig" } | Select-Object -First 1
$polycompose = $mods | Where-Object { $_.id -eq "polycompose" } | Select-Object -First 1
$polyplus = $mods | Where-Object { $_.id -eq "polyplus" } | Select-Object -First 1
if ($pylon.version -ne "0.3.3") { throw "Pylon version is $($pylon.version)." }
if ($oneconfig.version -ne "1.11.2") { throw "OneConfig version is $($oneconfig.version)." }
if ($polycompose.version -ne "3.1.6") { throw "PolyCompose version is $($polycompose.version)." }
if ($polyplus.version -ne "2.6.8") { throw "PolyPlus version is $($polyplus.version)." }
if ($mods | Where-Object { $_.id -eq "moehreag-legacy-lwjgl3" -or $_.path -like "*legacy-lwjgl3*" }) {
    throw "Legacy LWJGL3 must not be a Fabric mod in the official pack."
}

if (-not $row) { throw "versions.tsv is missing OneClient 1.8.9 Fabric." }
if ($row.loaderVersion -ne "0.20.1") { throw "Catalog loader version is $($row.loaderVersion)." }
if ($row.javaRuntime -ne "java25") { throw "Catalog Java runtime is $($row.javaRuntime)." }
if ($row.supportLevel -eq "blocked") { throw "OneClient is still marked blocked in the catalog." }
if ($row.controllerProvider -ne "sdl") { throw "OneClient controller provider is $($row.controllerProvider)." }

$requiredSources = @(
    "MC.Xbox/launch/loaders/fabric.cpp",
    "MC.Xbox/launch/runtime_manager.cpp",
    "MC.Xbox/launch/minecraft_launch.cpp",
    "oneclient_uwp/bandit_sdl_video.c",
    "oneclient_uwp/build_sdl.ps1",
    "oneclient_uwp/build_compat.ps1",
    "oneclient_uwp/compat/src/banditvault/oneclient/OneClientUwp.java",
    ".github/workflows/oneclient-x64.yml"
)
foreach ($relative in $requiredSources) {
    $path = Join-Path $root $relative
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing $relative." }
    $text = Get-Content -LiteralPath $path -Raw
    if ($relative -eq "MC.Xbox/launch/loaders/fabric.cpp") {
        if ($text.Contains('oneclient-mods') -or !$text.Contains('-Dfabric.debug.disableModIds=crashpatch')) {
            throw "OneClient must ignore legacy staging and disable CrashPatch by Fabric ID."
        }
        foreach ($id in @("osl", "fabric-language-kotlin")) {
            $mod = $mods | Where-Object { $_.id -eq $id }
            if (!$mod -or !$text.Contains('L"' + (Split-Path $mod.path -Leaf) + '"')) {
                throw "OneClient must pass the locked $id JAR directly to Fabric."
            }
        }
    }
    if ($relative -eq "MC.Xbox/launch/runtime_manager.cpp" -and $text -notmatch "nativeVersion=5-oneclient-lwjgl2-shim") {
        throw "runtime_manager.cpp does not install the LWJGL2 UWP shim for OneClient."
    }
    if ($relative -eq "oneclient_uwp/bandit_sdl_video.c" -and $text -notmatch "glfwGetGamepadState") {
        throw "The SDL driver does not map Xbox controls."
    }
    if ($relative -eq "MC.Xbox/launch/minecraft_launch.cpp" -and $text -notmatch "org.lwjgl.sdl.libname") {
        throw "minecraft_launch.cpp does not force Bandit SDL3 for Pylon."
    }
}

Write-Host "OneClient 1.8.9 Ornithe lockfile and catalog checks passed ($($mods.Count) mods)."
