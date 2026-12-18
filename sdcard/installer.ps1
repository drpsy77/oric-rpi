# installer.ps1 - Installe l'Oric sur une carte micro-SD (Windows).
# Installs the Oric on a micro-SD card (Windows). Lance par installer.cmd.
#
#   installer.cmd [-cpa] [-lang fr|en] [lettre du lecteur, ex. E]
#
#   -cpa   la Pi demarre sur CP/A au lieu du BASIC / boot CP/A, not BASIC
#
# Meme deroulement que installer.sh. Ne formate jamais : verifie la carte
# (table MBR, premiere partition en FAT32) et dit comment la formater.
# Fichier en ASCII seulement (PowerShell 5 lit sinon les accents de travers).
param([switch]$cpa, [string]$lang = "", [string]$carte = "")
$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Ici = Split-Path -Parent $MyInvocation.MyCommand.Path
$Src = Join-Path $Ici "carte"
if ($lang -eq "") { if ((Get-Culture).TwoLetterISOLanguageName -eq "fr") { $lang = "fr" } else { $lang = "en" } }

# ROM de l'Oric : non fournies, telechargees (empreinte verifiee).
$Roms = @(
  @{ Nom = "basic11b.rom"; Sha = "ed28568574716eef5d7c0fde2568d7a47a6e4b1fbca81daff3be05e45723466d";
     Urls = @("https://raw.githubusercontent.com/jedeoric/basic/afc7101ce65c5a86aebe5844619336721ac99b41/original/basic11b.rom") },
  @{ Nom = "microdis.rom"; Sha = "1b82882eeaddba463e3f89218fd9eb30147345e540bbccf96bf30c14d2e45941";
     Urls = @("https://raw.githubusercontent.com/MiSTer-devel/Oric_MiSTer/c4cf449821b8a3bf2e3538739248ae29d30b8733/rtl/rom/MICRODIS.rom",
              "https://raw.githubusercontent.com/sockitfpga/Oric_Sockit/559dba202f0499e0ad08dabc8c9b03045ccc11f1/rtl/rom/MICRODIS.rom") }
)

function M($fr, $en) { if ($lang -eq "fr") { Write-Host $fr } else { Write-Host $en } }
function T($fr, $en) { if ($lang -eq "fr") { $fr } else { $en } }
function Arret($fr, $en) { M $fr $en; exit 1 }
function Demander($fr, $en, $defaut) {
  $q = T $fr $en
  if ($defaut -ne "") { $q = "$q [$defaut]" }
  $r = Read-Host $q
  if ($r -eq "") { $r = $defaut }
  return $r
}
function Oui($r) { return ($r -match '^(o|oui|y|yes)$') }
function Empreinte($f) { return (Get-FileHash -Algorithm SHA256 -LiteralPath $f).Hash.ToLower() }
function Ecrire($f, $texte) { [IO.File]::WriteAllText($f, $texte, (New-Object Text.ASCIIEncoding)) }   # fins de ligne LF

function ConsigneFormat {
  M "" ""
  M "Pour formater la carte (tout son contenu sera efface) :" "To format the card (everything on it will be erased):"
  M "  1. Installer 'Raspberry Pi Imager' : https://www.raspberrypi.com/software/" "  1. Install 'Raspberry Pi Imager': https://www.raspberrypi.com/software/"
  M "  2. Systeme d'exploitation : 'Effacer' (formater en FAT32)." "  2. Operating system: 'Erase' (format card as FAT32)."
  M "  3. Stockage : la carte micro-SD, puis 'Ecrire'." "  3. Storage: the micro-SD card, then 'Write'."
  M "  4. Retirer la carte, la remettre, relancer installer.cmd." "  4. Remove the card, put it back, run installer.cmd again."
  M "(Windows ne formate pas en FAT32 au-dela de 32 Go ; Imager le fait.)" "(Windows will not format FAT32 above 32 GB; Imager does.)"
}

