param(
    [string]$Destination,
    [string]$BundlePath
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common.ps1")

if (-not $Destination) {
    $Destination = Join-Path (Get-ConfigPath "CacheDir") "oneclient-1.8.9-ornithe"
}
$lock = Get-Content -LiteralPath (Get-ProjectPath "config/oneclient-1.8.9-ornithe.json") -Raw | ConvertFrom-Json

function Test-OneClientFile($Artifact, [string]$Path) {
    return (Test-Path -LiteralPath $Path -PathType Leaf) -and
        (Get-Item -LiteralPath $Path).Length -eq [long]$Artifact.size -and
        (Get-FileHash -LiteralPath $Path -Algorithm SHA1).Hash -eq $Artifact.sha1
}

function Save-OneClientFile($Artifact, [string]$RelativePath, $ZipEntry = $null) {
    $path = Join-Path $Destination $RelativePath
    if (Test-OneClientFile $Artifact $path) { return }
    Ensure-Dir (Split-Path $path -Parent)

    # Keep incomplete or corrupt files out of the verified cache.
    $temp = "$path.$([Guid]::NewGuid().ToString('N')).download"
    try {
        if ($ZipEntry) {
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($ZipEntry, $temp)
        } else {
            Invoke-WebRequest -UseBasicParsing -Uri $Artifact.url -OutFile $temp -TimeoutSec 120
        }
        if (-not (Test-OneClientFile $Artifact $temp)) {
            throw "Size or SHA-1 mismatch for $RelativePath from $($Artifact.url)."
        }
        Move-Item -LiteralPath $temp -Destination $path -Force
    } finally {
        Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue
    }
}

$bundle = $null
try {
    if ($BundlePath) {
        $bundleFile = Get-Item -LiteralPath $BundlePath -ErrorAction Stop
        if ($bundleFile.Length -ne [long]$lock.bundle.size -or
            (Get-FileHash -LiteralPath $bundleFile.FullName -Algorithm SHA256).Hash -ne $lock.bundle.sha256) {
            throw "The MultiMC archive differs from the locked OneClient release."
        }
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $bundle = [System.IO.Compression.ZipFile]::OpenRead($bundleFile.FullName)
    }

    Save-OneClientFile $lock.client "versions/1.8.9/client.jar"
    Save-OneClientFile $lock.assetIndex "assets/indexes/$($lock.assetIndex.id).json"
    foreach ($artifact in @($lock.gameLibraries) + @($lock.loaderLibraries)) {
        if ($artifact.url) {
            Save-OneClientFile $artifact "libraries/$($artifact.path)"
        }
        if ($artifact.windowsNative) {
            Save-OneClientFile $artifact.windowsNative "libraries/$($artifact.windowsNative.path)"
        }
    }

    foreach ($artifact in @($lock.mods) + @($lock.resourcePacks)) {
        $entry = $null
        if ($bundle) {
            $entry = $bundle.GetEntry(".minecraft/$($artifact.path)")
            if (-not $entry) { throw "The locked archive is missing $($artifact.path)." }
        }
        Save-OneClientFile $artifact $artifact.path $entry
    }
    Save-OneClientFile $lock.legacyLwjgl3 "compat/$($lock.legacyLwjgl3.path)"
} finally {
    if ($bundle) { $bundle.Dispose() }
}

Write-Host "Verified OneClient 1.8.9 Ornithe dependencies in $Destination"
