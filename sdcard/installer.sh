#!/bin/sh
# installer.sh — Installe l'Oric sur une carte micro-SD (Linux, macOS,
# Raspberry Pi OS). Installs the Oric on a micro-SD card.
#
#   sh installer.sh [--cpa] [--lang fr|en] [dossier de la carte]
#
#   --cpa    la Pi démarre sur CP/A au lieu du BASIC / boot CP/A, not BASIC
#
# Le script ne formate jamais : il vérifie la carte (table MBR, première
# partition en FAT32) et dit comment la formater si besoin. Il copie le
# dossier carte/ placé à côté de lui, télécharge les deux ROM de l'Oric
# (empreinte vérifiée) et écrit les réglages (cmdline.txt, Wi-Fi).
# Relancé sur une carte déjà installée : mise à jour, réglages et
# disquettes gardés. Fenêtre Windows : installer.cmd.
set -eu

ICI=$(cd "$(dirname "$0")" && pwd)
SRC=$ICI/carte
SYS=$(uname -s)

# ROM de l'Oric : non fournies, téléchargées (une adresse par ligne).
ROM1=basic11b.rom
ROM1_SHA=ed28568574716eef5d7c0fde2568d7a47a6e4b1fbca81daff3be05e45723466d
ROM1_URLS="https://raw.githubusercontent.com/jedeoric/basic/afc7101ce65c5a86aebe5844619336721ac99b41/original/basic11b.rom"
ROM2=microdis.rom
ROM2_SHA=1b82882eeaddba463e3f89218fd9eb30147345e540bbccf96bf30c14d2e45941
ROM2_URLS="https://raw.githubusercontent.com/MiSTer-devel/Oric_MiSTer/c4cf449821b8a3bf2e3538739248ae29d30b8733/rtl/rom/MICRODIS.rom
https://raw.githubusercontent.com/sockitfpga/Oric_Sockit/559dba202f0499e0ad08dabc8c9b03045ccc11f1/rtl/rom/MICRODIS.rom"

CPA=0
CARTE=
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in fr*) LG=fr ;; *) LG=en ;; esac
while [ $# -gt 0 ]; do
	case "$1" in
	--cpa) CPA=1 ;;
	--lang) shift; LG=${1:-en} ;;
	-h|--help|--aide) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
	-*) echo "Option inconnue / unknown option: $1"; exit 1 ;;
	*) CARTE=$1 ;;
	esac
	shift
done

m() { if [ "$LG" = fr ]; then printf '%s\n' "$1"; else printf '%s\n' "$2"; fi; }
mn() { if [ "$LG" = fr ]; then printf '%s' "$1"; else printf '%s' "$2"; fi; }
arret() { m "$1" "$2"; exit 1; }
# demander "question fr" "question en" défaut -> $REP
demander() {
	mn "$1" "$2"; [ -n "$3" ] && printf ' [%s]' "$3"; printf ' : '
	IFS= read -r REP || REP=
	[ -n "$REP" ] || REP=$3
}
oui() { case "$REP" in o|O|oui|Oui|y|Y|yes|Yes) return 0 ;; *) return 1 ;; esac; }
empreinte() {
	if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1
	elif command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | cut -d' ' -f1
	else openssl dgst -sha256 "$1" | sed 's/.*= *//'; fi
}
telecharger() {
	if command -v curl >/dev/null 2>&1; then curl -fsSL -o "$2" "$1"
	elif command -v wget >/dev/null 2>&1; then wget -q -O "$2" "$1"
	else return 1; fi
}
champ() { sed -n "s/^ *$2: *//p" | head -1; }	# diskutil info | champ x "Nom"