M "=== Oric sur Raspberry Pi : installation de la carte micro-SD ===" "=== Oric on Raspberry Pi: micro-SD card installation ==="
if (-not (Test-Path (Join-Path $Src "kernel8-32.img"))) {
  Arret "Dossier carte\ absent a cote du script : decompresser toute l'archive." "carte\ folder missing next to the script: unzip the whole archive."
}

# --- Choix de la carte ---
$Systeme = $env:SystemDrive.Substring(0, 1)
if ($carte -eq "") {
  $L = @(Get-Volume | Where-Object { $_.DriveLetter -and $_.DriveType -eq "Removable" })
  if ($L.Count -eq 0) {
    M "Aucune carte amovible trouvee. Inserer la carte micro-SD ; si elle est" "No removable card found. Insert the micro-SD card; if it is"
    M "deja la, donner sa lettre : installer.cmd E" "already there, give its letter: installer.cmd E"
    ConsigneFormat; exit 1
  } elseif ($L.Count -eq 1) {
    $carte = [string]$L[0].DriveLetter
  } else {
    M "Plusieurs cartes :" "Several cards:"
    foreach ($v in $L) { Write-Host ("  {0}:  {1}  {2:N1} Go/GB  {3}" -f $v.DriveLetter, $v.FileSystemLabel, ($v.Size / 1GB), $v.FileSystem) }
    $carte = Demander "Lettre de la carte" "Card letter" ([string]$L[0].DriveLetter)
  }
}
$carte = $carte.Substring(0, 1).ToUpper()
if ($carte -eq $Systeme) { Arret "$carte`: est le disque de Windows." "$carte`: is the Windows disk." }
$Vol = Get-Volume -DriveLetter $carte -ErrorAction SilentlyContinue
if (-not $Vol) { Arret "Lecteur introuvable : $carte`:" "Drive not found: $carte`:" }
$Racine = "$carte`:\"

# --- Format : MBR, premiere partition, FAT32 ---
$Bon = $true
if ($Vol.FileSystem -ne "FAT32") { M "Format de la carte : $($Vol.FileSystem) (il faut FAT32)." "Card format: $($Vol.FileSystem) (FAT32 needed)."; $Bon = $false }
else {
  $Part = Get-Partition -DriveLetter $carte
  $Disque = Get-Disk -Number $Part.DiskNumber
  if ($Disque.PartitionStyle -ne "MBR") { M "Table de partitions : $($Disque.PartitionStyle) (il faut MBR)." "Partition table: $($Disque.PartitionStyle) (MBR needed)."; $Bon = $false }
  elseif ($Part.PartitionNumber -ne 1) { M "Ce n'est pas la premiere partition." "Not the first partition."; $Bon = $false }
}
if (-not $Bon) { ConsigneFormat; exit 1 }
$Cmdline = Join-Path $Racine "cmdline.txt"
if ((Test-Path $Cmdline) -and ((Get-Content $Cmdline -Raw) -match "root=")) {
  M "Cette carte porte un systeme Raspberry Pi OS (Linux) : la formater d'abord." "This card holds Raspberry Pi OS (Linux): format it first."
  ConsigneFormat; exit 1
}
M ("Carte : {0}: ({1}, {2:N1} Go, FAT32, table MBR)" -f $carte, $Vol.FileSystemLabel, ($Vol.Size / 1GB)) ("Card: {0}: ({1}, {2:N1} GB, FAT32, MBR table)" -f $carte, $Vol.FileSystemLabel, ($Vol.Size / 1GB))

# --- Mise a jour ou installation ---
$Garder = $false
$on = T "o" "y"
if ((Test-Path (Join-Path $Racine "kernel8-32.img")) -and (Test-Path (Join-Path $Racine "oric")) -and (Test-Path $Cmdline)) {
  M "L'Oric est deja installe sur cette carte." "The Oric is already installed on this card."
  $Garder = Oui (Demander "Mettre a jour en gardant les reglages (o/n)" "Update and keep the settings (y/n)" $on)
} elseif (-not (Oui (Demander "Installer l'Oric sur cette carte (o/n)" "Install the Oric on this card (y/n)" $on))) {
  Arret "Abandon." "Cancelled."
}

