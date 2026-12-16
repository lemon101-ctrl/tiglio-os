# Manuale di Tiglio Code

Tiglio Code è l'ambiente di sviluppo di Tiglio OS. Qui trovi tutto: come è fatta l'app, il linguaggio **Semi** riga per riga, come il tuo programma diventa codice macchina, JavaScript, gli errori e come risolverli. Non ci sono lezioni a livelli: è un manuale da consultare quando serve, come quelli dei linguaggi veri.

Usa l'indice a sinistra per saltare a un capitolo. La rotella del mouse scorre il testo. **F12** o il pulsante **Manuale** apre e chiude questa pagina.

## 1. L'app in breve

La finestra di Tiglio Code ha sei parti.

- **Barra degli strumenti**, in alto: Esegui, Ferma, Salva, Apri e Manuale.
- **Esplora**, a sinistra: le cartelle e i file del tuo progetto. Parte dalla cartella `Progetti`. Un clic su una cartella la apre o la chiude, un clic su un file lo apre in una scheda.
- **Schede**: ogni file aperto ha la sua. Il pallino dorato vuol dire che ci sono modifiche non ancora salvate. La X chiude la scheda (e salva).
- **Editor**: il testo con i numeri di riga, i colori della sintassi, la riga del cursore evidenziata e il completamento.
- **Pannello in basso**: USCITA (quello che scrive il programma), PROBLEMI (gli errori trovati mentre scrivi) e lo schermo 96 × 60 dei programmi Semi.
- **Barra di stato**, viola: il linguaggio del file, la riga e la colonna del cursore, se il file è salvato e dove si trova.

### Salvare

Ctrl+S salva subito. Tiglio Code salva anche da solo: un secondo e mezzo dopo che hai smesso di scrivere, quando esegui un programma, quando chiudi una scheda o spegni il computer. I file stanno sul disco dati, nella cartella che vedi nella barra di stato: li ritrovi anche in Tiglio File e nel Terminale (`ls Progetti`).

### Creare file e cartelle

Il **+** in Esplora crea un file nuovo, l'icona a cartella crea una cartella. Il nuovo elemento va nella cartella selezionata nell'albero (o in `Progetti`). L'estensione decide il linguaggio:

- `.semi` è un programma Semi;
- `.js` è JavaScript;
- tutto il resto (`.txt`, `.md`...) è testo semplice.

Se scrivi un nome senza estensione, Tiglio Code aggiunge `.semi`.

### Scorciatoie da tastiera

- **F9** esegue il file aperto.
- **Esc** ferma il programma in esecuzione, oppure chiude i suggerimenti.
- **Ctrl+S** salva, **Ctrl+O** apre un file, **Ctrl+N** crea un file.
- **Ctrl+Spazio** mostra i suggerimenti anche senza aver scritto niente.
- **Tab** o **Invio** accettano il suggerimento scelto, le frecce su e giù scelgono.
- **Ctrl+Z** annulla, **Ctrl+A** seleziona tutto.
- **Ctrl+C**, **Ctrl+X**, **Ctrl+V** copiano, tagliano e incollano. Senza selezione copiano tutto il file.
- **Maiuscolo + frecce** seleziona. Si seleziona anche trascinando col mouse.
- **Home** va all'inizio del testo della riga (premuto di nuovo, all'inizio vero), **Fine** alla fine.
- **PagSu** e **PagGiù** scorrono di una schermata.
- **F12** apre il manuale.

### Il completamento

Mentre scrivi, Tiglio Code propone le parole che possono continuare quella che stai scrivendo: i comandi del linguaggio, con una spiegazione breve, e le parole che hai già usato nel file. Il quadratino colorato dice da dove viene il suggerimento: viola per Semi, azzurro per JavaScript, grigio per le parole del tuo file.

### I problemi mentre scrivi

Per i file `.semi`, Tiglio Code compila il programma in silenzio ogni volta che ti fermi un attimo. Se c'è un errore, la riga viene segnata con un punto rosso e una linea, e il pannello PROBLEMI dice cosa non va. Un clic sul problema porta il cursore su quella riga. Così vedi gli errori prima ancora di premere Esegui.

## 2. Il primo programma

Crea un file con il **+**, chiamalo `ciao.semi` e scrivi:

    scrivi Ciao, mondo!

Premi **F9**. Nell'USCITA compare `Ciao, mondo!`. Hai appena scritto, compilato ed eseguito un programma vero: Tiglio Code ha trasformato quella riga in istruzioni x86-64 e il processore le ha eseguite in modalità utente, separate dal resto del sistema.

