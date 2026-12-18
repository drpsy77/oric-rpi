# Provenance des sources

Ce port d'émulateur Oric pour Raspberry Pi 3B+ / Zero 2 W (bare-metal, Circle) **n'est pas
un nouvel émulateur** : il réutilise le cœur de Phosphoric sans le modifier et
n'ajoute que le strict nécessaire pour le faire tourner sous Circle.

## Composants repris

| Composant | Origine | Licence | Dossier ici | Modifié ? |
|---|---|---|---|---|
| Phosphoric — cœur de l'émulateur Oric-1/Atmos | <https://github.com/benedictemarty/Phosphoric>, commit dans `phosphoric/COMMIT` (validé sur `0434aa7`, 2026-11-26, v2.31.25) — © 2026 bmarty | EUPL-1.2 (`phosphoric/LICENSE`) | `phosphoric/` | **Non** (copie à l'identique par `importer_phosphoric.sh`) |
| Circle — environnement bare-metal C++ pour Raspberry Pi | <https://github.com/rsta2/circle> — © R. Stange | GPL-3.0 | dépendance externe | Non |
| circle-stdlib — newlib (libc) au-dessus de Circle, `fopen` sur la carte SD | <https://github.com/smuehlst/circle-stdlib> — © S. Mühlstrasser | GPL-3.0 | dépendance externe | Non |
| ROM du menu LOCI v0.3.0 (`locirom`) | <https://github.com/sodiumlb/loci-rom>, livrée par Phosphoric dans `roms/loci/` (notice copiée avec) — © 2024 Sodiumlightbaby | BSD-3-Clause | `phosphoric/roms/loci/` | Non |
| Firmware de LOCI : octets des modifications de la ROM BASIC pour le chargement automatique de la cassette (`mia_synch_patch_*`, `mia_autoload_*_patch_*` de `src/mia/sys/mia.c`) | <https://github.com/sodiumlb/loci-firmware>, commit `54f6147` — © 2023 Rumbledethumps, © 2024 Sodiumlightbaby | BSD-3-Clause | `oric_machine.c` (`__wrap_loci_rom_swap_cb`) | Non (octets recopiés tels quels) |
| Firmware Raspberry Pi (`bootcode.bin`, `start.elf`, `fixup.dat`) | téléchargé par `make` dans `libs/circle/boot` de circle-stdlib | Broadcom (`LICENCE.broadcom`) | carte SD seulement | Non |
| Firmware Wi-Fi (`firmware/brcmfmac*`) | téléchargé par `make firmware` dans `libs/circle/addon/wlan/firmware` de circle-stdlib (RPi-Distro/firmware-nonfree) | Broadcom / Cypress | carte SD seulement | Non |
| Valeurs des couleurs Tele (`kernel.cpp`) | cpa-oric `tools/remote.html` et `docs/console-distance.md` § 9 — © Pierre | même auteur | `kernel.cpp` | Non |

