ORIC ON RASPBERRY PI — version @VERSION@
=================================

(Français : voir LISEZMOI.txt)

A Raspberry Pi 3B+ or Zero 2 W becomes an Oric Atmos with its LOCI
cartridge: no Linux, it boots straight into the Oric in a few seconds.
Emulator: Phosphoric @PHOSPHORIC@ (bmarty), bare metal on Circle.
Sources: https://github.com/drpsy77/oric-rpi

1. INSTALL (five minutes)
-------------------------
You need a micro-SD card in FAT32 (MBR table), an HDMI display, a USB
keyboard. Unzip the whole archive on your computer, insert the card, then:

    Windows                 double-click installer.cmd
    Linux, Mac, Raspberry   sh installer.sh        (in a terminal)

The installer:
  - checks the card's format and tells you how to format it if needed
    (it never formats anything itself);
  - copies the files and downloads the two Oric ROMs (not included:
    copyright; checksums verified);
  - asks three questions: AZERTY or QWERTY keyboard, network (none, Wi-Fi,
    cable), computer allowed to see the card over the network;
  - ejects the card.
Put the card in the Pi, plug in the display and keyboard, then power.

Boot CP/A instead of BASIC:   sh installer.sh --cpa
                              installer.cmd -cpa
Run again on an installed card, the installer updates it (kernel,
firmware) and leaves settings and disks alone.

Card not formatted right? Raspberry Pi Imager
(https://www.raspberrypi.com/software/), operating system "Erase" (format
card as FAT32), then "Write": MBR and FAT32, whatever the card's size.

Without the installer: copy the CONTENTS of carte/ to the root of the card
and add basic11b.rom and microdis.rom (Oricutron's) to oric/loci/.

Messages on the Oric side (log, shutdown message, setting names) are in
French; "carte" means card.

2. FIRST STEPS
--------------
The Pi boots to BASIC, like an Oric with its LOCI.
  F8  = LOCI button: the menu (disks, tapes, ROM). Arrows and Space to
        choose, Esc to restart the Oric with that choice, Return to go
        back where you were.
  F5  = reset              F12 = performance measurement (oric/perf.txt)
  Ctrl+Alt+Del = reboot the Pi
  Ctrl+Alt+End = SHUTDOWN: wait for "Oric arrete : vous pouvez
                 debrancher." before cutting power (the Pi writes to the
                 card while running: disks, log).

