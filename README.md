# Oric sur Raspberry Pi (bare-metal)

Émulateur Oric-1 / Atmos pour Raspberry Pi 3B+ et Zero 2 W, sans Linux, construit avec
[Circle](https://github.com/rsta2/circle) et
[circle-stdlib](https://github.com/smuehlst/circle-stdlib).

Ce n'est **pas un nouvel émulateur** : le cœur est celui de
[Phosphoric](https://github.com/benedictemarty/Phosphoric), recopié **sans
modification** ; ce dépôt n'ajoute que la colle nécessaire pour Circle
(écran, clavier USB, son HDMI, carte SD, Wi-Fi). Provenance de chaque fichier :
`SOURCES.md`.

État : BASIC 1.1, HIRES, couleurs, son, clavier USB (AZERTY), cassette `.tap`,
disquettes Microdisc, cartouche LOCI en option (émulation de haut niveau de
Phosphoric : menu, API fichiers), modem Wi-Fi de LOCI en option.
L'émulation tourne sur le cœur 1, le reste (clavier, son, réseau) sur le
cœur 0. Sur une Pi 3B+ à 1,4 GHz : environ 7 ms par trame de 20 ms, LOCI
compris. Le Pi Zero d'origine (un seul cœur, trop lent avec LOCI) n'est plus
visé.

## Installer sans compiler

Archive prête à l'emploi sur la page des
[versions](https://github.com/drpsy77/oric-rpi/releases/latest) : la
décompresser sur son ordinateur, insérer une carte micro-SD en FAT32, puis
double-cliquer sur `installer.cmd` (Windows) ou lancer `sh installer.sh`
(Linux, Mac, Raspberry Pi OS). L'installateur vérifie le format de la carte
(table MBR, première partition en FAT32 ; il ne formate jamais, et dit
comment le faire avec Raspberry Pi Imager), copie les fichiers, télécharge
les deux ROM de l'Oric (non fournies, empreintes vérifiées), demande le
clavier, le réseau (aucun, Wi-Fi, câble) et l'ordinateur autorisé à voir la
carte par le réseau, écrit `cmdline.txt` et `wpa_supplicant.conf`, puis éjecte
la carte. Relancé sur une carte installée : mise à jour du noyau et du
firmware, réglages et disquettes gardés.

La Pi démarre en BASIC avec LOCI (F8 : son menu), comme un vrai Oric avec sa
cartouche ; `sh installer.sh --cpa` (`installer.cmd -cpa`) la fait démarrer
sur [CP/A](https://github.com/drpsy77/cpa-oric). La carte contient une
disquette Sedoric vierge, CP/A et LOCI File Manager dans la mémoire de LOCI
(`oric/loci/`), et dans `oric/usb/` dix disquettes (`dsk/`), huit cassettes
(`tap/`) et les autres disquettes de CP/A (`cpa/`) : liste dans
`sdcard/contenu.txt`, provenance dans `SOURCES.md`. Notice : `LISEZMOI.txt`
(français) et `README.txt` (anglais) de l'archive.

Faire l'archive (sur la machine de compilation, noyau à jour) :
`sh faire_archive.sh 0.2` → `release-v0.2/oric-rpi-v0.2.zip`.

## Construire

```sh
# 1. circle-stdlib (une fois), pour Pi 3B+ / Zero 2 W, multicœur
#    paquets : gcc-arm-none-eabi, libnewlib-arm-none-eabi, texinfo
git clone --recursive https://github.com/smuehlst/circle-stdlib.git
# exFAT des clés USB (FatFs de Circle), avant make :
sh <ce dépôt>/preparer_circle.sh $PWD/circle-stdlib
cd circle-stdlib && ./configure -r 3 -o ARM_ALLOW_MULTI_CORE && make
(cd libs/circle/boot && make)                     # firmware du Pi
(cd libs/circle/addon/wlan/firmware && make firmware)   # firmware Wi-Fi
# pilote Wi-Fi recompilé avec les en-têtes de circle-newlib (sinon jmp_buf
# de la mauvaise taille et plantage au démarrage avec modem=1)
STDLIB=$PWD
(cd libs/circle/addon/wlan && ./makeall --nosample clean && \
 EXTRAINCLUDE="-isystem $STDLIB/install/arm-none-circle/include" ./makeall --nosample)

# 2. cloner Phosphoric (version validée : 0434aa7, 2.31.25)
git clone https://github.com/benedictemarty/Phosphoric.git phosphoric
cd phosphoric && git checkout 0434aa7 && cd ..

# 3. importer ses sources dans ce dépôt (crée le dossier phosphoric/)
cd <ce dépôt>
sh importer_phosphoric.sh /chemin/vers/phosphoric

# 4. le kernel
make        # ou make CIRCLESTDLIB=/chemin/vers/circle-stdlib
            # produit kernel8-32.img
```

## Carte SD

Table MBR, première partition en FAT32 (son nom est sans importance).

```
bootcode.bin  start.elf  fixup.dat      ← circle-stdlib/libs/circle/boot
kernel8-32.img                          ← ce dépôt
cmdline.txt   config.txt                ← sdcard/
firmware/  wpa_supplicant.conf          ← avec le modem ou TFTP (modem=1, tftp=),
                                          en Wi-Fi : addon/wlan/firmware, sdcard/
oric/basic11b.rom                       ← ROM Atmos (non fournie)
oric/microdis.rom, oric/xxx.dsk         ← optionnel (Microdisc)
oric/xxx.tap                            ← optionnel (cassette)
oric/loci/locirom                       ← avec LOCI : phosphoric/roms/loci/
oric/loci/basic11b.rom, microdis.rom    ← avec LOCI (non fournies)
oric/usb/                               ← avec LOCI : vos .dsk, .tap…
```

Avec LOCI, `oric/loci/` est sa mémoire flash interne (« 0: ») et
`oric/usb/` sa clé USB (« 1: »).

Démarrage avec LOCI : sans `rom=`, sur le menu ; avec
`rom=oric/loci/basic11b.rom`, en BASIC, LOCI présent (F8 : le menu), comme
un vrai LOCI — c'est le réglage de l'installateur ; avec
`locidisk=0:/cpa-en.dsk` (sans `rom=`), sur cette disquette.

Options de `cmdline.txt` (une seule ligne) : `width=590 height=448`
(taille de l'image envoyée à l'écran), `pixels=tele` (défaut : points 1,23
fois plus larges que hauts, comme sur un téléviseur PAL) ou `pixels=carres`
(image plus étroite), `couleurs=tele` (défaut : couleurs d'un
téléviseur) ou `couleurs=pures`, `saturation=` et `luminosite=` (en %,
défaut 100), une couleur imposée par `rouge=RRGGBB` (`noir`, `rouge`, `vert`,
`jaune`, `bleu`, `magenta`, `cyan`, `blanc`),
`keymap=FR` (AZERTY), `clavier=oric/azerty.kma` (correspondance au format
d'Oricutron, modèle `sdcard/azerty.kma`), `rom=`, `diskrom=` + `disk=` (les deux pour activer le
Microdisc), `tape=`, `fdctiming=fast` (Microdisc sans délais mécaniques ; par
défaut `real`, vitesse du vrai lecteur).

LOCI : `loci=1`, et **pas** de `rom=` : la ROM système est alors le menu
(`oric/loci/locirom`). `lociflash=` et `lociusb=` changent les deux
dossiers. Les vraies clés USB branchées sur la Pi (deux au plus, FAT ou
exFAT) sont servies en plus, après `lociusb` (« 3: » et « 4: » avec le
modem), ou la première à sa place avec `clesusb=remplace` (`clesusb=non` :
aucune). On les branche et les retire à chaud, sans prévenir, comme sur le
vrai LOCI : sans clé, sa place affiche « MSC no USB key » et CP/A répond par
une erreur. Une disquette montée depuis une clé reste en mémoire : l'Oric
continue de s'en servir clé retirée, et les écritures sont reportées sur la
clé quand elle revient (la même seulement, reconnue par son numéro de série).
Noms de fichiers sur les clés : sans accent ni caractère hors ASCII (comme
sur le vrai LOCI, l'Oric ne peut ni les afficher ni les taper ; en exFAT, il
n'y a pas de nom court de secours).

Souris USB (avec LOCI) : branchée sur la Pi, elle est vue par l'Oric comme
une souris branchée sur la cartouche (API de LOCI, rapport de 5 octets en
XRAM ; branchement et retrait à chaud). Mode d'emploi pour les programmes
et programme d'essai en BASIC : `docs/souris-loci.md`.

Menu : flèches, Espace pour ouvrir/choisir, Échap pour démarrer
l'Oric, Entrée pour reprendre la session interrompue par F8 (depuis
Phosphoric 2.31.6).

Modem Wi-Fi de LOCI : `modem=1`. L'Oric voit le modem picowifi en `$0380`
(commandes AT, `ATDT-hôte:port`), comme avec un Pico W branché sur le vrai
LOCI ; c'est la Pi qui se connecte au Wi-Fi. Il faut à la racine de la carte
le dossier `firmware/` (fichiers `brcmfmac*`, obtenus par `make firmware` dans
`libs/circle/addon/wlan/firmware` de circle-stdlib) et `wpa_supplicant.conf`
(modèle dans `sdcard/`, à compléter avec le nom du réseau et le mot de passe).
L'adresse obtenue est notée dans `oric/journal.txt`.

Ethernet au lieu du Wi-Fi (prise de la 3B+) : `reseau=ethernet` dans
`cmdline.txt` (pas dans `oric.cfg` : le choix est fait avant la lecture de
la carte). Ni `firmware/` ni `wpa_supplicant.conf` alors ; adresse par DHCP,
câble branché et retiré notés dans le journal. Sans câble au démarrage, le
réseau démarre quand on le branche. Le Zero 2 W n'a pas de prise Ethernet.

L'ACIA du modem n'est
pas cadencée (comme sur le vrai LOCI) ; `modemcadence=1` rend la cadence de
Phosphoric (9600 bauds).

Noms en `.local` : avec le réseau (modem ou TFTP), la Pi répond au nom
`oric.local` (`nom=` pour en choisir un autre, unique sur le réseau), et
trouve elle-même les noms en `.local` des autres machines (mDNS, comme
Bonjour ou Avahi) : pour `tftp=`, et pour le modem (`ATDT-cyberlab.local:2324`,
ou un tel nom dans `HOSTS` de CP/A). Les autres noms passent par le DNS de la
box.

Serveur TFTP de la carte SD : `tftp=cyberlab.local` (nom ou adresse du seul
ordinateur autorisé ; le nom est cherché à nouveau si son adresse change).
Il démarre le réseau même sans modem et donne accès à
toute la carte, pour mettre à jour le noyau ou les disquettes et récupérer le
journal sans retirer la carte :

```
PI=oric.local                                     # ou l'adresse de la Pi : journal
curl --tftp-no-options -T kernel8-32.img tftp://$PI/kernel8-32.img
curl --tftp-no-options -o journal.txt tftp://$PI/oric/journal.txt
curl --tftp-no-options -T cpa.dsk tftp://$PI/oric/usb/cpa.dsk
```

(ou `tftp -l -m binary $PI -c put fichier chemin`, paquet `tftp-hpa` : un
`put` par fichier, et `-l` pour les clés USB, sinon « USB: » est pris pour
un nom de machine). Les clés USB branchées sur la Pi (`clesusb=`) se
nomment `USB:/...` et `USB2:/...` : `put x.dsk USB:/dSK/x.dsk`.

Un fichier reçu remplace l'ancien seulement s'il est arrivé en entier
(écrit à côté, puis renommé) ; le nouveau noyau sert au prochain démarrage
(Ctrl+Alt+Suppr). Une disquette montée par l'Oric (Microdisc ou LOCI) peut
être lue (les écritures en attente sont faites avant), pas remplacée : pour
mettre à jour la disquette de démarrage, démarrer sur une autre
(`locidisk=`) ou sans disquette. Chaque transfert est noté dans le journal.
Pas de mot de passe dans TFTP : n'activer que sur un réseau de confiance.

Page web de la carte : `web=80` (ou un autre port ; `web=1` vaut 80), avec
`tftp=`, dont elle reprend le seul ordinateur autorisé, puis
`http://oric.local/` dans le navigateur de cet ordinateur. Elle donne
l'état de la machine (température, fréquence, temps par trame, adresse,
heure, mémoire), la liste des dossiers (disquettes montées signalées), la
lecture d'un fichier (texte affiché, le reste téléchargé), l'envoi de
fichiers dans le dossier affiché (20 Mo en tout par envoi, au-delà TFTP ;
l'Oric s'arrête le temps d'écrire chaque fichier, ~0,4 s par Mo) et
un bouton Redémarrer (comme Ctrl+Alt+Suppr, après l'envoi d'un noyau).
Mêmes protections que TFTP (remplacement par renommage, disquette montée
lisible mais pas remplaçable) ; chaque demande est notée dans le journal.
Les clés USB branchées sur la Pi apparaissent en tête de la racine
(`USB:/`, `USB2:/`), avec les mêmes possibilités. `http://oric.local/l/oric/usb`
donne la liste d'un dossier en texte simple (taille exacte en octets, date),
pour un script.

`carte.sh` (dans ce dépôt, sur l'ordinateur autorisé) réunit le tout :

```
sh carte.sh ls oric/usb                          # liste (USB: pour une clé)
sh carte.sh envoyer oric/usb ../cpa-oric/build/*.dsk
sh carte.sh envoyer . kernel8-32.img             # puis Ctrl+Alt+Suppr
sh carte.sh lire USB:/dSK/rogue.dsk
sh carte.sh journal
```

Chaque fichier est envoyé par TFTP, puis vérifié dans la liste (taille,
date de l'envoi) : le serveur TFTP acquitte avant d'écrire, et `tftp -c`
rend toujours 0, un échec ne se voyant sinon que dans le journal.
`ORIC=` choisit une autre machine que `oric.local`.

Carte vue comme un dossier (WebDAV) : `dav=81` (`dav=1` vaut 81), avec
`tftp=`, dont il reprend le seul ordinateur autorisé, puis
`dav://oric.local:81/` dans PCManFM (barre d'adresse), ou
`gio mount dav://oric.local:81/`. On y copie dans les deux sens, efface,
renomme, déplace, crée des dossiers ; les clés USB de la Pi sont en tête
(`USB:`, `USB2:`). Fichiers de 64 Mo au plus. Mêmes protections que TFTP,
et en plus : un dossier n'est effacé que vide (PCManFM demande
confirmation puis efface son contenu fichier par fichier), ni la racine
ni les fichiers de démarrage (`kernel8-32.img`, `config.txt`,
`cmdline.txt`, `bootcode.bin`, `start.elf`, `fixup.dat`) ne sont effacés
ou déplacés (un nouveau `kernel8-32.img` peut être copié), une disquette
montée n'est ni effacée ni déplacée, et un nom créé doit être en ASCII
(un accent serait illisible sur l'Oric). Pas de verrous : avec `davfs2`,
`use_locks 0` dans `davfs2.conf`. L'Oric continue pendant les copies.

Heure : avec le réseau (modem ou TFTP), la Pi la prend par NTP dès que le Wi-Fi a son adresse
(`ntp=pool.ntp.org`, nouvel essai toutes les 5 min sans réponse). Les
fichiers écrits sur la carte (disquettes, journal) sont alors datés, et le
journal le note. Fuseau : `fuseau=` (règle POSIX de `TZ`, défaut
`CET-1CEST,M3.5.0,M10.5.0/3`, Paris avec l'heure d'été). Sans réseau, pas
d'heure (dates de 1980).

Démarrage direct sur une disquette, sans le menu : `locidisk=0:/cpa-en.dsk`
(avec `loci=1`), l'image étant dans `oric/loci/`. Elle est en A: de LOCI ; F8
montre le menu avec A: rempli, `USBMOUNT` monte les autres depuis la clé.

Réglages modifiables depuis l'Oric : `oric/loci/oric.cfg` (`0:ORIC.CFG` pour
LOCI), mêmes noms que dans `cmdline.txt`, qu'ils remplacent (sauf `width`,
`height`, `lociflash`, `reseau`). Modèle complet (toutes les options, en commentaire,
en ASCII pour CP/A) dans `sdcard/`.

Température : sans ventilateur, la 3B+ atteint 60 °C ; Circle passe alors
le processeur à 600 MHz et l'Oric ralentit (son haché). `socmaxtemp=70`
dans `cmdline.txt` et `temp_soft_limit=70` dans `config.txt` (modèles
`sdcard/`) repoussent ce seuil. F12 ajoute une mesure à `oric/perf.txt` ;
une trame en retard de plus de 10 ms est notée dans le journal, avec la
fréquence et la température.

Mode de l'écran (50 ou 60 Hz, 720p, 1080p, 576p) : blocs à choisir dans
`config.txt` (lu par le firmware, donc pas dans `oric.cfg`), ainsi que
`hdmi_pixel_encoding=2` (couleurs non délavées).

Touches : F5 = reset, Maj+F5 = NMI, F8 = bouton Action du LOCI (retour au
menu), F12 = ajoute une mesure de performance à
`oric/perf.txt`, Ctrl+Alt+Suppr = disquettes réécrites, puis redémarrage de
la Pi, **Ctrl+Alt+Fin = arrêt** : disquettes réécrites, carte SD démontée,
puis « Oric arrete : vous pouvez debrancher. » à l'écran (LED allumée fixe).
Débrancher à ce moment-là seulement : la Pi écrit sur la carte pendant le jeu
(journal, disquettes).

Les messages de Circle (Wi-Fi, USB) ne s'affichent qu'au démarrage ; ensuite
ils vont dans `oric/journal.txt` (sauf un plantage, montré à l'écran).

## Merci

- **bmarty**, auteur de Phosphoric : tout le travail d'émulation de ce port
  est le sien.
- **Sodiumlightbaby**, créateur du LOCI et de sa ROM de menu, que Phosphoric
  émule et livre.
- Et à R. Stange (Circle), S. Mühlstrasser (circle-stdlib) et aux auteurs
  d'Oricutron, dont Phosphoric reprend une partie.

## Licences

Ce dépôt : EUPL-1.2 (`LICENSE`). Phosphoric : EUPL-1.2. Circle et circle-stdlib : GPL-3.0. ROM du menu LOCI :
BSD-3-Clause. Détails dans `SOURCES.md`.
