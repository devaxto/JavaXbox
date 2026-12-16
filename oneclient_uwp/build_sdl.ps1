param(
    [Parameter(Mandatory = $true)][string]$GlfwLibrary,
    [Parameter(Mandatory = $true)][string]$OutputDir
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "../scripts/common.ps1")

$revision = "a26646c48035f9829a9395a8b5fc8a048f5274b3"
$cache = Join-Path (Get-ConfigPath "CacheDir") "oneclient-sdl"
$work = Join-Path (Get-ConfigPath "BuildDir") "oneclient-sdl"
$source = Join-Path $work "SDL3-uwp-$revision"
$archive = Join-Path $cache "SDL3-uwp-$revision.zip"
$header = Join-Path $cache "include/GLFW/glfw3.h"
$driver = Join-Path $PSScriptRoot "bandit_sdl_video.c"
Ensure-Dir $cache, $work, $OutputDir, (Split-Path $header -Parent)

function Save-VerifiedSource([string]$Uri, [string]$Path, [string]$Sha256) {
    if ((Test-Path -LiteralPath $Path) -and (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -eq $Sha256) {
        return
    }

    $temp = "$Path.download"
    try {
        Invoke-WebRequest -UseBasicParsing -Uri $Uri -OutFile $temp -TimeoutSec 120
        if ((Get-FileHash -LiteralPath $temp -Algorithm SHA256).Hash -ne $Sha256) {
            throw "Source checksum mismatch for $Uri."
        }
        Move-Item -LiteralPath $temp -Destination $Path -Force
    } finally {
        Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue
    }
}

Save-VerifiedSource "https://codeload.github.com/SternXD/SDL3-uwp/zip/$revision" $archive "9feda6422756fbebff3dcff2a9f642d0e34b1f250262329a75c3a3c499804557"
Save-VerifiedSource "https://raw.githubusercontent.com/glfw/glfw/3.4/include/GLFW/glfw3.h" $header "aa370985f6b493bbe0358a36ab49f5780a6397c0209c6d98a62143dea595b73c"

if (-not (Test-Path (Join-Path $source "CMakeLists.txt"))) {
    Expand-Archive -LiteralPath $archive -DestinationPath $work -Force
}
Copy-Item (Join-Path $PSScriptRoot "bandit_pad.h") (Join-Path $source "src/video/offscreen/bandit_pad.h") -Force
Copy-Item -LiteralPath $driver -Destination (Join-Path $source "src/video/offscreen/SDL_offscreenvideo.c") -Force

$cmake = (Get-Command cmake -ErrorAction Stop).Source
$sdk = Resolve-WindowsSdk
$build = Join-Path $work "build"
$include = Join-Path $cache "include"
$glfw = $GlfwLibrary.Replace('\', '/')
$include = $include.Replace('\', '/')
$hook = Join-Path $work "bandit-target.cmake"
@"
target_include_directories(SDL3-shared PRIVATE "$include")
target_link_libraries(SDL3-shared PRIVATE "$glfw")
"@ | Set-Content -LiteralPath $hook -Encoding ascii

# The upstream project handles WindowsStore targeting and all SDL subsystems.
# SDL's offscreen bootstrap slot is used for the Bandit CoreWindow driver.
$cmakeLists = Join-Path $source "CMakeLists.txt"
$original = Join-Path $work "upstream-CMakeLists.txt"
if (-not (Test-Path -LiteralPath $original)) {
    Copy-Item -LiteralPath $cmakeLists -Destination $original
}
$sourceText = Get-Content -LiteralPath $original -Raw
$hookPath = $hook.Replace('\', '/')
[System.IO.File]::WriteAllText($cmakeLists, "$sourceText`ninclude(`"$hookPath`")`n")

& $cmake -S $source -B $build -A x64 -DCMAKE_SYSTEM_NAME=WindowsStore "-DCMAKE_SYSTEM_VERSION=$($sdk.Version)" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF -DSDL_OFFSCREEN=ON
if ($LASTEXITCODE -ne 0) { throw "SDL3-UWP configure failed." }
& $cmake --build $build --config Release --target SDL3-shared --parallel
if ($LASTEXITCODE -ne 0) { throw "SDL3-UWP build failed." }

Copy-Item -LiteralPath (Join-Path $build "Release/SDL3.dll") -Destination $OutputDir -Force
Copy-Item -LiteralPath (Join-Path $source "LICENSE.txt") -Destination (Join-Path $OutputDir "SDL3-LICENSE.txt") -Force