# --- Questions ---
$Reseau = "1"; $Ssid = ""; $Passe = ""; $Pays = ""; $Pc = ""; $Clavier = "2"
if (-not $Garder) {
  $Clavier = Demander "Clavier : 1 = AZERTY (francais), 2 = QWERTY" "Keyboard: 1 = AZERTY (French), 2 = QWERTY" (T "1" "2")
  M "Reseau (modem de LOCI, heure, carte accessible depuis cet ordinateur) :" "Network (LOCI modem, clock, card reachable from this computer):"
  M "  1 = aucun   2 = Wi-Fi   3 = cable Ethernet (Pi 3B+)" "  1 = none    2 = Wi-Fi   3 = Ethernet cable (Pi 3B+)"
  $Reseau = Demander "Choix" "Choice" "1"
  if ($Reseau -eq "2") {
    $Ssid = Demander "Nom du reseau Wi-Fi" "Wi-Fi network name" ""
    $sec = Read-Host -AsSecureString (T "Mot de passe du Wi-Fi (non affiche)" "Wi-Fi password (not shown)")
    $Passe = [Runtime.InteropServices.Marshal]::PtrToStringAuto([Runtime.InteropServices.Marshal]::SecureStringToBSTR($sec))
    if ($Ssid -eq "") { Arret "Nom de reseau vide." "Empty network name." }
    if (("$Ssid$Passe").Contains('"')) { Arret "Guillemets refuses dans le nom ou le mot de passe." "Double quotes are not accepted in the name or password." }
    $p = (Get-Culture).Name; if ($p -match "-([A-Z][A-Z])$") { $p = $Matches[1] } else { $p = "FR" }
    $Pays = Demander "Pays (deux lettres)" "Country (two letters)" $p
  }
  if ($Reseau -eq "2" -or $Reseau -eq "3") {
    M "Carte par le reseau (page web, dossier reseau) : un seul ordinateur autorise," "Card over the network (web page, network folder): one authorised computer,"
    M "sans mot de passe. Son nom ou son adresse, ou 'non'." "no password. Its name or address, or 'no'."
    $Pc = Demander "Ordinateur autorise" "Authorised computer" ($env:COMPUTERNAME.ToLower() + ".local")
    if ($Pc -match '^(non|no|n)$') { $Pc = "" }
  }
}

# --- Copie ---
M "Copie des fichiers..." "Copying files..."
function Copier($de, $vers) {
  $d = Split-Path -Parent $vers
  if (-not (Test-Path $d)) { New-Item -ItemType Directory -Force -Path $d | Out-Null }
  Copy-Item -LiteralPath $de -Destination $vers -Force
}
foreach ($f in Get-ChildItem -LiteralPath $Src -File) {
  $vers = Join-Path $Racine $f.Name
  if ($f.Name -eq "cmdline.txt" -or $f.Name -eq "wpa_supplicant.conf") { continue }   # ecrits plus bas
  if ($f.Name -eq "config.txt" -and $Garder -and (Test-Path $vers)) { continue }
  Copier $f.FullName $vers
}
foreach ($dossier in "firmware", "licences", "oric") {
  $base = Join-Path $Src $dossier
  foreach ($f in Get-ChildItem -LiteralPath $base -File -Recurse) {
    $rel = $dossier + $f.FullName.Substring($base.Length)
    $vers = Join-Path $Racine $rel
    $toujours = ($dossier -ne "oric") -or ($rel -eq "oric\loci\locirom") -or ($rel -eq "oric\loci\LISEZMOI-locirom.md")
    if ($toujours -or -not (Test-Path $vers)) { Copier $f.FullName $vers }   # reglages, disquettes : jamais remplaces
  }
}

