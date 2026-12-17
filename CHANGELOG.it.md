# Novità di Tiglio OS

[English](CHANGELOG.md) · [La storia con le foto](docs/HISTORY.it.md)

Ogni versione, dalla prima. Le più nuove sono in alto.

## 0.16 — 17 dicembre 2026

**Tiglio Web: un browser molto più completo.** Non è ancora Chrome: le grandi app web come Reddit, Twitch e YouTube non finiscono di partire. Però molti più siti ora si aprono e si vedono bene.

**Trovare e scaricare i siti**
- Un risolutore di nomi nuovo: tiene ogni risposta per il tempo che il sito permette, prova il server della rete e poi 1.1.1.1 e 8.8.8.8, ritenta ogni 0,7 secondi e ricorda i nomi che non esistono.
- Le pagine arrivano compresse (gzip o deflate), con da 3 a 5 volte meno byte da scaricare.
- Una finestra TCP più grande: fino a 256 KB possono essere in viaggio insieme.
- Lo scaricamento finisce appena la risposta è arrivata tutta. Prima il browser aspettava 30 secondi di silenzio dopo molti file.
- Se la rete interrompe una pagina, si vede comunque la parte arrivata.
- Le pagine possono pesare fino a 12 MB (prima 768 KB). Gli script possono usare fino a 384 MB di memoria e la macchina virtuale ora ha 1 GB.

**Impaginazione**
- `position: absolute` e `relative` con `top`, `right`, `bottom`, `left` e `inset`. Prima gli elementi posizionati venivano semplicemente nascosti.
- Sfondi e velature grandi restano dietro al testo.
- I testi pensati solo per i lettori di schermo restano nascosti.
- Ora valgono le regole come `:not(:focus)`.
- Sui siti lenti la pagina compare mentre arrivano gli ultimi fogli di stile.

**JavaScript e DOM**
- Ora girano gli script aggiunti dalla pagina stessa: classici e moduli, anche con indirizzi `blob:` e `data:`.
- Custom elements e Shadow DOM.
- Un motore dei selettori completo: `:has`, `:is`, `:where`, `:not` con liste, i selettori `nth-` e tutti gli operatori sugli attributi.
- `Intl` per numeri, date, plurali, tempi relativi, elenchi e ordinamento.
- `history.pushState` e `replaceState`.
- Moduli inviati con POST, `requestSubmit` e `form.elements`.
- `TreeWalker` e `NodeFilter`.
- `IntersectionObserver` con le misure.
- `<script>`, `<style>` e `<iframe>` fanno parte del DOM della pagina, come negli altri browser.
- Nuovi anche: `Window`, `CDATASection`, `document.createEvent` con i vecchi metodi `init…Event`, una cinquantina di classi `HTML…Element` e `performance.timing`.

**Provato in questa versione:** Wikipedia, DuckDuckGo, Hacker News, GitHub, Amazon, la Repubblica ed example.com funzionano. Google mostra la sua pagina del consenso. Reddit supera il suo controllo JavaScript, ma la pagina resta vuota. Twitch e YouTube non finiscono di partire.

## 0.15 — 16 dicembre 2026

Correzioni agli aggiornamenti automatici, trovate provando un aggiornamento vero da GitHub.
- Funzionano gli indirizzi di download lunghi: GitHub manda i file delle release a link firmati di circa 900 caratteri e la 0.14 ne accettava solo 640. **La 0.14 non riesce ad aggiornarsi da sola: scarica la 0.15 a mano una volta**, poi gli aggiornamenti sono automatici.
- Un aggiornamento installato resta in uso a ogni riavvio, non solo al primo. Il caricatore conta i tentativi e il sistema li azzera a ogni avvio riuscito, quindi tre avvii falliti di fila riportano comunque alla versione di prima.

## 0.14 — 16 dicembre 2026

**Aggiornamenti automatici**
- Tiglio controlla da solo se c'è una versione nuova (mezzo minuto dopo l'accensione, poi ogni 6 ore) leggendo `update.txt` dall'ultima release su GitHub.
- Scarica il sistema in sottofondo a pezzi da 640 KB e controlla l'impronta SHA-256 di ogni pezzo e del file intero. La barra in alto mostra la percentuale.
- Al riavvio il caricatore controlla di nuovo l'impronta e avvia la versione nuova. Se non riesce a partire per tre volte, resta quella di prima.
- Impostazioni › Sistema: "Aggiornamenti automatici" (attivi o spenti) e "Controlla ora". Non si invia nessun dato: si scaricano solo file pubblici.

**Avvio cinematico**
- Schermata d'avvio nuova: la foglia di tiglio si accende nel buio, le lettere di TIGLIO compaiono una per volta e la barra segue i passi veri dell'avvio (memoria, disco, rete, audio…).
- Allo spegnimento compaiono "Arrivederci" o "Riavvio…".
- Logo nuovo: una foglia di tiglio disegnata con le sue nervature.

**Un file system vero, con cartelle**
- TFS2: 1024 file, cartelle annidate, nomi lunghi fino a 95 caratteri, file fino a 8 MB e data di modifica. Ogni salvataggio scrive prima i dati nuovi e solo dopo la tabella (copy-on-write), così un'interruzione non rovina niente.
- Cartelle pronte: Documenti, Immagini, Musica, Progetti, Download, Sistema.
- Il disco dati passa da 8 a 512 MB. I dischi vecchi si allargano da soli e i file passano nelle cartelle giuste.
- Comandi nuovi nel terminale: `ls CARTELLA`, `mkdir`, `mv`, `cp`, `open PERCORSO`.