Phosphoric lui-même crédite Oricutron pour le décodage PSG/VIA et le scan
clavier (repris dans `oric_machine.c` avec les commentaires d'origine).

## Fichiers de Phosphoric repris (48 sources)

| Domaine | Fichiers `src/` |
|---|---|
| CPU 6502 | `cpu/cpu6502.c`, `cpu/opcodes.c`, `cpu/addressing.c`, `cpu/microseq.c` |
| Mémoire | `memory/memory.c`, `memory/banking.c` |
| Horloge maître / ULA | `emu_clock.c`, `io/ula_ng.c`, `video/video.c`, `video/textmode.c`, `video/hires.c` |
| VIA 6522, clavier | `io/via6522.c`, `io/keyboard.c` |
| Son AY-3-8912 | `audio/ay3891x.c` |
| Cassette | `io/cassette.c`, `io/tape_patches.c`, `storage/tap.c`, `rom_patches.c` |
| Disquettes | `io/microdisc.c`, `io/jasmin.c`, `storage/disk.c`, `storage/sedoric.c` |
| Joystick IJK, imprimante, traceur MCP-40 | `io/joystick.c`, `io/printer.c`, `io/mcp40.c` |
| Bus d'E/S et cartes | `io/io_bus.c`, `cards/card_modules.c`, `cards/card_microdisc.c`, `cards/card_jasmin.c`, `cards/card_ula_ng.c` |
| LOCI, émulation de haut niveau (API MIA, fichiers, menu, Microdisc et cassette de LOCI) | `cards/card_loci.c`, `io/loci_core.c`, `io/loci_fs.c`, `io/loci_bus.c`, `io/loci_boot.c`, `io/loci_glue.c`, `io/loci_gfx.c`, `io/loci_sdimg.c` |
| Co-simulation LOCI absente : stub fourni par Phosphoric | `io/loci_emu_stub.c` |
| Sauvegardes d'état (« reprendre la session » du bouton Action de LOCI) | `savestate.c` |
| ACIA 6551 et modem Wi-Fi de LOCI (picowifi, commandes AT, TCP) | `cards/card_acia.c`, `io/acia6551.c`, `io/serial_backend.c`, `io/serial_picowifi.c`, `io/smf.c`, `utils/netutil.c`, `cli/cli_parse.c` |
| Journal | `utils/logging.c` |

Plus les 55 en-têtes qu'ils utilisent (liste exacte dans
`importer_phosphoric.sh`). Certains en-têtes de composants exclus sont présents uniquement parce que `emulator.h` déclare leurs types ;
**aucun code** de ces composants n'est compilé.

## Composants de Phosphoric volontairement exclus

ACIA 6850, DTL 2000,
Mageco MIDI, synthèses vocales SP0256 et MEA8000, co-simulation du firmware
LOCI, LOCI-USB réelle et sélecteur de backends LOCI (`loci_backend.c`,
`loci_emu.c`, `loci_neo.c`, `loci_hw*.c`), disquettes HTTP, interface SDL
(rendu, son, OSD, menu F1), débogueur, gdbstub, API de contrôle, Cast/HTTP,
captures AVI/images, traces/profilage, CLI, hostfs, fast-load et auto-frappe.

## Fichiers ajoutés par le port