What the card holds, as seen from the LOCI menu:
  0: (LOCI's memory, folder oric/loci on the card)
      sedoric3.dsk    Sedoric 3, a blank disk ready to use
      cpa-en.dsk      CP/A, a "CP/M-like" system for the Oric (see 3)
      locifm.tap      LOCI File Manager
  1: (the "USB stick", folder oric/usb on the card)
      dsk/            ten disks: 1337, Pulsoids, Zebulon, Magnetix,
                      Don't Panic, Zip'n'Zap, Tetris, a demo, the CEO
                      NY2019 contest (ny2019: key 1, then eight
                      programs, Oric Jewel is number 7), a
                      library of public-domain programs
      tap/            eight tapes: Edge (two packs of 16 levels, edge-a
                      then edge-b, much harder), Oricium, Impossible
                      Mission, Stormlord, 4K Kong, Times of Lore (demo),
                      Godilloric
      cpa/            the other CP/A disks
  (with the network on, the modem takes number 1: and the stick becomes 2:)

A disk game: F8, Microdisc "on", A: = the disk, Esc.
A tape game: F8, Cassette "on", tap: = the tape, Esc; it loads by itself
(otherwise CLOAD"" then Return).
Add your own: .dsk and .tap files in oric/usb/ (no accented letters in
names, ten per folder at most: the menu gets slow beyond that).

Real USB sticks (FAT or exFAT), two at most: plugged into the Pi and
removed while running, they come after the card's "stick" in the menu. A
disk mounted from a stick stays usable once the stick is removed; what was
written to it is carried over when the same stick comes back. A USB mouse
is seen through LOCI's mouse API.

Raspberry Pi Zero 2 W: a single USB port (the one marked USB, not PWR);
you need a micro-USB OTG adapter (or a small hub) and a mini-HDMI cable.
The 3B+ runs hot (two cores are always busy): use a well-seated heatsink
or a ventilated case. Too hot, it slows down and the sound breaks up.

3. CP/A: A WORKSTATION ON THE ORIC
----------------------------------
Installed with --cpa, the Pi boots CP/A (A> prompt). Otherwise: F8,
Microdisc "on", A: = 0: cpa-en.dsk, Esc. Things to try:
    DIR               what's on the disk
    HELP              help pages (HELP COPY: the page of a command)
    CMDER             full-screen file manager (Esc to quit)
    EDIT TEST.TXT     full-screen text editor
    USBDIR            LOCI's stick seen from CP/A
    USBMOUNT B: CPA/EXAMPLES.DSK          mount a disk from the stick
The FUNCT key (Alt) opens the menus everywhere. The disks in oric/usb/cpa/
each start on their own tools: examples (GRAPHER, a language for games,
and the assembler: GRXASM SNAKE, ASM SNAKE, SNAKE), anim (DEMO: pictures
and animations), logo (LOGO DEMO), notes (writing), project (blank, for
your work).
With the network: REMOTE <computer> gives the Oric's console remotely
(remote.py daemon from cpa-oric), TERM is a terminal for the modem.
All about CP/A: https://github.com/drpsy77/cpa-oric

4. NETWORK
----------
Chosen at installation (or by hand, see 5). The Pi answers to the name
oric.local; its address is written in oric/journal.txt; time is set by
NTP. LOCI's Wi-Fi modem is then there for the Oric.

The authorised computer sees the card WHILE the Oric is running:
    http://oric.local/          web page: listing, download, upload,
                                machine status, reboot
    dav://oric.local:81/        network folder (file manager): copy,
                                delete, rename
No password: trusted network only. A mounted disk can be read, not
replaced. If the page refuses access, the computer is not recognised by
its name: use its address (tftp=192.168.x.y).

5. SETTINGS BY HAND
-------------------
cmdline.txt (a single line), written by the installer. Example:
    width=590 height=448 loci=1 rom=oric/loci/basic11b.rom socmaxtemp=70
  keymap=FR                  AZERTY keyboard (absent: QWERTY)
  rom=oric/loci/basic11b.rom boot to BASIC (absent: LOCI menu)
  locidisk=0:/cpa-en.dsk     instead of rom=: boot from that disk
  modem=1                    network and LOCI modem (Wi-Fi:
                             wpa_supplicant.conf; reseau=ethernet: cable)
  tftp=name-or-address web=80 dav=81     card over the network
oric/loci/oric.cfg: the other settings (colours, pixel shape, USB sticks,
    clock...), each described in a comment (French); editable from the
    Oric (0:ORIC.CFG).
config.txt: display mode (50/60 Hz, 720p, 1080p, 576p), pick one of the
    commented blocks.

6. CONTENTS AND LICENCES
------------------------
installer.sh installer.cmd installer.ps1    installers
carte/                                      what goes on the card:
  bootcode.bin start.elf fixup.dat   Raspberry Pi firmware (Broadcom,
                                     LICENCE.broadcom), revision 2025-08-20
  bcm2710-rpi-zero-2-w.dtb           Zero 2 W device tree (COPYING.linux);
                                     ignored by the 3B+
  kernel8-32.img                     the emulator
  config.txt cmdline.txt             settings
  wpa_supplicant.conf firmware/      Wi-Fi only
  oric/                              the Oric's files
  licences/                          EUPL-1.2 (oric-rpi, Phosphoric),
                                     GPL-3.0 (Circle, circle-stdlib), MIT (CP/A)

The kernel links Circle and circle-stdlib (GPL-3.0). Corresponding
sources: oric-rpi at tag v@VERSION@, Phosphoric @COMMIT@ (@PHOSPHORIC@), circle-stdlib
@STDLIB@ (Circle @CIRCLE@), with the settings of preparer_circle.sh —
build instructions in the repository's README.
LOCI File Manager: Xander Mol, GPL-3.0,
https://github.com/xahmol/locifilemanager-v2 . CP/A: MIT licence.
Games and demos belong to their authors (Defence Force, Twilighte and
others), who distribute them free of charge; list and origin in
SOURCES.md in the repository.

Thanks to bmarty (Phosphoric), Sodiumlightbaby (LOCI and its ROM),
R. Stange (Circle), S. Mühlstrasser (circle-stdlib), Xander Mol (LOCI FM).
