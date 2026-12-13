# build_lwjgl2.ps1 - Build lwjgl2_uwp.cpp + GL trampolines -> lwjgl.dll
param(
    [string]$OutputDir,
    [string]$MouseSupportLib,
    [string]$MouseSupportInclude,
    [string]$JavaHome
)

$ErrorActionPreference = "Stop"

. (Join-Path (Split-Path $PSScriptRoot -Parent) "scripts\common.ps1")

$tools = Resolve-VSTools
$sdk = Resolve-WindowsSdk
$sdkRoot = $sdk.Root
$sdkVer = $sdk.Version

if (-not $OutputDir) {
    $OutputDir = Join-Path (Get-ConfigPath "BuildDir") "lwjgl2_shim"
}
$OutputDir = (New-Item -ItemType Directory -Force -Path $OutputDir).FullName
$dllPath = Join-Path $OutputDir "lwjgl.dll"
$objPath = Join-Path $OutputDir "lwjgl2_uwp.obj"
$libPath = Join-Path $OutputDir "lwjgl2_uwp.lib"

if (-not $MouseSupportInclude) {
    $MouseSupportInclude = Join-Path (Split-Path $PSScriptRoot -Parent) "mouse_support"
}
if (-not $MouseSupportLib) {
    $MouseSupportLib = Join-Path (Get-ConfigPath "BuildDir") "mouse_support\mouse_support.lib"
}
if (-not (Test-Path $MouseSupportLib)) {
    throw "mouse_support import library missing: $MouseSupportLib"
}

if (-not $JavaHome) {
    try {
        $JavaHome = Resolve-JavaHomeExact -MajorVersion 8
    } catch {
        $JavaHome = Resolve-JavaHome
    }
}
$jniInclude = Join-Path $JavaHome "include"
$jniWinInclude = Join-Path $jniInclude "win32"
if (-not (Test-Path (Join-Path $jniInclude "jni.h"))) {
    throw "jni.h not found under $jniInclude"
}

$env:INCLUDE = "$($tools.MsvcRoot)\include;" +
               "${sdkRoot}Include\$sdkVer\ucrt;" +
               "${sdkRoot}Include\$sdkVer\shared;" +
               "${sdkRoot}Include\$sdkVer\um;" +
               "${sdkRoot}Include\$sdkVer\winrt;" +
               "${sdkRoot}Include\$sdkVer\cppwinrt;" +
               "$jniInclude;$jniWinInclude"
$env:LIB = "$($tools.MsvcRoot)\lib\x64;" +
           "${sdkRoot}Lib\$sdkVer\ucrt\x64;" +
           "${sdkRoot}Lib\$sdkVer\um\x64"

