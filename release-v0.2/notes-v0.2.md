## Oric sur Raspberry Pi — v0.2

Le contenu de la carte SD pour transformer une **Raspberry Pi 3B+** ou une **Raspberry Pi Zero 2 W** en Oric Atmos avec cartouche LOCI, sans Linux (bare-metal, Circle) : la Pi démarre directement sur l'Oric, en quelques secondes.

*English: a ready-to-use archive turning a Raspberry Pi 3B+ or Zero 2 W into an Oric Atmos with a LOCI cartridge, bare metal (no Linux). Unzip it on your computer, insert a FAT32 micro-SD card, run the installer (Windows: `installer.cmd`; Linux, Mac, Raspberry Pi OS: `sh installer.sh`), power on: BASIC, as on a real Oric with its LOCI. See `README.txt` in the archive.*

### Installation

1. Décompresser `oric-rpi-v0.2.zip` sur son ordinateur, insérer une carte micro-SD en FAT32.
2. **Windows** : double-cliquer sur `installer.cmd`. **Linux, Mac, Raspberry Pi OS** : `sh installer.sh`.
3. Répondre aux trois questions (clavier, réseau, ordinateur autorisé à voir la carte par le réseau).
4. Carte dans la Pi, HDMI, clavier USB, alimentation : l'Oric démarre en **BASIC**, LOCI présent (**F8** : son menu).

L'installateur vérifie le format de la carte (il ne formate jamais ; une carte mal formatée se refait avec Raspberry Pi Imager, « Effacer »), télécharge les deux ROM de l'Oric (non fournies, droits d'auteur ; empreintes vérifiées) et, relancé sur une carte installée, la met à jour sans toucher aux réglages ni aux disquettes. `sh installer.sh --cpa` (`installer.cmd -cpa`) : démarrage sur [CP/A](https://github.com/drpsy77/cpa-oric).

Sur la carte : Sedoric 3 (disquette vierge), CP/A V0.9.3 et LOCI File Manager dans la mémoire de LOCI ; dix disquettes (1337, Pulsoids, Zebulon, Magnetix, Don't Panic, Zip'n'Zap, Tetris, une démonstration, le disque 1 du concours CEO NY2019 avec Oric Jewel, programmes du domaine public), huit cassettes (Edge en deux séries de 16 niveaux, Oricium, Impossible Mission, Stormlord, 4K Kong, Times of Lore, Godilloric) et les autres disquettes de CP/A sur la « clé ».

Arrêt : **Ctrl+Alt+Fin**, puis débrancher quand le message l'indique. Détails dans `LISEZMOI.txt` (français) et `README.txt` (anglais) de l'archive.

### Nouveau depuis la v0.1

- **Installateur** pour Windows, Linux, Mac et Raspberry Pi OS ; **démarrage en BASIC** avec LOCI (`rom=oric/loci/basic11b.rom`), comme un vrai LOCI ; jeux, Sedoric, CP/A et LOCI File Manager fournis.
- **Vraies clés USB pour LOCI** : deux clés (FAT ou exFAT) branchées et retirées à chaud, comme sur le vrai LOCI ; une disquette montée depuis une clé reste utilisable clé retirée, ses écritures sont reportées au retour de la même clé (`clesusb=`).
- **Souris USB**, vue par l'API souris de LOCI.
- **Ethernet de la 3B+** (`reseau=ethernet`), en plus du Wi-Fi.
- **La carte SD par le réseau pendant que l'Oric tourne**, pour un ordinateur autorisé : serveur TFTP (`tftp=`), page web (`web=80` : liste, lecture, envoi, état, redémarrage), dossier WebDAV (`dav=81`, `dav://oric.local:81/` dans un gestionnaire de fichiers). Mise à jour du noyau sans retirer la carte.
- **mDNS** : la Pi répond à `oric.local` (`nom=`), les noms en `.local` sont résolus (modem, TFTP). Heure par NTP dès que le réseau est là.
- **Démarrage direct sur une disquette** (`locidisk=0:/xxx.dsk`), sans passer par le menu.
- **Disquettes réécrites sans arrêter l'Oric** : pistes modifiées écrites par un troisième cœur, 2 s après la dernière écriture.
- **Modem** : ACIA sans cadence avec contre-pression (Phosphoric 2.31.24), appels vers une adresse muette abandonnés après 15 s sans figer la machine.
- **Température** : seuils relevés à 70 °C (`socmaxtemp=70`, `temp_soft_limit=70`) ; la 3B+ ne redescend plus à 600 MHz en marche normale.
- Phosphoric 2.31.25 (0434aa7) : corrections de bmarty pour LOCI (F8, `+++`, cassette, ACIA).

### Contenu

- Phosphoric 2.31.25 : BASIC 1.1, HIRES, son HDMI, clavier AZERTY ou QWERTY, cassette, Microdisc, cartouche LOCI (menu, API fichiers, souris), modem Wi-Fi de LOCI (`modem=1`).
- Firmware Raspberry Pi (révision du 20/08/2025), arbre matériel de la Zero 2 W, micrologiciels Wi-Fi des deux cartes.
- ROM du menu LOCI v0.3.0 (Sodiumlightbaby, BSD-3-Clause).

### Zero 2 W

Même SoC (BCM2710) et même noyau `kernel8-32.img` que la 3B+. À prévoir : un adaptateur OTG micro-USB pour le clavier et un câble mini-HDMI. Pas de prise Ethernet. Le processeur tourne à 1 GHz au lieu de 1,4 GHz.

### Construit avec

circle-stdlib 4fbab62 (Circle Step51.1.1), `-r 3 -o ARM_ALLOW_MULTI_CORE`, réglages de `preparer_circle.sh` (exFAT, `connect` de circle-newlib), pilote Wi-Fi recompilé avec les en-têtes de circle-newlib ; arm-none-eabi-gcc 12.2.1. Archive faite par `sh faire_archive.sh 0.2`.

SHA-256 de l'archive : `e527457e9cd2542f3985f78e34b9fa93efe247c64998be13825455aa2ea33f24`

Licences : oric-rpi et Phosphoric EUPL-1.2, Circle et circle-stdlib GPL-3.0, CP/A MIT (textes dans `carte/licences/`) ; LOCI File Manager GPL-3.0 (Xander Mol) ; les jeux appartiennent à leurs auteurs, qui les diffusent gratuitement (liste dans `SOURCES.md`).

Merci à **bmarty** (Phosphoric), **Sodiumlightbaby** (LOCI), **R. Stange** (Circle) et **S. Mühlstrasser** (circle-stdlib), **Xander Mol** (LOCI File Manager), Defence Force et Twilighte (jeux).
