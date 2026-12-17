param(
    [Parameter(Mandatory = $true)][string]$DependencyDir,
    [Parameter(Mandatory = $true)][string]$JavaHome
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "../common.ps1")

$lock = Get-Content -LiteralPath (Get-ProjectPath "config/oneclient-1.8.9-ornithe.json") -Raw | ConvertFrom-Json
$DependencyDir = (Resolve-Path -LiteralPath $DependencyDir).Path
$suffix = if ($env:OS -eq "Windows_NT") { ".exe" } else { "" }
$java = Join-Path $JavaHome "bin/java$suffix"
$testDir = Join-Path ([System.IO.Path]::GetTempPath()) "bandit-oneclient-$([Guid]::NewGuid().ToString('N'))"
Ensure-Dir $testDir
try {
    # Check the direct Fabric requirements of the downloaded Xbox subset.
    $available = @("minecraft", "java", "fabricloader", "osl-core", "osl-config", "osl-entrypoints") + @($lock.xboxMods)
    foreach ($id in $lock.xboxMods) {
        $mod = $lock.mods | Where-Object { $_.id -eq $id }
        $zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $DependencyDir $mod.path))
        try {
            $reader = [IO.StreamReader]::new($zip.GetEntry("fabric.mod.json").Open())
            try { $metadata = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
            if ($metadata.id -ne $id) { throw "Unexpected Fabric ID for $id." }
            foreach ($required in $metadata.depends.PSObject.Properties.Name) {
                if ($required -notin $available) { throw "$id requires missing Xbox mod $required." }
            }
        } finally { $zip.Dispose() }
    }

    $classPath = @()
    foreach ($artifact in $lock.loaderLibraries) {
        $path = Join-Path $DependencyDir "libraries/$($artifact.path)"
        if ($artifact.coordinate -like "net.fabricmc:fabric-loader:*") {
            $patchedLoader = Join-Path $testDir (Split-Path $path -Leaf)
            Copy-Item -LiteralPath $path -Destination $patchedLoader
            & (Get-ProjectPath "scripts/patch-fabric.ps1") -LoaderVersion $lock.fabricLoaderVersion -LoaderPath $patchedLoader -JavaHome $JavaHome
            $path = $patchedLoader
        }
        $classPath += $path
    }

    # Keep LWJGL off the parent class path so it cannot hide a missing Knot registration.
    $javac = Join-Path $JavaHome "bin/javac$suffix"
    $knotCp = (@($testDir) + $classPath) -join [System.IO.Path]::PathSeparator
    $bootstrap = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/LwjglBootstrap.java"
    $clientInit = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/OneClientUwp.java"
    & $javac -cp $knotCp -d $testDir $bootstrap $clientInit (Join-Path $PSScriptRoot "OneClientKnotTest.java")
    if ($LASTEXITCODE -ne 0) { throw "OneClient Knot test compilation failed." }
    & $java -cp $knotCp net.fabricmc.loader.impl.launch.knot.OneClientKnotTest (Join-Path $DependencyDir "libraries/oneclient/lwjgl2")
    if ($LASTEXITCODE -ne 0) { throw "OneClient LWJGL2 Knot test failed." }

    foreach ($artifact in $lock.gameLibraries) {
        if ($artifact.coordinate -like "org.lwjgl.lwjgl:*" -and $artifact.path) {
            $classPath += Join-Path $DependencyDir "libraries/$($artifact.path)"
        }
    }

    $client = Join-Path $DependencyDir "versions/1.8.9/client.jar"
    $remapped = Join-Path $testDir "remapped.tmp"
    $javaClassPath = $classPath -join [System.IO.Path]::PathSeparator
    & $java -cp $javaClassPath (Join-Path $PSScriptRoot "OneClientRemapTest.java") $client
    if ($LASTEXITCODE -ne 0) { throw "OneClient Java 25 ZipFS test failed." }

    & $java -cp $javaClassPath (Get-ProjectPath "scripts/RemapFabricClient.java") $client $remapped "net/minecraft/unmapped/C_"
    if ($LASTEXITCODE -ne 0) { throw "OneClient Calamus/TinyRemapper test failed." }
    $skin = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/SkinPixels.java"
    & $javac -proc:none -d $testDir $skin (Join-Path $PSScriptRoot "OneClientSkinTest.java")
    if ($LASTEXITCODE -ne 0) { throw "OneClient skin test compilation failed." }
    # Keep the UWP test separate from the desktop reference, which needs Graphics2D.
    $initLog = & $java "-Xlog:class+init=info" "-Djava.awt.headless=false" -cp $testDir OneClientSkinTest
    if ($LASTEXITCODE -ne 0) { throw "OneClient pixel conversion failed." }
    if ($initLog -match 'Initializing .*Win32GraphicsEnvironment|Initializing .*GraphicsEnvironment\$LocalGE') {
        throw "OneClient skin conversion initialized desktop display devices."
    }
    & $java "-Djava.awt.headless=true" -cp $testDir OneClientSkinTest $remapped
    if ($LASTEXITCODE -ne 0) { throw "OneClient skin comparison failed." }

    $panel = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/ModPanel.java"
    $hardware = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/HardwareInfo.java"
    $modeSource = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/RenderMode.java"
    & $javac -proc:none -d $testDir $panel $hardware $modeSource (Join-Path $PSScriptRoot "OneClientPanelTest.java")
    if ($LASTEXITCODE -ne 0) { throw "OneClient panel test compilation failed." }
    & $java -cp $testDir banditvault.oneclient.OneClientPanelTest
    if ($LASTEXITCODE -ne 0) { throw "OneClient panel test failed." }

    $soundMixin = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/mixin/SoundSourcesMixin.java"
    $layerMixin = Get-ProjectPath "oneclient_uwp/compat/src/banditvault/oneclient/mixin/LayeredTextureMixin.java"
    & $javac -proc:none -cp $knotCp -d $testDir $soundMixin $layerMixin (Join-Path $PSScriptRoot "OneClientMixinTest.java")
    if ($LASTEXITCODE -ne 0) { throw "OneClient mixin test compilation failed." }
    $layerLog = & $java "-Xlog:class+init=info" "-Djava.awt.headless=false" -cp $knotCp banditvault.oneclient.mixin.OneClientMixinTest $remapped
    if ($LASTEXITCODE -ne 0) { throw "OneClient texture test failed." }
    if ($layerLog -match 'Initializing .*Win32GraphicsEnvironment|Initializing .*GraphicsEnvironment\$LocalGE') {
        throw "OneClient texture composition initialized desktop display devices."
    }
    & $java "-Djava.awt.headless=true" -cp $knotCp banditvault.oneclient.mixin.OneClientMixinTest $remapped reference
    if ($LASTEXITCODE -ne 0) { throw "OneClient mixin test failed." }

    # Exercise the actual Knot transformer with isolated mod and game directories.
    $probe = Join-Path $testDir "render"
    $classes = Join-Path $probe "classes"
    $tests = Join-Path $probe "tests"
    Ensure-Dir $classes, $tests
    $compat = Get-ProjectPath "oneclient_uwp/compat"
    $sources = @(Get-ChildItem (Join-Path $compat "src") -Filter "*.java" -Recurse | ForEach-Object { $_.FullName })
    $sources += Get-ProjectPath "controller_mod/core/src/main/java/banditvault/controllercore/ServerKeyboard.java"
    & $javac --release 21 -proc:none -cp $javaClassPath -d $classes $sources
    if ($LASTEXITCODE -ne 0) { throw "OneClient render sources failed to compile." }
    $compatJar = Join-Path $probe "compat.jar"
    & (Join-Path $JavaHome "bin/jar$suffix") cf $compatJar -C $classes . -C (Join-Path $compat "resources") .
    if ($LASTEXITCODE -ne 0) { throw "Failed to package render test mod." }
    & $javac -proc:none -cp $javaClassPath -d $tests (Join-Path $PSScriptRoot "OneClientRenderTest.java")
    if ($LASTEXITCODE -ne 0) { throw "OneClient render probe failed to compile." }
    $renderMods = @($compatJar)
    foreach ($artifact in $lock.mods) {
        if ($artifact.id -in $lock.xboxMods) { $renderMods += Join-Path $DependencyDir $artifact.path }
    }
    $renderCp = @($tests) + $classPath
    foreach ($artifact in $lock.gameLibraries) {
        if ($artifact.path -and $artifact.coordinate -notlike "org.lwjgl.lwjgl:*") {
            $renderCp += Join-Path $DependencyDir "libraries/$($artifact.path)"
        }
    }
    $probeJar = Join-Path $probe "client.jar"
    Copy-Item $remapped $probeJar
    $probeOptions = @(
        "-Dfabric.gameJarPath=$probeJar",
        "-Dfabric.addMods=$($renderMods -join [IO.Path]::PathSeparator)",
        "-Dbandit.oneclient.pack=$(Join-Path $DependencyDir 'mods')",
        "-Dbandit.oneclient.lwjglDir=$(Join-Path $DependencyDir 'libraries/oneclient/lwjgl2')"
    )
    Push-Location $probe
    try {
        foreach ($mode in @("DIRECT", "HUD", "BASE")) {
            & $java $probeOptions -cp ($renderCp -join [IO.Path]::PathSeparator) OneClientRenderTest $mode
            if ($LASTEXITCODE -ne 0) { throw "OneClient render transformation failed for $mode." }
        }
    } finally { Pop-Location }

    $originalCp = @($renderCp | Where-Object { (Split-Path $_ -Leaf) -notin @("lwjgl.jar", "lwjgl_util.jar") })
    & $javac -proc:none -cp $javaClassPath -d $tests (Join-Path $PSScriptRoot "OneClientOriginalTest.java")
    if ($LASTEXITCODE -ne 0) { throw "Original OneClient test compilation failed." }
    foreach ($profile in @("Original","Pack")) {
        $original = Join-Path $testDir $profile
        Ensure-Dir $original
        $selection = @($lock.mods | Where-Object {
            $_.id -notin $lock.originalExclusions -and ($profile -eq "Pack" -or $_.id -in $lock.originalCore)
        })
        $originalMods = @($compatJar) + @($selection | ForEach-Object { Join-Path $DependencyDir $_.path })
        $ids = @($selection.id)
        Write-Host "Testing $profile with $($ids.Count) locked JARs"
        Push-Location $original
        try {
            & $java "-Dfabric.gameJarPath=$probeJar" "-Dfabric.addMods=$($originalMods -join [IO.Path]::PathSeparator)" `
                "-Dbandit.oneclient.original=true" "-Dfabric.fixPackageAccess=true" `
                -cp ($originalCp -join [IO.Path]::PathSeparator) OneClientOriginalTest @ids
            if ($LASTEXITCODE -ne 0) { throw "$profile OneClient transformations failed." }
        } finally { Pop-Location }
    }
} finally {
    Remove-Item -LiteralPath $testDir -Recurse -Force
}
