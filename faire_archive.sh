#!/bin/sh
# faire_archive.sh — Archive prête à l'emploi : le contenu de la carte SD
# (à décompresser à la racine d'une partition FAT32), pour une version
# publiée sur GitHub.
#
# Usage : sh faire_archive.sh VERSION [dossier_circle_stdlib]
#   exemple : sh faire_archive.sh 0.2
#   défaut  : /home/pi/Projets/circle-stdlib
#
# Produit release-vVERSION/oric-rpi-vVERSION.zip et affiche son SHA-256.
# L'archive se décompresse sur l'ordinateur ; elle contient :
#   installer.sh installer.cmd installer.ps1   installateurs (sdcard/)
#   LISEZMOI.txt README.txt        notices de sdcard/ (versions remplies)
#   carte/                         ce qui va sur la carte :
#     kernel8-32.img               noyau compilé ici (make à jour exigé)
#     bootcode.bin start.elf fixup.dat bcm2710-rpi-zero-2-w.dtb
#     LICENCE.broadcom COPYING.linux  firmware de la Pi (libs/circle/boot)
#     firmware/                    micrologiciels Wi-Fi (addon/wlan/firmware)
#     config.txt cmdline.txt wpa_supplicant.conf   modèles de sdcard/
#     oric/azerty.kma, oric/loci/oric.cfg          modèles de sdcard/
#     oric/loci/locirom            ROM du menu LOCI (BSD-3) et sa notice
#     oric/...                     disquettes et cassettes de sdcard/contenu.txt
#                                  (gardées dans contenu/, empreintes vérifiées)
#     licences/                    EUPL-1.2, GPL-3.0, MIT (CP/A)
# Jamais dans l'archive : ROM de l'Oric (*.rom : l'installateur les
# télécharge), wpa_supplicant.conf rempli (carte-sd/ n'est pas lu).
set -eu

