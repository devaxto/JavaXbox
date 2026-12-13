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

    $client = Join-Path $DependencyDir "versions/1.8.9/client.jar"
    $remapped = Join-Path $testDir "remapped.tmp"
    & $java -cp ($classPath -join [System.IO.Path]::PathSeparator) (Join-Path $PSScriptRoot "OneClientRemapTest.java") $client $remapped
    if ($LASTEXITCODE -ne 0) { throw "OneClient Calamus/TinyRemapper test failed." }
} finally {
    Remove-Item -LiteralPath $testDir -Recurse -Force
}