Ora prova a disegnare:

    pulisci
    colore 3
    rettangolo 10 10 30 20

Lo schermo in basso a destra mostra un rettangolo rosso. Le righe vengono eseguite una dopo l'altra, dall'alto in basso.

## 3. Come è fatto un programma Semi

Semi è un linguaggio piccolo, pensato per essere letto ad alta voce. Le regole sono poche e sempre le stesse.

- **Un comando per riga.** La prima parola dice cosa fare, le altre sono i suoi valori.
- **Le parole sono separate da spazi.** Uno o più, non importa. Gli spazi all'inizio della riga non contano: servono solo a rendere leggibile il programma (vedi i blocchi).
- **Una riga che comincia con `#` è un commento**: il computer la salta. Usala per spiegare cosa fa il programma.
- **Le righe vuote vanno bene.**
- **Ogni comando ha un nome italiano e uno inglese.** `ripeti` e `repeat` sono lo stesso comando; puoi anche mescolarli. In questo manuale usiamo l'italiano e il nome inglese è sempre tra parentesi.

Esempio con commenti:

    # disegna una bandiera
    pulisci
    colore 4
    rettangolo 10 10 20 30
    colore 1
    rettangolo 30 10 20 30
    colore 3
    rettangolo 50 10 20 30

Attenzione: il commento deve stare su una riga sua. Dopo `scrivi`, il resto della riga viene scritto così com'è, anche un `#`.

## 4. Numeri e variabili

### Le variabili

Le variabili sono le 26 lettere minuscole, da `a` a `z`. Ognuna contiene un numero intero e all'inizio vale 0. Non serve dichiararle: basta usarle.

    a = 5
    b = a
    mostra b

`mostra` (show) scrive nell'USCITA il numero contenuto in una variabile, quindi qui compare `5`.

### Le operazioni

Una riga di calcolo ha sempre questa forma:

    variabile = valore
    variabile = valore operazione valore

Il valore può essere un numero o una variabile. Le operazioni sono:

- `+` somma: `a = b + 2`
- `-` sottrazione: `a = a - 1`
- `*` moltiplicazione: `c = a * b`
- `/` divisione intera: `7 / 2` fa `3`, la parte dopo la virgola sparisce
- `%` resto della divisione: `7 % 2` fa `1`

Su una riga c'è **una sola operazione**. Per calcolare `a + b * 2` lo spezzi in due righe:

    t = b * 2
    a = a + t

Gli spazi intorno a `=` e all'operazione sono obbligatori: `a=1` non funziona, `a = 1` sì.

### I numeri

- I numeri si scrivono con le sole cifre, fino a 9 cifre: da `0` a `999999999`.
- I calcoli però usano numeri interi a 64 bit, quindi i risultati possono diventare molto più grandi.
- Non si può scrivere un numero negativo direttamente. Per avere -1 scrivi `u = 0 - 1`. Da lì in poi `u` vale -1 e funziona in tutti i calcoli e confronti.
- Non ci sono numeri con la virgola. Per lavorare con i decimali moltiplica: per dire 2,5 usa 25 e ricordati che è in decimi.
- Dividere per zero ferma il programma con un errore della CPU, che compare nell'USCITA.

### Il codice di un tasto

Scrivere una lettera tra apici, come `'w'`, dà il codice di quel tasto (119 per `w`). Serve con `tasto`:

    se k = 'w'
    y = y - 1
    fine

## 5. Scrivere nell'uscita

### scrivi (print)

    scrivi Buongiorno a tutti

`scrivi` copia nell'USCITA tutto quello che segue sulla riga, così com'è, fino a 60 caratteri. Non servono virgolette: se le metti, vengono scritte anche loro. Un programma può contenere al massimo 24 comandi `scrivi`.

### mostra (show)

    mostra a

`mostra` scrive il valore di una variabile o di un numero. Per scrivere un testo e un numero usa due righe:

    scrivi Punteggio:
    mostra p

## 6. Decidere: se ... fine

Il blocco `se` (if) esegue le righe al suo interno **solo se** il confronto è vero. Il blocco finisce con `fine` (end).

    se a > 10
    scrivi a e' grande
    fine

Il confronto è sempre `valore segno valore`, con gli spazi:

- `<` minore: `se a < b`
- `>` maggiore: `se a > 3`
- `=` uguale: `se k = 'q'`
- `!=` diverso: `se c != 1`

