# Tiglio OS

Un piccolo sistema operativo scritto da zero. La documentazione completa è in
[inglese](README.md).

Al primo avvio scegli lingua, tastiera, cursore e sfondo; poi puoi cambiarli nelle
Impostazioni. Scrivi `help` nel terminale per i comandi e `guida` per imparare.

Per provarlo su Windows (Visual Studio 2022 con C++, Python 3, VirtualBox 7):

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

Il browser usa HTTPS (libreria BearSSL) e la ricerca va su DuckDuckGo, che vede cosa
cerchi. Non usarlo per password o pagamenti. Non avviarlo su un PC vero: per ora è provato solo in
VirtualBox.