consigne_format() {
	m "" ""
	m "Pour formater la carte (tout son contenu sera effacé) :" \
	  "To format the card (everything on it will be erased):"
	m "  1. Installer « Raspberry Pi Imager » : https://www.raspberrypi.com/software/" \
	  "  1. Install \"Raspberry Pi Imager\": https://www.raspberrypi.com/software/"
	m "  2. Système d'exploitation : « Effacer » (formater en FAT32)." \
	  "  2. Operating system: \"Erase\" (format card as FAT32)."
	m "  3. Stockage : la carte micro-SD, puis « Écrire »." \
	  "  3. Storage: the micro-SD card, then \"Write\"."
	m "  4. Retirer la carte, la remettre, relancer ce script." \
	  "  4. Remove the card, put it back, run this script again."
	m "(Imager donne une table MBR et une partition FAT32, même au-delà de 32 Go.)" \
	  "(Imager makes an MBR table and one FAT32 partition, even above 32 GB.)"
}

# --- Cartes candidates : une ligne « dossier » par volume FAT amovible ---
candidates() {
	if [ "$SYS" = Darwin ]; then
		for v in /Volumes/*; do
			[ -d "$v" ] || continue
			i=$(diskutil info "$v" 2>/dev/null) || continue
			case "$(printf '%s\n' "$i" | champ x 'File System Personality')" in *FAT*) ;; *) continue ;; esac
			case "$(printf '%s\n' "$i" | champ x 'Device Location')" in Internal) [ "$(printf '%s\n' "$i" | champ x 'Removable Media')" = Fixed ] && continue ;; esac
			printf '%s\n' "$v"
		done
	else
		lsblk -rn -o NAME,FSTYPE,RM,HOTPLUG,MOUNTPOINT 2>/dev/null | while read -r nom fs rm hp pm; do
			[ "$fs" = vfat ] || continue
			[ "$rm" = 1 ] || [ "$hp" = 1 ] || continue
			if [ -z "$pm" ] && command -v udisksctl >/dev/null 2>&1; then
				udisksctl mount -b "/dev/$nom" >/dev/null 2>&1 || true
				pm=$(lsblk -rn -o MOUNTPOINT "/dev/$nom" | head -1)
			fi
			[ -n "$pm" ] || continue
			case "$pm" in /boot*|/) continue ;; esac
			printf '%s\n' "$pm" | sed 's/\\x20/ /g'	# lsblk -r note ainsi les espaces
		done
	fi
}

# --- Format : MBR, première partition, FAT32. Remplit PERIPH. ---
verifier_format() {
	PERIPH=
	if [ "$SYS" = Darwin ]; then
		i=$(diskutil info "$1" 2>/dev/null) || { m "Ce n'est pas un volume : $1" "Not a volume: $1"; return 1; }
		PERIPH=$(printf '%s\n' "$i" | champ x 'Device Identifier')
		fs=$(printf '%s\n' "$i" | champ x 'File System Personality')
		entier=$(printf '%s\n' "$i" | champ x 'Part of Whole')
		table=$(diskutil info "$entier" 2>/dev/null | champ x 'Content (IOContent)')
		case "$fs" in *FAT32*) ;; *) m "Format de la carte : $fs (il faut FAT32)." "Card format: $fs (FAT32 needed)."; return 1 ;; esac
		[ "$table" = FDisk_partition_scheme ] || { m "Table de partitions : $table (il faut MBR)." "Partition table: $table (MBR needed)."; return 1; }
		case "$PERIPH" in *s1) ;; *) m "Ce n'est pas la première partition ($PERIPH)." "Not the first partition ($PERIPH)."; return 1 ;; esac
		return 0
	fi
	command -v findmnt >/dev/null 2>&1 || { m "(findmnt absent : format non vérifié.)" "(findmnt missing: format not checked.)"; return 0; }
	[ "$(findmnt -n -o TARGET --target "$1")" = "$1" ] || { m "$1 n'est pas une carte montée." "$1 is not a mounted card."; return 1; }
	PERIPH=$(findmnt -n -o SOURCE --target "$1")
	fs=$(findmnt -n -o FSTYPE --target "$1")
	[ "$fs" = vfat ] || { m "Format de la carte : $fs (il faut FAT32)." "Card format: $fs (FAT32 needed)."; return 1; }
	ver=$(lsblk -n -o FSVER "$PERIPH" 2>/dev/null | head -1 | tr -d ' ')
	[ -z "$ver" ] || [ "$ver" = FAT32 ] || { m "Format de la carte : $ver (il faut FAT32)." "Card format: $ver (FAT32 needed)."; return 1; }
	table=$(lsblk -n -o PTTYPE "$PERIPH" 2>/dev/null | head -1 | tr -d ' ')
	[ "$table" = dos ] || { m "Table de partitions : ${table:-aucune} (il faut MBR)." "Partition table: ${table:-none} (MBR needed)."; return 1; }
	parent=$(lsblk -n -o PKNAME "$PERIPH" | head -1 | tr -d ' ')
	premiere=$(lsblk -rn -o NAME,TYPE "/dev/$parent" | awk '$2=="part"{print $1; exit}')
	[ "/dev/$premiere" = "$PERIPH" ] || { m "Ce n'est pas la première partition ($PERIPH)." "Not the first partition ($PERIPH)."; return 1; }
	return 0
}

m "=== Oric sur Raspberry Pi : installation de la carte micro-SD ===" \
  "=== Oric on Raspberry Pi: micro-SD card installation ==="
[ -f "$SRC/kernel8-32.img" ] || arret "Dossier carte/ absent à côté du script : décompresser toute l'archive." \
	"carte/ folder missing next to the script: unzip the whole archive."

# --- Choix de la carte ---
if [ -z "$CARTE" ]; then
	L=$(candidates)
	n=$(printf '%s\n' "$L" | grep -c . || true)
	if [ "$n" = 0 ]; then
		m "Aucune carte en FAT trouvée. Insérer la carte micro-SD ; si elle est" \
		  "No FAT card found. Insert the micro-SD card; if it is"
		m "déjà là, elle n'est pas en FAT32 (ou pas montée)." \
		  "already there, it is not FAT32 (or not mounted)."
		consigne_format
		m "Ou donner son dossier : sh installer.sh /chemin/de/la/carte" \
		  "Or give its folder: sh installer.sh /path/to/the/card"
		exit 1
	elif [ "$n" = 1 ]; then
		CARTE=$L
	else
		m "Plusieurs cartes :" "Several cards:"
		printf '%s\n' "$L" | awk '{print "  " NR ". " $0}'
		demander "Numéro de la carte" "Card number" 1
		CARTE=$(printf '%s\n' "$L" | sed -n "${REP}p")
		[ -n "$CARTE" ] || arret "Numéro inconnu." "Unknown number."
	fi
fi
CARTE=${CARTE%/}
[ -d "$CARTE" ] || arret "Dossier introuvable : $CARTE" "Folder not found: $CARTE"
if ! verifier_format "$CARTE"; then consigne_format; exit 1; fi
if [ -f "$CARTE/cmdline.txt" ] && grep -q 'root=' "$CARTE/cmdline.txt"; then
	m "Cette carte porte un système Raspberry Pi OS (Linux) : la formater d'abord." \
	  "This card holds Raspberry Pi OS (Linux): format it first."
	consigne_format; exit 1
fi
taille=$(df -h "$CARTE" | awk 'NR==2{print $2}')
m "Carte : $CARTE ($PERIPH, $taille, FAT32, table MBR)" "Card: $CARTE ($PERIPH, $taille, FAT32, MBR table)"

# --- Mise à jour ou installation ---
GARDER=0
if [ -f "$CARTE/kernel8-32.img" ] && [ -d "$CARTE/oric" ] && [ -f "$CARTE/cmdline.txt" ]; then
	m "L'Oric est déjà installé sur cette carte." "The Oric is already installed on this card."
	demander "Mettre à jour en gardant les réglages (o/n)" "Update and keep the settings (y/n)" "$(mn o y)"
	oui && GARDER=1
else
	demander "Installer l'Oric sur cette carte (o/n)" "Install the Oric on this card (y/n)" "$(mn o y)"
	oui || arret "Abandon." "Cancelled."
fi

# --- Questions ---
if [ $GARDER = 0 ]; then
	demander "Clavier : 1 = AZERTY (français), 2 = QWERTY" "Keyboard: 1 = AZERTY (French), 2 = QWERTY" "$(mn 1 2)"
	CLAVIER=$REP
	m "Réseau (modem de LOCI, heure, carte accessible depuis cet ordinateur) :" \
	  "Network (LOCI modem, clock, card reachable from this computer):"
	m "  1 = aucun   2 = Wi-Fi   3 = câble Ethernet (Pi 3B+)" \
	  "  1 = none    2 = Wi-Fi   3 = Ethernet cable (Pi 3B+)"
	demander "Choix" "Choice" 1
	RESEAU=$REP
	SSID= ; PASSE= ; PAYS= ; PC=
	if [ "$RESEAU" = 2 ]; then
		demander "Nom du réseau Wi-Fi" "Wi-Fi network name" ""
		SSID=$REP
		mn "Mot de passe du Wi-Fi (non affiché) : " "Wi-Fi password (not shown): "
		[ -t 0 ] && stty -echo
		IFS= read -r PASSE || PASSE=
		[ -t 0 ] && { stty echo; echo; }
		case "$SSID$PASSE" in *\"*) arret "Guillemets refusés dans le nom ou le mot de passe." "Double quotes are not accepted in the name or password." ;; esac
		[ -n "$SSID" ] || arret "Nom de réseau vide." "Empty network name."
		p=$(printf '%s' "${LC_ALL:-${LANG:-}}" | sed -n 's/^[a-z]*_\([A-Z][A-Z]\).*/\1/p')
		demander "Pays (deux lettres)" "Country (two letters)" "${p:-FR}"
		PAYS=$REP
	fi
	if [ "$RESEAU" = 2 ] || [ "$RESEAU" = 3 ]; then
		if [ "$SYS" = Darwin ]; then moi=$(scutil --get LocalHostName 2>/dev/null || hostname -s); else moi=$(hostname 2>/dev/null || uname -n); fi
		m "Carte par le réseau (page web, dossier réseau) : un seul ordinateur autorisé," \
		  "Card over the network (web page, network folder): one authorised computer,"
		m "sans mot de passe. Son nom ou son adresse, ou « non »." \
		  "no password. Its name or address, or \"no\"."
		demander "Ordinateur autorisé" "Authorised computer" "${moi%%.*}.local"
		case "$REP" in non|no|n|N) PC= ;; *) PC=$REP ;; esac
	fi