Per dire "minore o uguale" usa il numero dopo: `a <= 5` diventa `se a < 6`.

### Annidare i blocchi

Dentro un blocco puoi mettere altri blocchi, fino a 8 livelli. Rientrare le righe con gli spazi aiuta a leggere (Tiglio Code lo fa da solo quando vai a capo dopo `se`, `ripeti` e `sempre`):

    se a > 0
        se b > 0
            scrivi tutti e due positivi
        fine
    fine

### E "altrimenti"?

Semi non ha `altrimenti`. Si ottiene con due blocchi con il confronto opposto:

    se v > 9
        scrivi hai vinto
    fine
    se v < 10
        scrivi riprova
    fine

Attenzione se il primo blocco cambia la variabile confrontata: in quel caso salva prima il risultato in un'altra variabile.

## 7. Ripetere

### ripeti (repeat)

    ripeti 5
        scrivi ciao
    fine

Esegue il blocco il numero di volte indicato. Il numero può essere una variabile: `ripeti n`. Se vale 0 o meno, il blocco viene saltato. Il conteggio viene deciso all'inizio: cambiare `n` dentro il blocco non cambia quante volte si ripete.

Semi non ha una variabile contatore automatica: se ti serve, usa una tua variabile.

    i = 0
    ripeti 10
        mostra i
        i = i + 1
    fine

### sempre (forever)

    sempre
        tasto k
        se k = 'q'
            esci
        fine
    fine

Ripete per sempre. Si esce con `esci` (quit), oppure premendo **Esc**, che ferma il programma. `sempre` è il cuore di ogni gioco: leggi i tasti, muovi, disegna, aspetta, e ricomincia.

### esci (quit)

Ferma il programma subito, ovunque si trovi.

### Cicli dentro cicli

    y = 0
    ripeti 6
        x = 0
        ripeti 8
            colore 3
            rettangolo x y 10 8
            x = x + 12
        fine
        y = y + 10
    fine

## 8. Lo schermo

### Coordinate

Lo schermo dei programmi è largo **96** punti e alto **60**. Il punto `0 0` è in alto a sinistra; `x` cresce verso destra, `y` verso il basso. L'ultimo punto in basso a destra è `95 59`. Quello che esce dallo schermo viene semplicemente tagliato: disegnare fuori non è un errore.

### I colori

`colore N` (color) sceglie il colore per i disegni che seguono:

- `1` bianco
- `2` nero (è il colore di partenza)
- `3` rosso
- `4` verde
- `5` blu
- `6` giallo

### I comandi per disegnare

