# Generate LWJGL 2.9.4 ngl* JNI trampolines + merged .def from stock export list + javap signatures.
param(
    [string]$LwjglJar = "",
    [string]$ExportsFile = "",
    [string]$OurDef = "",
    [string]$OutCpp = "",
    [string]$OutDef = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
if (-not $LwjglJar) { $LwjglJar = Join-Path $root "staging\cache\lwjgl2-platform\lwjgl.jar" }
if (-not $ExportsFile) { $ExportsFile = Join-Path $root "staging\cache\lwjgl2-platform\exports.txt" }
if (-not $OurDef) { $OurDef = Join-Path $PSScriptRoot "lwjgl2_uwp.def" }
if (-not $OutCpp) { $OutCpp = Join-Path $PSScriptRoot "lwjgl2_gl_trampolines.cpp" }
if (-not $OutDef) { $OutDef = Join-Path $PSScriptRoot "lwjgl2_uwp_generated.def" }

$javap = $null
foreach ($c in @(
    (Join-Path $root "staging\cache\tools\jdk21\bin\javap.exe"),
    (Join-Path $env:JAVA_HOME "bin\javap.exe")
)) {
    if ($c -and (Test-Path $c)) { $javap = $c; break }
}
if (-not $javap) {
    $cmd = Get-Command javap -ErrorAction SilentlyContinue
    if ($cmd) { $javap = $cmd.Source }
}
if (-not $javap) { throw "javap not found" }
if (-not (Test-Path $LwjglJar)) { throw "lwjgl jar missing: $LwjglJar" }
if (-not (Test-Path $ExportsFile)) { throw "exports file missing: $ExportsFile" }

function Parse-Descriptor {
    param([string]$Desc)
    if ($Desc -notmatch '^\((.*)\)(.*)$') { throw "bad descriptor $Desc" }
    $argsRaw = $Matches[1]
    $retRaw = $Matches[2]
    $argList = New-Object System.Collections.Generic.List[string]
    $i = 0
    while ($i -lt $argsRaw.Length) {
        $c = $argsRaw[$i]
        switch ($c) {
            'Z' { $argList.Add('jboolean'); $i++; break }
            'B' { $argList.Add('jbyte'); $i++; break }
            'C' { $argList.Add('jchar'); $i++; break }
            'S' { $argList.Add('jshort'); $i++; break }
            'I' { $argList.Add('jint'); $i++; break }
            'J' { $argList.Add('jlong'); $i++; break }
            'F' { $argList.Add('jfloat'); $i++; break }
            'D' { $argList.Add('jdouble'); $i++; break }
            '[' {
                $j = $i + 1
                while ($j -lt $argsRaw.Length -and $argsRaw[$j] -eq '[') { $j++ }
                if ($j -lt $argsRaw.Length -and $argsRaw[$j] -eq 'L') {
                    while ($j -lt $argsRaw.Length -and $argsRaw[$j] -ne ';') { $j++ }
                    $j++
                } else { $j++ }
                $argList.Add('jobject')
                $i = $j
                break
            }
            'L' {
                $j = $i + 1
                while ($j -lt $argsRaw.Length -and $argsRaw[$j] -ne ';') { $j++ }
                $type = $argsRaw.Substring($i, $j - $i + 1)
                if ($type -eq 'Ljava/lang/String;') { $argList.Add('jstring') } else { $argList.Add('jobject') }
                $i = $j + 1
                break
            }
            default { throw "unsupported descriptor char $c in $Desc" }
        }
    }
    $ret = 'jobject'
    if ($retRaw -eq 'V') { $ret = 'void' }
    elseif ($retRaw -eq 'Z') { $ret = 'jboolean' }
    elseif ($retRaw -eq 'B') { $ret = 'jbyte' }
    elseif ($retRaw -eq 'C') { $ret = 'jchar' }
    elseif ($retRaw -eq 'S') { $ret = 'jshort' }
    elseif ($retRaw -eq 'I') { $ret = 'jint' }
    elseif ($retRaw -eq 'J') { $ret = 'jlong' }
    elseif ($retRaw -eq 'F') { $ret = 'jfloat' }
    elseif ($retRaw -eq 'D') { $ret = 'jdouble' }
    elseif ($retRaw -eq 'Ljava/lang/String;') { $ret = 'jstring' }
    elseif ($retRaw.StartsWith('L') -or $retRaw.StartsWith('[')) { $ret = 'jobject' }
    else { throw "unsupported return $retRaw" }
    return [pscustomobject]@{ Args = $argList.ToArray(); Ret = $ret }
}

function Jni-ClassName {
    param([string]$Dotted)
    return ($Dotted -replace '\.', '_')
}

# Collect opengl/openal class names from jar.
$jarExe = Join-Path (Split-Path $javap) "jar.exe"
$classes = & $jarExe tf $LwjglJar |
    Where-Object { $_ -match '^org/lwjgl/(opengl|openal)/.*\.class$' -and $_ -notmatch '\$' } |
    ForEach-Object { ($_ -replace '/', '.' -replace '\.class$', '') }

Write-Host ("Scanning {0} classes for native methods..." -f $classes.Count)
$nativeMap = @{} # jniExportName -> {ret, args, class, method}

$batchSize = 40
for ($offset = 0; $offset -lt $classes.Count; $offset += $batchSize) {
    $batch = $classes[$offset..([Math]::Min($offset + $batchSize - 1, $classes.Count - 1))]
    $text = & $javap -classpath $LwjglJar -s -private @batch 2>&1 | Out-String
    $currentClass = $null
    $lines = $text -split "`r?`n"
    for ($li = 0; $li -lt $lines.Count; $li++) {
        $line = $lines[$li].Trim()
        if ($line -match '^Compiled from' ) { continue }
        if ($line -match '^(public |protected |private |final |abstract |static |native |synchronized |class |interface )' -and $line -match '\bclass (\S+)' ) {
            $currentClass = $Matches[1]
            continue
        }
        if ($line -match 'class (\S+)') {
            # e.g. "public final class org.lwjgl.opengl.GL11 {"
            if ($line -match '\bclass (\S+)') { $currentClass = $Matches[1].TrimEnd('{') }
        }
        if ($line -match 'static native (.+) (\w+)\((.*)\);') {
            $retJava = $Matches[1].Trim()
            $method = $Matches[2]
            $desc = $null
            if ($li + 1 -lt $lines.Count -and $lines[$li + 1] -match 'descriptor:\s*(\S+)') {
                $desc = $Matches[1]
            }
            if (-not $desc -or -not $currentClass) { continue }
            if ($method -notlike 'ngl*' -and $method -notlike 'nal*') { continue }
            $jni = "Java_" + (Jni-ClassName $currentClass) + "_" + $method
            $parsed = Parse-Descriptor $desc
            $nativeMap[$jni] = [pscustomobject]@{
                Class = $currentClass
                Method = $method
                Desc = $desc
                Args = $parsed.Args
                Ret = $parsed.Ret
            }
        }
    }
}

Write-Host ("Found {0} ngl/nal natives" -f $nativeMap.Count)

$stockExports = Select-String -Path $ExportsFile -Pattern "Java_org_lwjgl_\S+" | ForEach-Object { $_.Matches[0].Value }
$ourExports = Get-Content $OurDef | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^Java_org_lwjgl_' }
$ourSet = @{}
foreach ($e in $ourExports) { $ourSet[$e] = $true }

$stockSet = @{}
foreach ($e in $stockExports) { $stockSet[$e] = $true }

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('// AUTO-GENERATED by gen_gl_trampolines.ps1 - do not edit.')
[void]$sb.AppendLine('#include <jni.h>')
[void]$sb.AppendLine('#include <stdint.h>')
[void]$sb.AppendLine('#include <string.h>')
[void]$sb.AppendLine('#ifndef APIENTRY')
[void]$sb.AppendLine('#define APIENTRY __stdcall')
[void]$sb.AppendLine('#endif')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('extern "C" {')
[void]$sb.AppendLine('')

$generated = New-Object System.Collections.Generic.List[string]
$skipped = 0

foreach ($jni in ($nativeMap.Keys | Sort-Object)) {
    if ($ourSet.ContainsKey($jni)) { continue }
    if (-not $stockSet.ContainsKey($jni)) { $skipped++; continue }
    $info = $nativeMap[$jni]
    $argTypes = $info.Args
    if ($argTypes.Count -lt 1 -or $argTypes[$argTypes.Count - 1] -ne 'jlong') {
        Write-Warning "Skip $jni - last arg is not jlong function_pointer"
        $skipped++
        continue
    }

    $ret = $info.Ret
    $params = New-Object System.Collections.Generic.List[string]
    [void]$params.Add('JNIEnv* env')
    [void]$params.Add('jclass')
    $callArgs = New-Object System.Collections.Generic.List[string]
    $typedefArgs = New-Object System.Collections.Generic.List[string]
    for ($ai = 0; $ai -lt $argTypes.Count; $ai++) {
        $t = $argTypes[$ai]
        $name = if ($ai -eq $argTypes.Count - 1) { 'function_pointer' } else { "a$ai" }
        [void]$params.Add("$t $name")
        if ($ai -lt $argTypes.Count - 1) {
            [void]$callArgs.Add($name)
            [void]$typedefArgs.Add($t)
        }
    }

    $typedefRet = 'void'
    if ($ret -eq 'jstring') { $typedefRet = 'const char*' }
    elseif ($ret -eq 'jobject') { $typedefRet = 'void*' }
    elseif ($ret -ne 'void') { $typedefRet = $ret }

    $typedefArgStr = if ($typedefArgs.Count -gt 0) { ($typedefArgs -join ', ') } else { 'void' }
    $callArgStr = $callArgs -join ', '
    $paramStr = $params -join ', '

    # LWJGL @Indirect: Java passes char* + jint length, but GL wants char** + GLint*.
    # Descriptor examples: nglShaderSource(IIJIJ)V, nglTransformFeedbackVaryings(IIJIJ)V
    $needsIndirectStringLen =
        ($info.Method -match '^(nglShaderSource|nglTransformFeedbackVaryings)') -and
        ($argTypes.Count -eq 5) -and
        ($argTypes[0] -eq 'jint') -and
        ($argTypes[1] -eq 'jint') -and
        ($argTypes[2] -eq 'jlong') -and
        ($argTypes[3] -eq 'jint') -and
        ($argTypes[4] -eq 'jlong')

    [void]$sb.AppendLine(('JNIEXPORT {0} JNICALL {1}({2}) {{' -f $ret, $jni, $paramStr))
    if ($needsIndirectStringLen) {
        [void]$sb.AppendLine('    typedef void (APIENTRY *PFN)(jint, jint, const char**, const int*);')
        [void]$sb.AppendLine('    PFN fn = reinterpret_cast<PFN>(static_cast<uintptr_t>(function_pointer));')
        [void]$sb.AppendLine('    const char* str = reinterpret_cast<const char*>(static_cast<uintptr_t>(a2));')
        [void]$sb.AppendLine('    const int len = a3;')
        [void]$sb.AppendLine('    fn(a0, a1, &str, &len);')
    } else {
        [void]$sb.AppendLine(('    typedef {0} (APIENTRY *PFN)({1});' -f $typedefRet, $typedefArgStr))
        [void]$sb.AppendLine('    PFN fn = reinterpret_cast<PFN>(static_cast<uintptr_t>(function_pointer));')
        if ($ret -eq 'void') {
            if ($callArgs.Count -eq 0) {
                [void]$sb.AppendLine('    fn();')
            } else {
                [void]$sb.AppendLine(('    fn({0});' -f $callArgStr))
            }
        } elseif ($ret -eq 'jstring') {
            if ($callArgs.Count -eq 0) {
                [void]$sb.AppendLine('    const char* r = fn();')
            } else {
                [void]$sb.AppendLine(('    const char* r = fn({0});' -f $callArgStr))
            }
            [void]$sb.AppendLine('    return r ? env->NewStringUTF(r) : nullptr;')
        } else {
            if ($callArgs.Count -eq 0) {
                [void]$sb.AppendLine(('    return ({0})fn();' -f $ret))
            } else {
                [void]$sb.AppendLine(('    return ({0})fn({1});' -f $ret, $callArgStr))
            }
        }
    }
    [void]$sb.AppendLine('}')
    [void]$sb.AppendLine('')
    $generated.Add($jni)
}

# BufferUtils - used heavily; tiny and not function-pointer based.
if (-not $ourSet.ContainsKey('Java_org_lwjgl_BufferUtils_getBufferAddress')) {
    [void]$sb.AppendLine('JNIEXPORT jlong JNICALL Java_org_lwjgl_BufferUtils_getBufferAddress(JNIEnv* env, jclass, jobject buffer) {')
    [void]$sb.AppendLine('    if (!buffer) return 0;')
    [void]$sb.AppendLine('    return reinterpret_cast<jlong>(env->GetDirectBufferAddress(buffer));')
    [void]$sb.AppendLine('}')
    [void]$sb.AppendLine('')
    $generated.Add('Java_org_lwjgl_BufferUtils_getBufferAddress')
}
if (-not $ourSet.ContainsKey('Java_org_lwjgl_BufferUtils_zeroBuffer0')) {
    [void]$sb.AppendLine('JNIEXPORT void JNICALL Java_org_lwjgl_BufferUtils_zeroBuffer0(JNIEnv* env, jclass, jobject buffer, jlong offset, jlong length) {')
    [void]$sb.AppendLine('    if (!buffer || length <= 0) return;')
    [void]$sb.AppendLine('    void* p = env->GetDirectBufferAddress(buffer);')
    [void]$sb.AppendLine('    if (p) memset(static_cast<char*>(p) + static_cast<size_t>(offset), 0, static_cast<size_t>(length));')
    [void]$sb.AppendLine('}')
    [void]$sb.AppendLine('')
    $generated.Add('Java_org_lwjgl_BufferUtils_zeroBuffer0')
}

[void]$sb.AppendLine('} // extern "C"')
[void]$sb.AppendLine('')

Set-Content -Path $OutCpp -Value $sb.ToString() -Encoding ascii
Write-Host ("Wrote {0} trampolines -> {1} (skipped {2})" -f $generated.Count, $OutCpp, $skipped)

# Merged .def
$def = New-Object System.Text.StringBuilder
[void]$def.AppendLine('LIBRARY lwjgl')
[void]$def.AppendLine('EXPORTS')
[void]$def.AppendLine('    JNI_OnLoad')
[void]$def.AppendLine('    DllMain')
[void]$def.AppendLine('')
foreach ($e in $ourExports) {
    [void]$def.AppendLine("    $e")
}
[void]$def.AppendLine('')
[void]$def.AppendLine('    ; AUTO-GENERATED GL/AL trampolines + BufferUtils')
foreach ($e in ($generated | Sort-Object)) {
    [void]$def.AppendLine("    $e")
}
Set-Content -Path $OutDef -Value $def.ToString() -Encoding ascii
Write-Host ("Wrote merged def -> {0}" -f $OutDef)
