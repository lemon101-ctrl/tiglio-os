# Compila e avvia Tiglio OS in una macchina virtuale VirtualBox chiamata "TiglioOS"
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
& "$root\build.ps1"

$vbox = "$env:ProgramFiles\Oracle\VirtualBox\VBoxManage.exe"
$vm = 'TiglioOS'
$disk = "$root\build\tiglio.vdi"

function Invoke-VBox { & $vbox @args; if ($LASTEXITCODE) { throw "VBoxManage ha fallito: $args" } }

$exists = (& $vbox list vms) -match "^`"$vm`""
if (-not $exists) {
    Invoke-VBox createvm --name $vm --ostype Other_64 --basefolder "$root\build\vm" --register
    Invoke-VBox modifyvm $vm --firmware efi --memory 1024 --vram 32 --graphicscontroller vmsvga --ioapic on --mouse ps2 --keyboard ps2 --nic1 none
    Invoke-VBox storagectl $vm --name SATA --add sata --portcount 1
} else {
    if ((& $vbox list runningvms) -match "^`"$vm`"") { Invoke-VBox controlvm $vm poweroff; Start-Sleep 2 }
    if ((& $vbox showvminfo $vm --machinereadable) -match 'tiglio\.vdi') {
        Invoke-VBox storageattach $vm --storagectl SATA --port 0 --device 0 --medium none
        Invoke-VBox closemedium disk $disk --delete
    }
}
if (Test-Path $disk) { Remove-Item $disk }
Invoke-VBox convertfromraw "$root\build\tiglio.img" $disk --format VDI
Invoke-VBox storageattach $vm --storagectl SATA --port 0 --device 0 --type hdd --medium $disk
# Il browser apre siti moderni con script di molti MB: almeno 1 GB di memoria
$mem = (& $vbox showvminfo $vm --machinereadable | Select-String '^memory=(\d+)').Matches
if ($mem -and [int]$mem[0].Groups[1].Value -lt 1024) { Invoke-VBox modifyvm $vm --memory 1024 }
# Scheda di rete virtuale Intel, collegata alla rete del PC tramite NAT
Invoke-VBox modifyvm $vm --nic1 nat --nictype1 82540EM
# Scheda audio Intel HD Audio, collegata alle casse del PC
Invoke-VBox modifyvm $vm --audio-controller hda --audio-enabled on --audio-out on

# Disco dati: creato una volta sola e mai cancellato dalle ricompilazioni
$data = "$root\build\data.vdi"
if (-not ((& $vbox showvminfo $vm --machinereadable) -match '^storagecontrollername\d+="IDE"')) {
    Invoke-VBox storagectl $vm --name IDE --add ide
}
# 512 MB: cartelle, file grandi e spazio per gli aggiornamenti (dalla 0.14). Un disco piu' piccolo
# di una versione vecchia si allarga: i file restano dove sono, Tiglio li porta nelle cartelle da solo.
if (-not (Test-Path $data)) { Invoke-VBox createmedium disk --filename $data --size 512 }
elseif ((& $vbox showmediuminfo disk $data) -match '^Capacity:\s+(\d+) MBytes' -and [int]$Matches[1] -lt 512) {
    Invoke-VBox modifymedium disk $data --resize 512
}
Invoke-VBox storageattach $vm --storagectl IDE --port 0 --device 0 --type hdd --medium $data
Invoke-VBox startvm $vm --type $(if ($args -contains '-headless') { 'headless' } else { 'gui' })