**App con nomi Tiglio e interfaccia nuova**
- Tutte le app di sistema si chiamano Tiglio X: Tiglio Terminale, Tiglio Note, Tiglio Disegno, Tiglio File, Tiglio Impostazioni, Tiglio Web, Tiglio Code, Tiglio Store, Tiglio Info.
- Una finestra Apri/Salva unica per tutte le app, con luoghi, cartelle e nome del file.
- **Tiglio File**: barra laterale, percorso, ricerca, colonne (nome, tipo, dimensione, modifica), apri, rinomina, copia, taglia, incolla, elimina, nuova cartella e spazio usato.
- **Tiglio Note**: Nuovo, Apri, Salva, Salva come; selezione, annulla, numeri di riga e parole; salvataggio automatico.
- **Tiglio Disegno**: matita, pennello, gomma, linea, rettangolo, ellisse e riempimento; 16 colori, 4 spessori, annulla; salva e apre le immagini.
- **Tiglio Info**: logo, versione, memoria, schermo, disco e rete.
- Barra in alto e dock nuovi; barre di caricamento con sfumatura e riflesso animato.

**Tiglio Code, un ambiente di sviluppo**
- Tolte le lezioni a livelli. Al loro posto c'è un ambiente di sviluppo come quelli veri: cartelle del progetto, schede, colori della sintassi, completamento (Ctrl+Spazio), errori sottolineati mentre scrivi, pannello Problemi, uscita del programma e schermo 96×60.
- Funziona con Semi e con JavaScript. F9 esegue, Ctrl+S salva, e i file si salvano anche da soli.
- Rientro automatico, `fine` che torna da solo al livello giusto, Backspace che toglie un livello di rientro.
- Manuale completo dentro l'app (F12), in italiano e in inglese: 15 capitoli sul linguaggio, sugli errori, sulla compilazione e su JavaScript, più un riferimento rapido.

**Browser (tra la 0.13 e la 0.14)**
- JavaScript con QuickJS-ng, cookie e moduli, fetch, XMLHttpRequest, moduli JS, canvas 2D, WebSocket e Worker.
- Le pagine si adattano a ogni sito e a ogni misura della finestra: griglie con aree, media query, selettori per attributo, variabili CSS, font serif e corsivo.
- Font per tutti gli alfabeti.

## 0.13 — 16 dicembre 2026
- Driver audio HD Audio con DMA, volume, suono di prova e notifiche con suono.
- Nuove chiamate per le app: audio, appunti, canzoni e notifiche.
- App Codice: colori della sintassi, suggerimenti con Tab, rientro automatico, aiuto sui comandi.
- Store: ci si muove con le frecce; Tiglio Music in evidenza.

## 0.12 — 15 dicembre 2026
- Finestre con riduci, schermo intero e chiudi; doppio clic sul titolo, F11 e F10.
- Notifiche con campanella, cronologia e Non disturbare.
- Menu Tiglio: blocca lo schermo, riavvia, spegni.
- Tiglio Defender: firme, comportamenti sospetti, .tig rovinati, protezione in tempo reale e scansione di tutti i file.
- Comando `get` (anche `curl` e `wget`) per scaricare i file.
- Convertitore da .exe x86-64 a .tig, con le funzioni base di Windows.
- Impostazioni nuove, con sezioni, tema scuro, colore, orologio 12/24 ore e tastiera.

## 0.11 — 15 dicembre 2026
- Store online: le app si scaricano da GitHub e si controlla la loro impronta.
- Kit per scrivere app in C e programmi grandi.
- Browser con un motore di impaginazione vero (cascata CSS, flex, griglie, tabelle, float), immagini e stili, download dei file, barra di avanzamento reale.

## 0.10 — 14 dicembre 2026
- Interfaccia ridisegnata: grafica con bordi morbidi, dock, finestre con ombre, schermata di benvenuto.
- App Codice con lezioni a livelli (sostituite dall'IDE nella 0.14).
- Store e browser nuovi.

## 0.9 — 14 dicembre 2026
- Schede nel browser.
- Tiglio Store con 12 app.
- Tastiera e tempo per i programmi .tig.

## 0.8 — 14 dicembre 2026
- Browser con ricerca e HTTPS (BearSSL), titoli evidenziati e link cliccabili.
- Compilatore .tig.
- Prima accensione guidata, italiano e inglese.

## 0.7 — 14 dicembre 2026
- Rete via cavo (Intel e1000), riconoscimento dei dispositivi PCI, `ping`.
- Note legali.

## 0.6 — 14 dicembre 2026
- Icone sul desktop, gestore dei file, impostazioni, piano dei lavori (roadmap).

## 0.5 — 14 dicembre 2026
- Linguaggio Semi, editor di file, tastiera italiana e guida dentro il sistema.

## 0.4 — 14 dicembre 2026
- I programmi girano in ring 3, ognuno con le sue tabelle di pagine.

## 0.3 — 14 dicembre 2026
- Allocatore di memoria del kernel e multitasking preemptive.

## 0.2 — 14 dicembre 2026
- I file si salvano su un disco dati ATA e restano dopo il riavvio.

## 0.1 — 14 dicembre 2026
- Primo prototipo che si avvia: UEFI, x86-64, schermo grafico, terminale, Note, Disegno, Info.
