# Tiglio OS

Un piccolo sistema operativo scritto da zero. La documentazione completa è in
[inglese](README.md).

![Tiglio OS 0.14: Tiglio Code](docs/history/0.14-code.jpg)

**[Le novità di ogni versione](CHANGELOG.it.md)** · **[Dalla 0.1 a oggi, con le foto](docs/HISTORY.it.md)**

![La 0.1 e la 0.14](docs/history/prima-dopo.jpg)

## Cosa c'è di nuovo (0.14, 0.15 e 0.16)

- Avvio cinematico, con una barra che segue i passi veri dell'avvio.
- Tutte le app si chiamano Tiglio X: Tiglio Terminale, Note, Disegno, File, Impostazioni, Web, Code, Store, Info.
- Un file system vero, con cartelle (Documenti, Immagini, Musica, Progetti, Download), nomi lunghi e file fino a 8 MB. Tutte le app hanno Apri e Salva.
- Tiglio Code: un ambiente di sviluppo per Semi e JavaScript, con cartelle, schede, colori, completamento, errori mentre scrivi e un manuale completo (F12, anche [qui](docs/manual/it.md)).
- Tiglio Web molto più completo (0.16): pagine compresse e scaricate più in fretta, `position: absolute`, script aggiunti dalle pagine, custom elements, Shadow DOM, `Intl`. Wikipedia, GitHub, Amazon e i siti di notizie si aprono; le grandi app come YouTube, Reddit e Twitch non ancora.
- Aggiornamenti automatici: le versioni nuove si scaricano da GitHub, si controllano con SHA-256 e si installano al riavvio. Se una non parte, resta quella di prima. Si spengono in Impostazioni › Sistema.

Al primo avvio scegli lingua, tastiera, cursore e sfondo; poi puoi cambiarli nelle
Impostazioni. Scrivi `help` nel terminale per i comandi.

Per provarlo su Windows (Visual Studio 2022 con C++, Python 3 con Pillow, VirtualBox 7):

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

I file stanno in `build\data.vdi` (512 MB; un disco vecchio da 8 MB si allarga da solo e
tiene i suoi file).

Il browser usa HTTPS (libreria BearSSL) e la ricerca va su DuckDuckGo, che vede cosa
cerchi. Non usarlo per password o pagamenti. Non avviarlo su un PC vero: per ora è provato solo in
VirtualBox. Nessun account, nessun dato raccolto.