$root = Split-Path $PSScriptRoot -Parent
$sources = @(Get-ChildItem $PSScriptRoot -File -Include *.cpp, *.h, *.def, *.ps1 -Recurse | Select-Object -ExpandProperty FullName)
$sources += (Join-Path $root "glfw_shim\wgl_backend.h")
$stampPath = Join-Path $OutputDir "build.stamp"
$stamp = New-BuildStamp `
    -Values @("lwjgl2_shim_trampolines_v2", $tools.ClExe, $sdkVer, $JavaHome) `
    -ContentFiles (@($PSCommandPath) + $sources) `
    -DependencyFiles @($MouseSupportLib)

if (Test-BuildStampCurrent -StampPath $stampPath -Stamp $stamp -RequiredOutputs @($dllPath)) {
    $existing = Get-Item $dllPath
    if ($existing.Length -ge 50000) {
        Write-Host "lwjgl.dll (LWJGL2 shim) up to date -> $dllPath"
        return
    }
    Write-Host "lwjgl.dll stamp present but output too small; rebuilding"
}

Push-Location $PSScriptRoot

$cacheDir = Join-Path $root "staging\cache\lwjgl2-platform"
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
$lwjglJar = Join-Path $cacheDir "lwjgl.jar"
$exportsFile = Join-Path $cacheDir "exports.txt"
$nativesJar = Join-Path $cacheDir "lwjgl-platform-2.9.4-nightly-20150209-natives-windows.jar"
if (-not (Test-Path $lwjglJar)) {
    Invoke-WebRequest -Uri "https://libraries.minecraft.net/org/lwjgl/lwjgl/lwjgl/2.9.4-nightly-20150209/lwjgl-2.9.4-nightly-20150209.jar" -OutFile $lwjglJar -UseBasicParsing
}
if (-not (Test-Path $nativesJar)) {
    Invoke-WebRequest -Uri "https://libraries.minecraft.net/org/lwjgl/lwjgl/lwjgl-platform/2.9.4-nightly-20150209/lwjgl-platform-2.9.4-nightly-20150209-natives-windows.jar" -OutFile $nativesJar -UseBasicParsing
}
if (-not (Test-Path $exportsFile)) {
    $extract = Join-Path $cacheDir "extract"
    if (-not (Test-Path (Join-Path $extract "lwjgl64.dll"))) {
        New-Item -ItemType Directory -Force -Path $extract | Out-Null
        Push-Location $extract
        $jarExe = Join-Path $root "staging\cache\tools\jdk21\bin\jar.exe"
        & $jarExe xf $nativesJar
        Pop-Location
    }
    $dumpbin = Join-Path $tools.MsvcRoot "bin\Hostx64\x64\dumpbin.exe"
    & $dumpbin /exports (Join-Path $extract "lwjgl64.dll") | Out-File $exportsFile -Encoding ascii
}

$trampCpp = Join-Path $PSScriptRoot "lwjgl2_gl_trampolines.cpp"
$genDef = Join-Path $PSScriptRoot "lwjgl2_uwp_generated.def"
& (Join-Path $PSScriptRoot "gen_gl_trampolines.ps1") -LwjglJar $lwjglJar -ExportsFile $exportsFile -OurDef (Join-Path $PSScriptRoot "lwjgl2_uwp.def") -OutCpp $trampCpp -OutDef $genDef

Write-Host "Building lwjgl.dll (LWJGL2 CoreWindow/WGL shim + GL trampolines)..."
$trampObj = Join-Path $OutputDir "lwjgl2_gl_trampolines.obj"
& $tools.ClExe /c lwjgl2_gl_trampolines.cpp /EHsc /std:c++17 $CommonClFlags /O2 /GL /Gw /arch:AVX2 /DNDEBUG /D_UNICODE /DUNICODE /D_WIN32_WINNT=0x0A00 /DWINAPI_FAMILY=WINAPI_FAMILY_APP /wd4100 /Fo"$trampObj"
if ($LASTEXITCODE -ne 0) { Pop-Location; throw "lwjgl2_gl_trampolines compile FAILED" }

& $tools.ClExe lwjgl2_uwp.cpp /LD /EHsc /std:c++17 $CommonClFlags /O2 /GL /Gw /arch:AVX2 /DNDEBUG /D_UNICODE /DUNICODE /D_WIN32_WINNT=0x0A00 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS /I"$MouseSupportInclude" /I"../glfw_shim" /Fo"$objPath" `
    /DWINAPI_FAMILY=WINAPI_FAMILY_APP `
    /link /LTCG /DEF:lwjgl2_uwp_generated.def /OUT:"$dllPath" /IMPLIB:"$libPath" /MACHINE:X64 `
    "$trampObj" `
    "$MouseSupportLib" `
    kernel32.lib runtimeobject.lib windowsapp.lib ole32.lib oleaut32.lib gameinput.lib
if ($LASTEXITCODE -ne 0) { Pop-Location; throw "lwjgl2_uwp build FAILED" }

$dllLen = (Get-Item $dllPath).Length
if ($dllLen -lt 50000) {
    Pop-Location
    throw "lwjgl2 shim output too small ($dllLen bytes)"
}
Pop-Location
Set-BuildStamp -StampPath $stampPath -Stamp $stamp
Write-Host "lwjgl.dll (LWJGL2 shim) built OK -> $dllPath ($dllLen bytes)"
