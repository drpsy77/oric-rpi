#!/bin/sh
# preparer_circle.sh — Réglages du port dans circle-stdlib (FatFs de Circle,
# connect de circle-newlib, délai de renvoi TCP de Circle)
#
# Usage : sh preparer_circle.sh [dossier_circle_stdlib]
#   défaut : /home/pi/Projets/circle-stdlib
#
# libs/circle/addon/fatfs/ffconf.h :
#   FF_FS_EXFAT  0 -> 1   clés USB en exFAT (format des clés récentes,
#                         celles du vrai LOCI comprises)
#   FF_USE_LABEL 0 -> 1   nom et numéro de série du volume (f_getlabel) :
#                         une clé retirée puis remise est reconnue
#
# Les structures de FatFs changent de taille : circle-newlib (libgloss)
# les contient. Tout circle-stdlib doit donc être reconstruit ensuite
# (make clean && make, puis le pilote Wi-Fi : voir CLAUDE.md). Le script
# ne fait rien si les réglages sont déjà en place.
#
# libs/circle-newlib/libgloss/circle/socketio.cpp
# (circle-patchs/socketio-connect.patch) : connect() gardait le verrou de la
# table des fichiers pendant toute l'attente de la réponse (plusieurs minutes
# pour une adresse muette) ; tout open(), close() ou appel de socket d'une
# autre tâche ou d'un autre cœur l'attendait en boucle, sans fin sur le
# cœur 0 (Pi figée le 04/12/2026, appel du modem abandonné après 15 s par
# netrelay.cpp). Le verrou n'est plus tenu que pour trouver la socket.
# Ensuite : make dans circle-stdlib, puis le pilote Wi-Fi (CLAUDE.md).
#
# libs/circle/lib/net/retranstimeoutcalc.cpp (circle-patchs/tcp-min-rto.patch) :
# délai minimal avant de renvoyer un paquet TCP perdu, 1 s -> 0,3 s (chaque
# perte arrêtait la console à distance une seconde).
set -eu

STDLIB=${1:-/home/pi/Projets/circle-stdlib}
FFCONF=$STDLIB/libs/circle/addon/fatfs/ffconf.h
[ -f "$FFCONF" ] || { echo "$FFCONF introuvable"; exit 1; }

regle () {
	if grep -q "^#define $1[[:space:]]*$3\$" "$FFCONF"; then
		echo "$1 : deja $3"
	elif grep -q "^#define $1[[:space:]]*$2\$" "$FFCONF"; then
		sed -i "s/^#define $1\([[:space:]]*\)$2\$/#define $1\1$3/" "$FFCONF"
		echo "$1 : $2 -> $3"
		CHANGE=1
	else
		echo "$1 : valeur inattendue dans $FFCONF"; exit 1
	fi
}

CHANGE=0
regle FF_FS_EXFAT 0 1
regle FF_USE_LABEL 0 1

PATCHS=$(cd "$(dirname "$0")" && pwd)/circle-patchs

# corrige nom dossier fichier patch : appliqué une fois (marque [oric-rpi])
corrige () {
	[ -f "$2/$3" ] || { echo "$2/$3 introuvable"; exit 1; }
	if grep -q "\[oric-rpi\]" "$2/$3"; then
		echo "$1 : deja corrige"
	elif patch -d "$2" -p1 --dry-run < "$PATCHS/$4" > /dev/null; then
		patch -d "$2" -p1 < "$PATCHS/$4" > /dev/null
		echo "$1 : corrige"
		CHANGE=1
	else
		echo "$1 : le patch ne s'applique pas ($PATCHS/$4)"; exit 1
	fi
}

corrige "connect de circle-newlib" "$STDLIB/libs/circle-newlib" \
	libgloss/circle/socketio.cpp socketio-connect.patch
corrige "delai de renvoi TCP de Circle" "$STDLIB/libs/circle" \
	lib/net/retranstimeoutcalc.cpp tcp-min-rto.patch

if [ $CHANGE = 1 ]; then
	echo "A faire : cd $STDLIB && make clean && make, puis le pilote Wi-Fi (CLAUDE.md)"
fi
