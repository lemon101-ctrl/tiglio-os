# Roadmap di Tiglio OS

Regole fisse: nessun account, nessuna telemetria, nessun server nostro che
raccoglie dati, niente a pagamento, nessuna libreria di terzi nel sistema.

## Tappe

| # | Tappa | Si considera finita quando |
|---|---|---|
| 1 | Scheda di rete (Intel e1000), Ethernet, ARP, IPv4, DHCP, ping | `ping` risponde dalla macchina virtuale |
| 2 | UDP, DNS, TCP, HTTP | si scarica una pagina di prova |
| 3 | Browser di testo, poi schede | legge pagine HTML semplici senza bloccarsi |
| 4 | Formato `.tig` e compilatore di Semi | un programma Semi diventa un eseguibile che gira in ring 3 |
| 5 | TLS e firme digitali | HTTPS e pacchetti verificati |
| 6 | Tiglio Store | installa, disinstalla e reinstalla un'app dal catalogo |
| 7 | App di programmazione con lezioni a livelli | si impara Semi dentro Tiglio |

## Limiti da conoscere

- **Wi-Fi e Bluetooth:** in VirtualBox non esiste un dispositivo Wi-Fi o
  Bluetooth virtuale. La rete virtuale usa la connessione del PC, anche se e'
  Wi-Fi. Sull'hardware vero servono driver e firmware per ogni chip: rimandati.
- **Browser:** un motore scritto da zero leggera' pagine semplici, non i siti
  moderni con molto JavaScript.
- **Ricerca:** non possiamo avere un nostro indice del web. Una ricerca usera'
  un servizio di terzi, che vede le parole cercate: deve essere una scelta
  dell'utente, spiegata in chiaro.
- **Crittografia scritta da noi:** finche' nessuno esterno l'ha controllata,
  non va usata per password o pagamenti.
- **Altri linguaggi:** non si puo' convertire "qualsiasi linguaggio". Gira cio'
  per cui scriviamo un compilatore: prima Semi.

## Store

- Il catalogo e' un repository GitHub separato. Chi vuole pubblicare apre una
  richiesta; entra solo cio' che un amministratore approva.
- Il sistema scarica il catalogo e verifica la firma. Nessun account.
  GitHub vede comunque l'indirizzo IP, secondo le sue regole.
- Solo app gratuite e con sorgente leggibile: un eseguibile chiuso non si puo'
  controllare.
- "TIGLIO" come autore vale solo per le app scritte dal progetto.
- Lo store non si puo' disinstallare; le altre app si' e si possono reinstallare.

## Dati e legge

Non raccogliere dati riduce molto gli obblighi ma non li azzera per forza,
soprattutto per uno store aperto a terzi. Prima di aprirlo al pubblico
conviene chiedere un parere competente.
