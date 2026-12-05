//
// netrelay.h — Réseau et fermetures de fichiers du cœur 1 exécutés sur le cœur 0
//
// La pile réseau de Circle et ses sockets passent par l'ordonnanceur
// coopératif, qui ne marche que sur le cœur 0 ; circle-newlib lui rend aussi
// la main à chaque fermeture de fichier (_close). Or le modem de Phosphoric
// (src/io/serial_picowifi.c) et LOCI appellent ces fonctions depuis
// l'émulation, sur le cœur 1. L'éditeur de liens (--wrap, voir Makefile) les
// détourne vers netrelay.cpp, qui les fait exécuter par le cœur 0.
// Phosphoric n'est pas modifié. Écrit pour le port.
//
#ifndef _netrelay_h
#define _netrelay_h

// Cœur 0, dans sa boucle : exécute l'appel en attente du cœur 1, s'il y en a un.
void NetRelayService (void);

// Cœur 0 : le réseau est prêt (CGlueNetworkInit fait). Avant, les sockets
// échouent proprement (ENETDOWN) : le modem répond NO CARRIER.
void NetRelaySetReady (void);

// Cœur 0 : vrai tant que le cœur 1 attend une réponse du relais, arrêté au
// milieu de sa trame (jusqu'à 15 s pour un connect). Une tâche qui attend la
// fin de la trame doit alors rendre la main : la réponse vient de la boucle
// principale (ou de la pile réseau, pour close).
bool NetRelayPending (void);

// Page d'état : appel du cœur 1 en cours (connect ou getaddrinfo dans leur
// tâche, ou appel de la boucle du cœur 0) et appels abandonnés après délai.
class CString;
void NetRelayStatus (CString *pText);

#endif
