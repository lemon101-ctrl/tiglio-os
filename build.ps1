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

$objs = @("$out\isr.obj", "$out\user.obj")
foreach ($name in 'boot', 'hw', 'gfx', 'lib', 'disk', 'mem', 'paging', 'task', 'semi', 'icons', 'pci', 'net', 'web', 'tig', 'kernel') {
    & $cl /nologo /c /O2 /GS- /Gs1000000 /Zl /W3 "/Fo$out\$name.obj" "$root\src\$name.c"
    if ($LASTEXITCODE) { throw "Errore in $name.c" }
    $objs += "$out\$name.obj"
}

& "$bin\link.exe" /nologo /SUBSYSTEM:EFI_APPLICATION /ENTRY:efi_main /NODEFAULTLIB "/OUT:$out\BOOTX64.EFI" $objs
if ($LASTEXITCODE) { throw 'Errore nel link' }

python -I "$root\tools\mkimage.py" "$out\BOOTX64.EFI" "$out\tiglio.img"
if ($LASTEXITCODE) { throw 'Errore nella creazione del disco' }