- `pulisci` (clear) colora tutto lo schermo di bianco.
- `punto x y` (point) colora un punto.
- `rettangolo x y largo alto` (rect) disegna un rettangolo pieno con l'angolo in alto a sinistra in `x y`.
- `numero x y v` (number) scrive il numero `v` con cifre grandi (6 × 10 punti l'una) su uno sfondo bianco.
- `guarda c x y` (look) mette in `c` il colore del punto `x y` (da 1 a 6), oppure 0 se il punto è fuori dallo schermo. Serve per sapere se hai toccato qualcosa.

### Quando appare il disegno

Il programma disegna su uno schermo nascosto. Lo schermo che vedi viene aggiornato quando il programma esegue `aspetta`, `tasto` oppure quando finisce. Così i disegni non sfarfallano: in un gioco prima disegni tutto, poi `aspetta`, e il fotogramma compare intero.

## 9. Tastiera, tempo e caso

### tasto (key)

    tasto k

Mette in `k` il codice dell'ultimo tasto premuto, oppure 0 se nessun tasto è stato premuto dall'ultima volta. Ogni pressione viene letta una volta sola. Mentre un programma è in esecuzione, i tasti vanno a lui (tranne Esc, che lo ferma).

Le frecce su e giù arrivano come `'w'` e `'s'`.

### aspetta (wait)

    aspetta 10

Fa una pausa in centesimi di secondo: `aspetta 100` è un secondo. Mostra anche il disegno. Un gioco che gira a circa 20 fotogrammi al secondo usa `aspetta 5`.

### caso (random)

    caso r 6

Mette in `r` un numero a caso da 0 a 5 (cioè da 0 al numero meno uno). Per un dado da 1 a 6:

    caso d 6
    d = d + 1

## 10. Programmi completi

### Una scala di colori

    pulisci
    x = 4
    c = 2
    ripeti 10
        colore c
        y = x / 2
        rettangolo x y 8 8
        x = x + 8
        c = c + 1
        se c > 6
            c = 2
        fine
    fine
    scrivi Disegno pronto

### Una palla che rimbalza

    x = 10
    y = 10
    a = 1
    b = 1
    sempre
        pulisci
        colore 5
        rettangolo x y 4 4
        x = x + a
        y = y + b
        se x > 91
            a = 0 - 1
        fine
        se x < 1
            a = 1
        fine
        se y > 55
            b = 0 - 1
        fine
        se y < 1
            b = 1
        fine
        aspetta 3
    fine

### Un quadrato da muovere con i tasti

    x = 46
    y = 28
    sempre
        tasto k
        se k = 'a'
            x = x - 2
        fine
        se k = 'd'
            x = x + 2
        fine
        se k = 'w'
            y = y - 2
        fine
        se k = 's'
            y = y + 2
        fine
        se k = 'q'
            esci
        fine
        pulisci
        colore 4
        rettangolo x y 4 4
        aspetta 2
    fine

### Contare i punti

    p = 0
    ripeti 20
        caso r 10
        se r = 7
            p = p + 1
        fine
    fine
    scrivi Volte che e' uscito il 7:
    mostra p

### Un gioco di riflessi

    pulisci
    scrivi Premi un tasto quando diventa verde
    caso w 200
    w = w + 100
    aspetta w
    colore 4
    rettangolo 0 0 96 60
    t = 0
    sempre
        tasto k
        se k != 0
            scrivi Tempo in centesimi:
            mostra t
            esci
        fine
        t = t + 1
        aspetta 1
    fine

## 11. Gli errori

Quando il compilatore trova un errore lo scrive così: `Compilatore, riga 7: non capisco`. In Tiglio Code lo vedi già mentre scrivi, nel pannello PROBLEMI. Ecco cosa vogliono dire i messaggi.

- **non capisco**: la prima parola della riga non è un comando. Controlla come è scritta. Ricorda che le variabili sono lettere singole: `pippo = 1` non funziona.
- **scrivi: a = 1**: una riga che inizia con una variabile deve continuare con ` = ` e un valore. Mancano gli spazi o il valore.
- **manca un valore**: dopo l'operazione non c'è un numero o una variabile valida.
- **operatore sconosciuto**: dopo il primo valore c'è qualcosa che non è `+ - * / %`.
- **mostra cosa?**: manca la variabile dopo `mostra`.
- **quante volte?**: manca il numero dopo `ripeti`.
- **scrivi: se a < 5**: il confronto dopo `se` è incompleto.
- **confronto: < > = !=**: il segno del confronto non è uno di questi.
- **fine di troppo**: c'è un `fine` che non chiude niente.
- **manca fine**: un blocco `se`, `ripeti` o `sempre` non è stato chiuso. Il numero di riga indica la fine del programma: cerca il blocco aperto.
- **troppi blocchi annidati**: più di 8 blocchi uno dentro l'altro.
- **troppi scrivi**: più di 24 comandi `scrivi` in un programma.
- **manca la variabile**: `tasto`, `caso` e `guarda` vogliono prima una lettera dove mettere il risultato.
- **scrivi: caso r 6**, **scrivi: guarda c x y**, **scrivi: numero x y v**, **scrivi: punto x y**, **rettangolo x y l a**: mancano dei valori al comando.
- **colore da 1 a 6**: manca il colore.
- **programma troppo grande**: il codice macchina supera i 2 KB circa. Accorcia il programma o dividilo.

### Errori mentre il programma gira

Alcuni problemi si vedono solo eseguendo. **Fermato: errore CPU** vuol dire che il processore ha fermato il programma: di solito è una divisione per zero. Un programma che non finisce mai (un `sempre` senza `esci`) si ferma con **Esc** o con il pulsante **Ferma**.

## 12. Come funziona dentro

Questa parte spiega cosa succede quando premi Esegui. Non serve per programmare, ma è il bello di avere un sistema scritto da zero: puoi vedere tutto.

### Dal testo al codice macchina

Semi non è interpretato: è **compilato**. Il compilatore (`src/tig.c`) legge il programma riga per riga e per ogni comando scrive direttamente istruzioni x86-64, i byte che il processore esegue.

- Le 26 variabili stanno in una pagina di memoria del programma; il registro `r15` punta all'inizio, e la variabile `a` è a `r15 + 0`, `b` a `r15 + 8` e così via.
- `a = b + 2` diventa: carica `b` in `rax`, metti 2 in `rcx`, `add rax, rcx`, salva `rax` in `a`.
- `se a < 5` diventa un confronto (`cmp`) seguito da un salto condizionato che porta dopo il `fine` se il confronto è falso.
- `ripeti` usa un contatore nascosto per ogni livello di blocco: lo decrementa a ogni giro e salta indietro.
- I comandi che parlano con il sistema (scrivere, disegnare, leggere i tasti) diventano **chiamate di sistema**: il programma mette i valori nei registri e usa l'istruzione `int 0x80`. Il kernel fa il lavoro e torna al programma.

### Il file .tig

Il risultato è un file `.tig`: i 4 byte `TIG1`, la lunghezza del codice e il codice. Dal Terminale puoi crearlo con `build nome.semi` e poi eseguirlo con `run nome.tig`.

### Isolato dal sistema

Il programma gira nel **ring 3**, il livello del processore con meno permessi, con la sua memoria e la sua pila. Non può leggere o scrivere la memoria del kernel né i tuoi file: può solo chiedere al kernel le poche cose previste dalle chiamate di sistema. Se fa qualcosa di vietato, il processore lo ferma e il resto del sistema continua. Prima di partire, ogni programma passa anche da **Tiglio Defender**.

## 13. JavaScript

I file `.js` si eseguono con QuickJS, lo stesso motore JavaScript del browser di Tiglio. È JavaScript moderno (ES2023): `let` e `const`, funzioni freccia, classi, `async`/`await`, array e oggetti, `JSON`, `Math` e il resto della libreria standard.

    function fattoriale(n) {
        return n <= 1 ? 1 : n * fattoriale(n - 1);
    }
    for (let i = 1; i <= 5; i++) {
        console.log(i, fattoriale(i));
    }

- `console.log(...)` scrive nell'USCITA.
- Il valore dell'ultima espressione del file compare in giallo alla fine.
- Gli errori (per esempio `ReferenceError`) compaiono in rosso.
- Per sicurezza ogni esecuzione ha un tempo massimo: un ciclo infinito viene interrotto e il sistema resta reattivo.
- Il JavaScript di Tiglio Code non può toccare i tuoi file né la rete: è un posto sicuro per provare.

Il completamento conosce le parole chiave e le funzioni più usate (`console.log`, `Math.floor`, `JSON.stringify`, i metodi degli array...).

## 14. Riferimento rapido di Semi

### Calcoli

- `a = 5` mette un valore in una variabile.
- `a = b + c` con `+ - * / %`, una operazione per riga.
- `'x'` è il codice del tasto x.

### Uscita

- `scrivi testo` (print): il resto della riga, massimo 60 caratteri.
- `mostra a` (show): il valore di una variabile.

### Blocchi

- `se a < b` ... `fine` (if ... end) con `< > = !=`.
- `ripeti n` ... `fine` (repeat ... end).
- `sempre` ... `fine` (forever ... end).
- `esci` (quit).

### Schermo 96 × 60

- `pulisci` (clear).
- `colore n` (color): 1 bianco, 2 nero, 3 rosso, 4 verde, 5 blu, 6 giallo.
- `punto x y` (point).
- `rettangolo x y l a` (rect).
- `numero x y v` (number).
- `guarda c x y` (look).

### Tastiera, tempo e caso

- `tasto k` (key): 0 se nessun tasto.
- `aspetta n` (wait): centesimi di secondo, mostra il disegno.
- `caso r n` (random): da 0 a n - 1.

### Limiti

- 26 variabili intere a 64 bit, da `a` a `z`.
- Numeri scritti fino a 9 cifre; negativi con `0 - n`.
- 8 blocchi uno dentro l'altro, 24 `scrivi`, circa 2 KB di codice macchina.

## 15. Domande frequenti

### Dove sono i miei file?

Nella cartella `Progetti` del disco dati, o dove li hai creati. Li vedi in Tiglio File, e dal Terminale con `ls Progetti`. Se il computer non ha un disco dati, i file restano solo in memoria fino allo spegnimento: la barra di stato e Tiglio Info lo dicono.

### Posso usare le lettere accentate?

Nei commenti e dopo `scrivi` sì. Nei nomi dei comandi e delle variabili no.

### Perché solo 26 variabili?

Perché Semi è fatto per essere imparato in un pomeriggio e tradotto in codice macchina in modo diretto e leggibile. Per programmi più grandi c'è JavaScript.

### Il mio gioco va a scatti

Disegna tutto e poi chiama `aspetta` una volta per giro. Non usare `aspetta` tra un disegno e l'altro dello stesso fotogramma.