fi

# --- Copie ---
m "Copie des fichiers..." "Copying files..."
copier() { mkdir -p "$(dirname "$2")"; cp "$1" "$2"; }
for f in "$SRC"/*; do
	[ -f "$f" ] || continue
	b=$(basename "$f")
	case "$b" in
	cmdline.txt|wpa_supplicant.conf) ;;			# écrits plus bas
	config.txt) [ -f "$CARTE/$b" ] && [ $GARDER = 1 ] || copier "$f" "$CARTE/$b" ;;
	*) copier "$f" "$CARTE/$b" ;;
	esac
done
(cd "$SRC" && find firmware licences oric -type f) | while IFS= read -r f; do
	case "$f" in
	firmware/*|licences/*|oric/loci/locirom|oric/loci/LISEZMOI-locirom.md) copier "$SRC/$f" "$CARTE/$f" ;;
	*) [ -e "$CARTE/$f" ] || copier "$SRC/$f" "$CARTE/$f" ;;	# réglages, disquettes : jamais remplacés
	esac
done

# --- ROM de l'Oric ---
ROMOK=1
rom() {	# nom empreinte adresses
	d=$CARTE/oric/loci/$1
	if [ -f "$d" ] && [ "$(empreinte "$d")" = "$2" ]; then return 0; fi
	for l in "$ICI/$1" "$ICI/roms/$1"; do
		if [ -f "$l" ] && [ "$(empreinte "$l")" = "$2" ]; then cp "$l" "$d"; m "  $1 : copiée." "  $1: copied."; return 0; fi
	done
	for u in $3; do
		if telecharger "$u" "$d.tmp" && [ "$(empreinte "$d.tmp")" = "$2" ]; then
			mv "$d.tmp" "$d"; m "  $1 : téléchargée, vérifiée." "  $1: downloaded, checked."; return 0
		fi
		rm -f "$d.tmp"
	done
	m "  $1 : ÉCHEC du téléchargement." "  $1: download FAILED."
	ROMOK=0
}
m "ROM de l'Oric..." "Oric ROMs..."
rom $ROM1 $ROM1_SHA "$ROM1_URLS"
rom $ROM2 $ROM2_SHA "$ROM2_URLS"

# --- Réglages ---
if [ $GARDER = 0 ]; then
	L="width=590 height=448"
	[ "$CLAVIER" = 1 ] && L="$L keymap=FR"
	L="$L loci=1"
	if [ $CPA = 1 ]; then L="$L locidisk=0:/cpa-en.dsk"; else L="$L rom=oric/loci/basic11b.rom"; fi
	L="$L socmaxtemp=70"
	[ "$RESEAU" = 3 ] && L="$L reseau=ethernet"
	if [ "$RESEAU" = 2 ] || [ "$RESEAU" = 3 ]; then
		L="$L modem=1"
		[ -n "$PC" ] && L="$L tftp=$PC web=80 dav=81"
	fi
	printf '%s\n' "$L" > "$CARTE/cmdline.txt"
	if [ "$RESEAU" = 2 ]; then
		printf 'country=%s\n\nnetwork={\n\tssid="%s"\n\tpsk="%s"\n\tproto=WPA2\n\tkey_mgmt=WPA-PSK\n}\n' \
			"$PAYS" "$SSID" "$PASSE" > "$CARTE/wpa_supplicant.conf"
	elif [ ! -f "$CARTE/wpa_supplicant.conf" ]; then
		cp "$SRC/wpa_supplicant.conf" "$CARTE/"
	fi
	m "Réglages écrits : cmdline.txt = $L" "Settings written: cmdline.txt = $L"
fi

# --- Fin ---
sync
EJECTE=0
if [ "$SYS" = Darwin ]; then
	diskutil eject "$CARTE" >/dev/null 2>&1 && EJECTE=1
elif [ -n "$PERIPH" ] && command -v udisksctl >/dev/null 2>&1; then
	udisksctl unmount -b "$PERIPH" >/dev/null 2>&1 && EJECTE=1
fi
m "" ""
if [ $ROMOK = 0 ]; then
	m "ATTENTION : il manque une ROM. Sans réseau ici ? Copier à la main" "WARNING: a ROM is missing. No network here? Copy by hand"
	m "basic11b.rom et microdis.rom (ceux d'Oricutron) dans oric/loci/ de la" "basic11b.rom and microdis.rom (Oricutron's) into oric/loci/ on the"
	m "carte, ou à côté de ce script puis le relancer." "card, or next to this script and run it again."
fi
if [ $EJECTE = 1 ]; then m "Carte prête et éjectée : vous pouvez la retirer." "Card ready and ejected: you can remove it."
else m "Carte prête : l'éjecter avant de la retirer." "Card ready: eject it before removing it."; fi
m "Dans la Pi : écran HDMI, clavier USB, puis l'alimentation." "In the Pi: HDMI display, USB keyboard, then power."
if [ $GARDER = 0 ]; then
	if [ $CPA = 1 ]; then m "Elle démarre sur CP/A (essayer DIR, HELP, CMDER). F8 : menu de LOCI." "It boots CP/A (try DIR, HELP, CMDER). F8: LOCI menu."
	else m "Elle démarre en BASIC. F8 : menu de LOCI (disquettes, cassettes)." "It boots to BASIC. F8: LOCI menu (disks, tapes)."; fi
	[ -n "${PC:-}" ] && m "Depuis cet ordinateur : http://oric.local/ et dav://oric.local:81/" "From this computer: http://oric.local/ and dav://oric.local:81/"
fi
m "Arrêt : Ctrl+Alt+Fin, puis débrancher. Suite : LISEZMOI.txt" "Shutdown: Ctrl+Alt+End, then unplug. More: README.txt"
[ $ROMOK = 1 ] || exit 2