| Fichier | Contenu | Origine |
|---|---|---|
| `phosphoric_stubs.c` | Fonctions vides pour les cartes exclues et le disque HTTP, jamais appelées car ces cartes sont absentes | Signatures recopiées des en-têtes de Phosphoric |
| `oric_machine.c` | Callbacks bus/IRQ/PSG/clavier, `emulator_init`, boucle de trame, chargement ROM/TAP/disquettes, étape LOCI, bouton Action, rapport clavier HID, arrêt (`emulator_cleanup`, branche LOCI) | **Extrait de `src/main.c` de Phosphoric** (`main_setup_*`, `main_loci_mounts` pour `locidisk=`, `sdl_function_key` F8 et `SDL_KEYUP`) et de `src/io/loci_glue.c` (`loci_sync_kbd_from_sdl`), uniquement par suppression de branches (marquées `[port]`) ; plus de petites fonctions d'accès en fin de fichier, écrites pour le port |
| `disquette.c/.h` | Réécriture sur la carte SD des pistes modifiées des `.dsk` (LOCI et Microdisc), 2 s après la dernière écriture de l'Oric, par le cœur 2 ; réécriture de LOCI par Phosphoric (2.31.17, cœur 1) neutralisée (`--wrap` de `loci_dsk_open`, `loci_dsk_tick`, `loci_dsk_write`) | Écrit pour le port, sauf `mfm_crc16` et `mfm_inject_track`, **copiées de `src/storage/sedoric.c`** de Phosphoric (fonctions statiques) ; `decoder` reprend le décodage de `sedoric_load` (même fichier) sur un contenu lu par FatFs (le cœur 2 n'a pas stdio) |
| `oric_machine.h` | API C opaque entre la machine et le kernel (le C++ ne voit aucun en-tête de Phosphoric, qui utilise `_Atomic`) | Écrit pour le port |
| `newlib_compat.c` | `access()` (pour `card_microdisc.c`), `popen()`/`pclose()` et `getifaddrs()` (pour `serial_picowifi.c`, échec propre), absentes de circle-newlib | Écrit pour le port |
| `compat/ifaddrs.h` | `<ifaddrs.h>`, absent de circle-newlib | Écrit pour le port (déclarations POSIX/BSD habituelles) |
| `journal.cpp`, `journal.h` | Journal de Phosphoric dans `oric/journal.txt`, en mémoire puis écrit par le cœur 0 | Écrit pour le port |
| `netrelay.cpp`, `netrelay.h` | Sockets et fermetures de fichiers de l'émulation (cœur 1) exécutés par le cœur 0 (`--wrap` de l'éditeur de liens) | Écrit pour le port |
| `tftp.cpp`, `tftp.h` | Serveur TFTP de la carte SD (`tftp=`) : fichiers en mémoire, carte touchée entre deux trames, remplacement par renommage, disquettes montées protégées | Écrit pour le port, sur `CTFTPDaemon` de Circle (`lib/net/tftpdaemon.cpp`) ; appels de FatFs comme Circle `addon/tftpfileserver/tftpfatfsfileserver.cpp` |
| `carte.cpp`, `carte.h` | Accès à la carte (et aux clés USB de la Pi, `USB:`/`USB2:`) depuis le réseau, commun à TFTP, à la page web et à WebDAV : client autorisé, noms, liste, lecture, remplacement par renommage, effacement, dossiers, déplacement, copie, disquettes montées protégées | Écrit pour le port (repris de `tftp.cpp`) |
| `dav.cpp`, `dav.h` | Serveur WebDAV de la carte (`dav=`, classe 1, sans verrous) : liste, lecture, envoi, effacement, dossiers, déplacement, copie ; une tâche par connexion, connexions persistantes | Écrit pour le port ; écoute et tâches de connexion reprises de `CHTTPDaemon` de Circle (`lib/net/httpdaemon.cpp`, GPL-3.0) |
| `banc-dav/` | Banc natif de `dav.cpp` et `carte.cpp` (Linux) : Circle et FatFs remplacés par des threads, sockets et fichiers POSIX ; essais avec `gio` et `curl` | Écrit pour le port, hors noyau |
| `web.cpp`, `web.h` | Page web de la carte SD (`web=`) : liste (clés USB comprises), liste en texte pour un script (`/l/`), lecture, envoi, état, redémarrage | Écrit pour le port, sur `CHTTPDaemon` de Circle (`lib/net/httpdaemon.cpp`), dérivé comme Circle `sample/21-webserver` |
| `cles.cpp`, `cles.h` | Clés USB de la Pi servies par LOCI : volumes `USB:`/`USB2:` montés au branchement, démontés au retrait ; `statvfs` des volumes FatFs | Écrit pour le port (FatFs et diskio de Circle `addon/fatfs`) |
| `mdns.cpp`, `mdns.h` | mDNS : réponse pour `nom.local`, recherche des noms en `.local` (TFTP, modem) | Écrit pour le port (RFC 1035 et 6762) ; ouverture de la socket comme Circle `lib/net/mdnsdaemon.cpp` |
| `main.cpp` | Point d'entrée | **Copie à l'identique** de circle-stdlib `samples/03-stdio-fatfs/main.cpp` |
| `kernel.h` | Classe du kernel | Structure reprise de circle-stdlib `samples/03-stdio-fatfs/kernel.h` |
| `kernel.cpp` | Cœur 0 (clavier USB, son HDMI, Wi-Fi, cadence 50 Hz, arrêt Ctrl+Alt+Fin) et cœur 1 (émulation), affichage `pixels=` / `couleurs=` | Motifs repris de circle-stdlib `samples/03-stdio-fatfs` (application, SD, stdio) et `include/circle_stdlib_app.h` (`CStdlibAppNetwork`, démarrage du Wi-Fi), Circle `doc/multicore.txt` (`CMultiCoreSupport`), Circle `sample/08-usbkeyboard` (clavier brut, branchement à chaud), Circle `sample/34-sounddevices` (son HDMI en file d'attente) ; table clavier = `qwerty_tab` de Phosphoric `src/io/keyboard.c` (d'après Oricutron), transposée en codes HID USB ; touches F5 / Maj+F5 / F8 comme Phosphoric `main.c` ; rapport HID brut transmis à LOCI comme `loci_sync_kbd_from_sdl` |
| `Makefile` | Construction de `kernel.img` | Repris de circle-stdlib `samples/03-stdio-fatfs/Makefile` |
| `sdcard/cmdline.txt`, `sdcard/config.txt`, `sdcard/oric.cfg`, `sdcard/wpa_supplicant.conf` | Options de démarrage, modèle de configuration Wi-Fi | Écrits pour le port (options Circle documentées dans `doc/cmdline.txt` de Circle) |
| `faire_archive.sh`, `sdcard/LISEZMOI.txt`, `sdcard/README.txt`, `sdcard/contenu.txt` | Archive d'une version publiée (installateurs, noyau, firmware de la Pi et Wi-Fi, modèles, `locirom`, licences, disquettes et cassettes du manifeste `contenu.txt` ; pas de ROM de l'Oric), notices en français et en anglais | Écrits pour le port |
| `sdcard/installer.sh`, `sdcard/installer.ps1`, `sdcard/installer.cmd` | Installation de la carte depuis Linux, macOS, Raspberry Pi OS (sh) ou Windows (PowerShell) : format vérifié, copie, ROM de l'Oric téléchargées, réglages, mise à jour | Écrits pour le port |
| `importer_phosphoric.sh` | Copie des fichiers de Phosphoric depuis un clone | Écrit pour le port |
| `carte.sh` | Carte SD et clés USB de la Pi depuis la RPI 400 : liste, envoi vérifié, lecture, journal (curl, tftp-hpa) | Écrit pour le port |