# --- ROM de l'Oric ---
$RomOk = $true
M "ROM de l'Oric..." "Oric ROMs..."
foreach ($r in $Roms) {
  $d = Join-Path $Racine ("oric\loci\" + $r.Nom)
  if ((Test-Path $d) -and ((Empreinte $d) -eq $r.Sha)) { continue }
  $fait = $false
  foreach ($l in (Join-Path $Ici $r.Nom), (Join-Path $Ici ("roms\" + $r.Nom))) {
    if (-not $fait -and (Test-Path $l) -and ((Empreinte $l) -eq $r.Sha)) { Copy-Item $l $d -Force; M "  $($r.Nom) : copiee." "  $($r.Nom): copied."; $fait = $true }
  }
  foreach ($u in $r.Urls) {
    if ($fait) { break }
    try {
      Invoke-WebRequest -UseBasicParsing -Uri $u -OutFile "$d.tmp"
      if ((Empreinte "$d.tmp") -eq $r.Sha) { Move-Item "$d.tmp" $d -Force; M "  $($r.Nom) : telechargee, verifiee." "  $($r.Nom): downloaded, checked."; $fait = $true }
    } catch { }
    if (Test-Path "$d.tmp") { Remove-Item "$d.tmp" -Force }
  }
  if (-not $fait) { M "  $($r.Nom) : ECHEC du telechargement." "  $($r.Nom): download FAILED."; $RomOk = $false }
}

# --- Reglages ---
if (-not $Garder) {
  $L = "width=590 height=448"
  if ($Clavier -eq "1") { $L += " keymap=FR" }
  $L += " loci=1"
  if ($cpa) { $L += " locidisk=0:/cpa-en.dsk" } else { $L += " rom=oric/loci/basic11b.rom" }
  $L += " socmaxtemp=70"
  if ($Reseau -eq "3") { $L += " reseau=ethernet" }
  if ($Reseau -eq "2" -or $Reseau -eq "3") {
    $L += " modem=1"
    if ($Pc -ne "") { $L += " tftp=$Pc web=80 dav=81" }
  }
  Ecrire $Cmdline ($L + "`n")
  $Wpa = Join-Path $Racine "wpa_supplicant.conf"
  if ($Reseau -eq "2") {
    Ecrire $Wpa ("country=$Pays`n`nnetwork={`n`tssid=`"$Ssid`"`n`tpsk=`"$Passe`"`n`tproto=WPA2`n`tkey_mgmt=WPA-PSK`n}`n")
  } elseif (-not (Test-Path $Wpa)) {
    Copy-Item (Join-Path $Src "wpa_supplicant.conf") $Wpa
  }
  M "Reglages ecrits : cmdline.txt = $L" "Settings written: cmdline.txt = $L"
}

# --- Fin ---
M "" ""
if (-not $RomOk) {
  M "ATTENTION : il manque une ROM. Sans reseau ici ? Copier a la main" "WARNING: a ROM is missing. No network here? Copy by hand"
  M "basic11b.rom et microdis.rom (ceux d'Oricutron) dans oric\loci\ de la" "basic11b.rom and microdis.rom (Oricutron's) into oric\loci\ on the"
  M "carte, ou a cote de ce script puis le relancer." "card, or next to this script and run it again."
}
M "Carte prete : l'ejecter (icone 'Retirer le peripherique') avant de la retirer." "Card ready: eject it ('Safely remove hardware' icon) before removing it."
M "Dans la Pi : ecran HDMI, clavier USB, puis l'alimentation." "In the Pi: HDMI display, USB keyboard, then power."
if (-not $Garder) {
  if ($cpa) { M "Elle demarre sur CP/A (essayer DIR, HELP, CMDER). F8 : menu de LOCI." "It boots CP/A (try DIR, HELP, CMDER). F8: LOCI menu." }
  else { M "Elle demarre en BASIC. F8 : menu de LOCI (disquettes, cassettes)." "It boots to BASIC. F8: LOCI menu (disks, tapes)." }
  if ($Pc -ne "") { M "Depuis cet ordinateur : http://oric.local/" "From this computer: http://oric.local/" }
}
M "Arret : Ctrl+Alt+Fin, puis debrancher. Suite : LISEZMOI.txt" "Shutdown: Ctrl+Alt+End, then unplug. More: README.txt"
if (-not $RomOk) { exit 2 }