[ $# -ge 1 ] || { echo "Usage : sh faire_archive.sh VERSION [circle-stdlib]"; exit 1; }
VERSION=$1
STDLIB_DIR=${2:-/home/pi/Projets/circle-stdlib}
PORT=$(cd "$(dirname "$0")" && pwd)
BOOT=$STDLIB_DIR/libs/circle/boot
WLAN=$STDLIB_DIR/libs/circle/addon/wlan/firmware
SORTIE=$PORT/release-v$VERSION
NOM=oric-rpi-v$VERSION
ZIP=$SORTIE/$NOM.zip

cd "$PORT"
[ -f kernel8-32.img ] || { echo "kernel8-32.img absent (make ?)"; exit 1; }
make -q || { echo "kernel8-32.img n'est pas à jour : make d'abord"; exit 1; }
[ -f "$BOOT/start.elf" ] || { echo "Firmware absent : make dans $BOOT"; exit 1; }
[ -f "$WLAN/brcmfmac43455-sdio.bin" ] || { echo "Firmware Wi-Fi absent : make firmware dans $WLAN"; exit 1; }
[ -f phosphoric/roms/loci/locirom ] || { echo "phosphoric/ absent (importer_phosphoric.sh ?)"; exit 1; }

PHOSPHORIC=$(sed -n 's/^#define EMU_VERSION "\(.*\)"/\1/p' phosphoric/include/emulator.h)
COMMIT=$(cut -c1-7 phosphoric/COMMIT)
STDLIB=$(git -C "$STDLIB_DIR" rev-parse --short HEAD)
CIRCLE=$(git -C "$STDLIB_DIR/libs/circle" describe --tags)
CMDLINE=$(cat sdcard/cmdline.txt)

R=$(mktemp -d)
trap 'rm -rf "$R"' EXIT
A=$R/$NOM		# racine de l'archive
T=$A/carte		# contenu de la carte
mkdir -p "$T/firmware" "$T/oric/loci" "$T/oric/usb" "$T/licences"

cp kernel8-32.img "$T/"
for f in bootcode.bin start.elf fixup.dat bcm2710-rpi-zero-2-w.dtb LICENCE.broadcom COPYING.linux; do
	cp "$BOOT/$f" "$T/"
done
cp "$WLAN"/brcmfmac* "$T/firmware/"
cp sdcard/config.txt sdcard/cmdline.txt sdcard/wpa_supplicant.conf "$T/"
cp sdcard/azerty.kma "$T/oric/"
cp sdcard/oric.cfg "$T/oric/loci/"
cp phosphoric/roms/loci/locirom "$T/oric/loci/"
cp phosphoric/roms/loci/README.md "$T/oric/loci/LISEZMOI-locirom.md"
cp LICENSE "$T/licences/oric-rpi-EUPL-1.2.txt"
cp phosphoric/LICENSE "$T/licences/phosphoric-EUPL-1.2.txt"
cp "$STDLIB_DIR/LICENSE" "$T/licences/circle-stdlib-GPL-3.0.txt"
cp "$STDLIB_DIR/libs/circle/LICENSE" "$T/licences/circle-GPL-3.0.txt"
for f in LISEZMOI.txt README.txt; do
	sed -e "s/@VERSION@/$VERSION/g" -e "s/@PHOSPHORIC@/$PHOSPHORIC/g" \
	    -e "s/@COMMIT@/$COMMIT/g" -e "s/@STDLIB@/$STDLIB/g" \
	    -e "s/@CIRCLE@/$CIRCLE/g" -e "s|@CMDLINE@|$CMDLINE|g" \
	    "sdcard/$f" > "$A/$f"
done
cp sdcard/installer.sh sdcard/installer.ps1 "$A/"
sed 's/$/\r/' sdcard/installer.cmd > "$A/installer.cmd"	# fins de ligne de Windows
chmod +x "$A/installer.sh"

# Disquettes et cassettes : sdcard/contenu.txt (place|source|SHA-256).
mkdir -p contenu
grep -v '^#' sdcard/contenu.txt | grep '|' | while IFS='|' read -r place source sha; do
	c=contenu/$(basename "$place")
	if [ ! -f "$c" ] || [ "$(sha256sum "$c" | cut -d' ' -f1)" != "$sha" ]; then
		case "$source" in
		http*) curl -fsSL -o "$c" "$source" ;;
		*) cp "$source" "$c" ;;
		esac
	fi
	[ "$(sha256sum "$c" | cut -d' ' -f1)" = "$sha" ] || { echo "Empreinte fausse : $place ($source)"; exit 1; }
	mkdir -p "$T/$(dirname "$place")"
	cp "$c" "$T/$place"
done
for d in oric/usb/dsk oric/usb/tap; do
	[ "$(ls "$T/$d" | wc -l)" -le 10 ] || { echo "Plus de 10 fichiers dans $d"; exit 1; }
done
curl -fsSL -o "$T/licences/cpa-MIT.txt" https://raw.githubusercontent.com/drpsy77/cpa-oric/V0.9.3/LICENSE

# Garde-fous : rien de personnel ni de protégé.
if find "$A" -name '*.rom' | grep -q .; then
	echo "ROM de l'Oric dans l'archive : abandon"; exit 1
fi
grep -q 'ssid="nom-du-reseau"' "$T/wpa_supplicant.conf" || { echo "wpa_supplicant.conf n'est pas le modèle : abandon"; exit 1; }
if grep -q '@[A-Z]*@' "$A/LISEZMOI.txt" "$A/README.txt"; then
	echo "Notice : champ non rempli"; exit 1
fi

mkdir -p "$SORTIE"
rm -f "$ZIP"
(cd "$R" && zip -q -r -X "$ZIP" "$NOM")
echo "Archive : $ZIP"
echo "Phosphoric $PHOSPHORIC ($COMMIT), circle-stdlib $STDLIB (Circle $CIRCLE)"
git diff --quiet HEAD -- '*.c' '*.cpp' '*.h' '*.ld' Makefile || echo "ATTENTION : le noyau contient des modifications non validées dans Git."
sha256sum "$ZIP"