Versions validées : circle-stdlib `4fbab62` (2026-09-25), Circle `7a81e1b`
(Step51.1.1), avec `arm-none-eabi-gcc` 12.2.1. circle-stdlib configuré
`./configure -r 3 -o ARM_ALLOW_MULTI_CORE`.

## Fichiers joints à l'archive (hors dépôt)

Ni dans Git ni compilés : copiés dans l'archive par `faire_archive.sh`
d'après `sdcard/contenu.txt` (source et SHA-256 de chacun), gardés dans
`contenu/`. Tous ont démarré au banc natif (Phosphoric 2.31.25).

| Fichier sur la carte | Contenu | Auteur, licence | Origine |
|---|---|---|---|
| `oric/loci/basic11b.rom`, `microdis.rom` | ROM de l'Atmos (BASIC 1.1b) et du Microdisc | © Tangerine / Oric ; **non jointes** : téléchargées par l'installateur, SHA-256 vérifié | <https://github.com/jedeoric/basic> (`original/`), <https://github.com/MiSTer-devel/Oric_MiSTer> et <https://github.com/sockitfpga/Oric_Sockit> (`rtl/rom/`), commits fixés dans `installer.sh` |
| `oric/loci/cpa-en.dsk`, `oric/usb/cpa/*.dsk` | CP/A V0.9.3, disquette système et disquettes examples, anim, logo, notes, project (anglais) | © Pierre, MIT (`licences/cpa-MIT.txt`) | <https://github.com/drpsy77/cpa-oric/releases/tag/V0.9.3> |
| `oric/loci/locifm.tap` | LOCI File Manager v2.0.1 | © Xander Mol, GPL-3.0 | <https://github.com/xahmol/locifilemanager-v2> |
| `oric/loci/sedoric3.dsk` | Sedoric 3.0, disquette vierge (écran : « © 1999 Rhetoric Software ») | Oric International, puis Ray McLaughlin ; diffusée librement par la communauté | Oricutron de la RPI 400 |
| `oric/usb/dsk/1337.dsk` | 1337 | Defence Force, gratuit | Oricutron de la RPI 400 |
| `oric/usb/dsk/pulsoids.dsk`, `zebulon.dsk`, `magnetix.dsk`, `dpanic.dsk`, `zipnzap.dsk`, `tetrisgb.dsk` | Pulsoids (2002), Zebulon (1992), Magnetix (1994), Don't Panic (1992), Zip'n'Zap, Tetris GB | Jonathan Bristow (Twilighte, JCB, Mirage Software), diffusés gratuitement | Oricutron de la RPI 400 |
| `oric/usb/dsk/quintess.dsk` | Démonstration (Quintessential de VIP) | ses auteurs, diffusion gratuite | Oricutron de la RPI 400 |
| `oric/usb/dsk/ny2019.dsk` | Concours du Club Europe Oric, Nouvel An 2019, disque 1 (Sedoric 4.0) : QuantumFX (Dbug), Cross-Shoot (Fabrizio), Electoric (Laurent), Hitoric et LightsOut (RomualdL), Jazz Oric et Visucar (André C.), **Oric Jewel** (Drpsy, auteur de ce dépôt, et TotoShampoin) | leurs auteurs ; disque diffusé gratuitement par le CEO ; Sedoric 4.0 © CEO et André Chéramy | fourni par Pierre (18/12/2026) |
| `oric/usb/dsk/pd1to50.dsk` | Bibliothèque de 72 programmes du domaine public (Sedoric) | domaine public | Oricutron de la RPI 400 |
| `oric/usb/tap/edge-a.tap`, `edge-b.tap` | Edge pour Oric, séries A et B (16 niveaux chacune) | © 2017 Drpsy (Pierre, auteur de ce dépôt) et TotoShampoin ; joints par leur auteur | <https://github.com/drpsy77/Oric-Edge-complete> (`EdgeV3.0/BUILD`, commit fb1c68a) ; sources de la V2.0 sous GPL-3.0 : <https://github.com/drpsy77/ORIC> |
| `oric/usb/tap/oricium.tap`, `4kkong.tap` | Oricium 1.2, 4K Kong | Defence Force, gratuits | cpa-oric `archives/`, Oricutron de la RPI 400 |
| `oric/usb/tap/im.tap`, `stormlord.tap`, `tol-demo.tap` | Impossible Mission (2010), Stormlord (2010), Times of Lore (démo) | Twilighte (Defence Force), gratuits | Oricutron de la RPI 400 |
| `oric/usb/tap/godilloric.tap` | Godilloric | son auteur, diffusion gratuite | Oricutron de la RPI 400 |

Les jeux commerciaux des années 1980 présents dans ces dossiers (Xenon,
Zorgons, Krillys...) sont écartés : seuls des titres que leurs auteurs
diffusent gratuitement sont joints. Ce classement vient des écrans de titre
et de la mémoire de la communauté : à confirmer titre par titre avant une
diffusion large — ce n'est pas un avis juridique.

## Licences

Phosphoric est sous EUPL-1.2, Circle et circle-stdlib sous GPL-3.0. L'EUPL-1.2
liste la GPL-3.0 parmi ses licences compatibles (annexe), ce qui permet de
distribuer l'ensemble combiné sous GPL-3.0. À confirmer avant toute
publication si tu as un doute — ce n'est pas un avis juridique.
