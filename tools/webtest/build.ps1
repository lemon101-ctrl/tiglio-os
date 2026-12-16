# Compila il banco di prova del browser (serve Visual Studio con gli strumenti C++).
$here = $PSScriptRoot
$src = Join-Path $here '..\..\src'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$cl = & $vswhere -all -products * -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe' | Select-Object -Last 1
$vc = $cl; foreach ($i in 1..7) { $vc = Split-Path $vc }
cmd /c "`"$vc\Auxiliary\Build\vcvars64.bat`" >nul && cl /nologo /O2 /w /D_CRT_SECURE_NO_WARNINGS /DWEBTEST `"/I$src`" `"/Fo$here\\`" `"/Fe$here\browse.exe`" `"$here\browse.c`" `"$src\html.c`" `"$src\css.c`" `"$src\layout.c`" `"$here\..\..\build\art.c`""
