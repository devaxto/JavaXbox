# Build a .def that keeps our UWP Display/Sys exports and forwards all other
# stock LWJGL2 JNI exports to lwjgl2_gl.dll (preserved stock natives).
param(
    [string]$ExportsFile = "",
    [string]$OurDef = "",
    [string]$OutDef = "",
    [string]$ForwardDll = "lwjgl2_gl"
)

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
if (-not $ExportsFile) { $ExportsFile = Join-Path $root "staging\cache\lwjgl2-platform\exports.txt" }
if (-not $OurDef) { $OurDef = Join-Path $PSScriptRoot "lwjgl2_uwp.def" }
if (-not $OutDef) { $OutDef = Join-Path $PSScriptRoot "lwjgl2_uwp_generated.def" }

$stock = Select-String -Path $ExportsFile -Pattern "Java_org_lwjgl_\S+" | ForEach-Object { $_.Matches[0].Value }
$our = Get-Content $OurDef | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^Java_org_lwjgl_' }
$ourSet = @{}
foreach ($e in $our) { $ourSet[$e] = $true }

# Prefer our BufferUtils implementations (no Win32 deps); still fine if stock has them.
$keepLocal = [System.Collections.Generic.HashSet[string]]::new()
foreach ($e in $our) { [void]$keepLocal.Add($e) }
[void]$keepLocal.Add('Java_org_lwjgl_BufferUtils_getBufferAddress')
[void]$keepLocal.Add('Java_org_lwjgl_BufferUtils_zeroBuffer0')

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('LIBRARY lwjgl')
[void]$sb.AppendLine('EXPORTS')
[void]$sb.AppendLine('    JNI_OnLoad')
[void]$sb.AppendLine('    DllMain')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('    ; UWP Display / Sys / input / context (implemented in lwjgl2_uwp.cpp)')
foreach ($e in ($our | Sort-Object)) {
    [void]$sb.AppendLine("    $e")
}
[void]$sb.AppendLine('')
[void]$sb.AppendLine('    ; Local BufferUtils (also in lwjgl2_gl_overrides.cpp)')
[void]$sb.AppendLine('    Java_org_lwjgl_BufferUtils_getBufferAddress')
[void]$sb.AppendLine('    Java_org_lwjgl_BufferUtils_zeroBuffer0')
[void]$sb.AppendLine('')
[void]$sb.AppendLine("    ; Forward remaining stock JNI to $ForwardDll.dll (correct @Indirect etc.)")

$forwarded = 0
foreach ($e in ($stock | Sort-Object -Unique)) {
    if ($keepLocal.Contains($e)) { continue }
    [void]$sb.AppendLine("    $e=$ForwardDll.$e")
    $forwarded++
}

Set-Content -Path $OutDef -Value $sb.ToString() -Encoding ascii
Write-Host ("Wrote {0} with {1} local exports and {2} forwards" -f $OutDef, $keepLocal.Count, $forwarded)
