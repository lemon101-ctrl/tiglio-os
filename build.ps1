# Compila Tiglio OS con gli strumenti MSVC (Visual Studio 2022) e crea build\tiglio.img
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$out = Join-Path $root 'build'
New-Item -ItemType Directory -Force $out | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$cl = & $vswhere -all -products * -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe' | Select-Object -Last 1
if (-not $cl) { throw 'Compilatore MSVC non trovato: serve Visual Studio con gli strumenti C++.' }
$bin = Split-Path $cl

& "$bin\ml64.exe" /nologo /c "/Fo$out\user.obj" "$root\src\user.asm"
if ($LASTEXITCODE) { throw 'Errore in user.asm' }
& "$bin\ml64.exe" /nologo /c "/Fo$out\isr.obj" "$root\src\isr.asm"
if ($LASTEXITCODE) { throw 'Errore in isr.asm' }

# Funzioni di Windows per gli .exe convertiti: codice dentro src\winstub.h
& "$bin\ml64.exe" /nologo /c "/Fo$out\winstub.obj" "$root\src\winstub.asm"
if ($LASTEXITCODE) { throw 'Errore in winstub.asm' }
python -I "$root\tools\stub2c.py" "$out\winstub.obj" "$root\src\winstub.h"
if ($LASTEXITCODE) { throw 'Errore in stub2c.py' }

$objs = @("$out\isr.obj", "$out\user.obj")
foreach ($name in 'boot', 'hw', 'gfx', 'lib', 'disk', 'mem', 'paging', 'task', 'apps', 'store', 'audio', 'pe', 'defender', 'css', 'html', 'layout', 'pci', 'net', 'web', 'ws', 'tig', 'code', 'editor', 'splash', 'update', 'kernel') {
    & $cl /nologo /c /O2 /GS- /Gs1000000 /Zl /W3 "/Fo$out\$name.obj" "$root\src\$name.c"
    if ($LASTEXITCODE) { throw "Errore in $name.c" }
    $objs += "$out\$name.obj"
}

# HTTPS: BearSSL e i certificati radice, senza libreria standard
$vcinc = Join-Path (Split-Path (Split-Path (Split-Path $bin))) 'include'
$ssl = Join-Path $root 'third_party\bearssl'
$sslFlags = @('/nologo', '/c', '/O2', '/GS-', '/Gs1000000', '/Zl', '/w', '/X', "/I$ssl\compat", "/I$ssl\inc", "/I$ssl\src", "/I$vcinc",
    '/DBR_AES_X86NI=0', '/DBR_SSE2=0', '/DBR_RDRAND=0', '/DBR_USE_URANDOM=0', '/DBR_USE_WIN32_RAND=0',
    '/DBR_USE_UNIX_TIME=0', '/DBR_USE_WIN32_TIME=0')
if (-not (Test-Path "$out\bearssl.lib")) {
    New-Item -ItemType Directory -Force "$out\bearssl" | Out-Null
    # l'elenco e' troppo lungo per la riga di comando: va in un file
    (Get-ChildItem "$ssl\src" -Recurse -Filter *.c).FullName | ForEach-Object { "`"$_`"" } |
        Set-Content -Encoding ascii "$out\bearssl.rsp"
    $log = & $cl @sslFlags "/Fo$out\bearssl\" "@$out\bearssl.rsp"
    if ($LASTEXITCODE) { $log | Select-String 'error'; throw 'Errore in BearSSL' }
    & "$bin\lib.exe" /nologo "/OUT:$out\bearssl.lib" "$out\bearssl\*.obj"
    if ($LASTEXITCODE) { throw 'Errore nella libreria BearSSL' }
}
python -I "$root\tools\ca2c.py" "$root\third_party\cacert.pem" "$out\trust_anchors.c"
if ($LASTEXITCODE) { throw 'Errore nei certificati' }
foreach ($file in "$root\src\tls.c", "$out\trust_anchors.c") {
    $obj = "$out\" + [IO.Path]::GetFileNameWithoutExtension($file) + '.obj'
    & $cl @sslFlags "/I$root\src" /W3 "/Fo$obj" $file
    if ($LASTEXITCODE) { throw "Errore in $file" }
    $objs += $obj
}
$objs += "$out\bearssl.lib"

# JavaScript: QuickJS-ng con la sua libreria C minima, il ponte con le pagine (js.c) e dom.js
& "$root\tools\build_qjs.ps1" $bin $vcinc $out
$qjs = Join-Path $root 'third_party\quickjs'
& $cl /nologo /c /O2 /GS- /Gs1000000 /Zl /W3 /X /std:c11 "/I$qjs\compat" "/I$vcinc" "/I$qjs" "/I$root\src" /DTIGLIO_JS /DNDEBUG "/Fo$out\js.obj" "$root\src\js.c"
if ($LASTEXITCODE) { throw 'Errore in js.c' }
python -I "$root\tools\js2c.py" "$root\src\dom.js" "$out\domjs.c"
if ($LASTEXITCODE) { throw 'Errore in dom.js' }
& $cl /nologo /c /O2 /GS- /Zl /W3 "/Fo$out\domjs.obj" "$out\domjs.c"
if ($LASTEXITCODE) { throw 'Errore in domjs.c' }
$objs += "$out\js.obj", "$out\domjs.obj", "$out\quickjs.lib"

# font, icone e puntatori
python "$root\tools\art2c.py" "$root\third_party\fonts" "$out\art.c"
if ($LASTEXITCODE) { throw 'Errore nella grafica (serve Pillow)' }
& $cl /nologo /c /O2 /GS- /Zl /W3 "/I$root\src" "/Fo$out\art.obj" "$out\art.c"
if ($LASTEXITCODE) { throw 'Errore in art.c' }
$objs += "$out\art.obj"

# immagini delle pagine web (stb_image)
& $cl /nologo /c /O2 /GS- /Gs1000000 /Zl /w /X "/I$ssl\compat" "/I$vcinc" "/Fo$out\img.obj" "$root\src\img.c"
if ($LASTEXITCODE) { throw 'Errore in img.c' }
$objs += "$out\img.obj"

# manuale di Tiglio Code (docs/manual)
python -I "$root\tools\manual2c.py" "$root\docs\manual" "$out\manual.c"
if ($LASTEXITCODE) { throw 'Errore nel manuale' }
& $cl /nologo /c /O2 /GS- /Zl /W3 "/I$root\src" "/Fo$out\manual.obj" "$out\manual.c"
if ($LASTEXITCODE) { throw 'Errore in manual.c' }
$objs += "$out\manual.obj"

& "$bin\link.exe" /nologo /SUBSYSTEM:EFI_APPLICATION /ENTRY:efi_main /NODEFAULTLIB "/OUT:$out\BOOTX64.EFI" $objs
if ($LASTEXITCODE) { throw 'Errore nel link' }

python -I "$root\tools\mkimage.py" "$out\BOOTX64.EFI" "$out\tiglio.img"
if ($LASTEXITCODE) { throw 'Errore nella creazione del disco' }
