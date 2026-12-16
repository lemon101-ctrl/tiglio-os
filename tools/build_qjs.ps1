# Compila il motore JavaScript (QuickJS-ng) in build\quickjs.lib, senza libreria standard.
# Uso: build_qjs.ps1 <cartella bin di MSVC> <cartella include di MSVC> <cartella build>
param([string]$bin, [string]$vcinc, [string]$out)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$q = Join-Path $root 'third_party\quickjs'
$dir = Join-Path $out 'qjs'
New-Item -ItemType Directory -Force $dir | Out-Null
$flags = @('/nologo', '/c', '/O2', '/GS-', '/Gs1000000', '/Zl', '/W1', '/X', '/std:c11', "/I$q\compat", "/I$vcinc", '/DTIGLIO_JS', '/DNDEBUG', "/I$q\libm")
$objs = @()
$srcs = @('libregexp', 'libunicode', 'dtoa', 'quickjs', 'jslibc') | ForEach-Object { "$q\$_.c" }
$srcs += (Get-ChildItem "$q\libm" -Filter *.c).FullName          # matematica di musl
foreach ($src in $srcs) {
    $f = [IO.Path]::GetFileNameWithoutExtension($src)
    $obj = "$dir\$f.obj"
    if (-not (Test-Path $obj) -or (Get-Item $src).LastWriteTime -gt (Get-Item $obj).LastWriteTime -or
        ((Get-ChildItem "$q\compat" -Recurse | Sort-Object LastWriteTime | Select-Object -Last 1).LastWriteTime -gt (Get-Item $obj).LastWriteTime)) {
        $extra = if ($src -like "*\libm\*") { '/Oi-' } else { '/Oi' }
        $log = & "$bin\cl.exe" @flags $extra "/Fo$obj" $src 2>&1
        if ($LASTEXITCODE) { $log | Select-String 'error' | Select-Object -First 30; throw "Errore in $f.c" }
    }
    $objs += $obj
}
& "$bin\ml64.exe" /nologo /c "/Fo$dir\jschk.obj" "$q\jschk.asm" | Out-Null
if ($LASTEXITCODE) { throw 'Errore in jschk.asm' }
$objs += "$dir\jschk.obj"
& "$bin\lib.exe" /nologo "/OUT:$out\quickjs.lib" $objs
if ($LASTEXITCODE) { throw 'Errore nella libreria QuickJS' }
