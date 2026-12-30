//
// netrelay.cpp — Réseau et fermetures de fichiers du cœur 1 exécutés sur le cœur 0
//
// Écrit pour le port (voir netrelay.h). Chaque fonction détournée (__wrap_x)
// appelle l'originale (__real_x) directement sur le cœur 0, ou la confie au
// cœur 0 depuis le cœur 1 : une seule demande à la fois (seul le cœur 1 en
// fait), le cœur 1 attend activement la réponse.
//
// circle-newlib ne gère pas O_NONBLOCK sur les sockets (fcntl répond
// ENOSYS) ; le modem en a besoin pour lire sans attendre. Le relais retient
// donc l'option pour chaque socket et lit alors par recv (MSG_DONTWAIT).
//
// Connexions TCP établies (connect, accept) : pas de relais pour les données.
// Sans cadence, l'ACIA interroge le modem toutes les 32 cycles (poll, read) :
// des dizaines de milliers d'allers-retours par seconde. Le cœur 0 lit donc
// lui-même chaque connexion (recv non bloquant) dans une file, et envoie ce
// que le cœur 1 a mis dans une autre ; le cœur 1 ne consulte que ces files
// (un écrivain, un lecteur, sans verrou). poll, read et write sur ces sockets
// ne quittent plus le cœur 1. La pile TCP de Circle rend un segment entier à
// chaque lecture, le reste étant perdu (circle/net/socket.h : « at least
// FRAME_BUFFER_SIZE ») : le cœur 0 ne lit que si la file a cette place. File
// pleine, il ne lit plus et la fenêtre TCP retient l'émetteur.
//
// Émission groupée : le modem écrit octet par octet, et Circle fait un paquet
// de chaque send. Le cœur 0 attend donc un court silence avant d'envoyer
// (voir TX_SILENCE_US) : un paquet par salve de l'Oric.
//
// Coupure : l'envoi n'attend jamais (MSG_DONTWAIT). La file d'émission de
// Circle garde chaque octet jusqu'à son acquit ; elle est repérée au premier
// envoi de la connexion (__wrap de CNetBufferQueue::Enqueue). Rien d'acquitté
// depuis TX_STALL_US : connexion coupée, le modem répond NO CARRIER et REMOTE
// (CP/A) rappelle seul.
//
#include "netrelay.h"
#include "mdns.h"
#include "journal.h"

#include <circle/multicore.h>
#include <circle/net/netbuffer.h>
#include <circle/net/netbufferqueue.h>
#include <circle/netdevice.h>
#include <circle/sched/task.h>
#include <circle/string.h>
#include <circle/synchronize.h>
#include <circle/timer.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <string.h>

#define MAX_FDS		64

static volatile bool s_bNetReady;
static unsigned char s_FdFlags[MAX_FDS];	// SOCKET, NONBLOCK, STREAM
#define FD_SOCKET	0x01
#define FD_NONBLOCK	0x02
#define FD_STREAM	0x04	// SOCK_STREAM

static bool IsSocket (int fd)
{
	return fd >= 0 && fd < MAX_FDS && (s_FdFlags[fd] & FD_SOCKET);
}

// Files d'une connexion TCP. Compteurs libres (différence = remplissage).
#define RX_SIZE		8192	// puissances de 2
#define TX_SIZE		4096

// Envoi de la file d'émission : après TX_SILENCE_US sans nouvel octet, ou dès
// TX_GROUP octets, ou TX_MAX_US après le premier octet vu (flot continu). Le
// 29/12/2026, console à distance de CP/A : un paquet par octet, des paquets
// manquants dans ces rafales, et Circle ne renvoie qu'après 1 s, puis 2 s.
#define TX_SILENCE_US	2000
#define TX_MAX_US	20000
#define TX_GROUP	512

// Coupure : Circle renvoie un paquet perdu 0,3, 0,9, 2,1, 4,5 puis 9,3 s
// après son départ (MIN_RTO à 0,3 s, circle-patchs/tcp-min-rto.patch) ; une
// panne brève du réseau (~7 s en Wi-Fi) est donc rattrapée avant.
// Au-delà de TX_PENDING octets non acquittés, la suite reste dans la file du
// relais. Le 29/12/2026, le Send de Circle, qui attend sous 64 Ko, a arrêté le
// cœur 0 (et l'Oric) jusqu'à 36 min.
#define TX_STALL_US	16000000
#define TX_PENDING	32768

struct TStream
{
	volatile bool bActive;		// le cœur 0 lit et envoie (connexion établie)

	// Réception : le cœur 0 écrit, le cœur 1 lit
	volatile unsigned nRxIn, nRxOut;
	volatile bool bRxEnd;		// plus rien ne viendra : nRxErrno (0 = fin)
	volatile int nRxErrno;
	unsigned char Rx[RX_SIZE];

	// Émission : le cœur 1 écrit, le cœur 0 envoie
	volatile unsigned nTxIn, nTxOut;
	volatile int nTxErrno;		// échec d'un envoi, rendu au write suivant
	unsigned char Tx[TX_SIZE];
	bool bTxWaiting;		// cœur 0 : des octets attendent le silence
	unsigned nTxSeen;		// nTxIn au dernier passage
	unsigned nTxFirst, nTxLast;	// heure du premier octet vu, du dernier (µs)
	CNetBufferQueue *pCircleQueue;	// cœur 0 : octets non acquittés (0 : pas d'envoi)
	unsigned nTxAcked;		// octets acquittés au dernier passage
	unsigned nTxProgress;		// heure du dernier acquit, ou file vide (µs)
	unsigned nTxChecked;		// heure du dernier passage (µs)
};
static TStream *s_pStream[MAX_FDS];
static unsigned s_nActiveStreams;	// cœur 0

// La file de fd, pour un appel du cœur 1 (le cœur 0 passe par les originales)
static TStream *Stream (int fd)
{
	if (!IsSocket (fd) || CMultiCoreSupport::ThisCore () == 0)
	{
		return 0;
	}
	TStream *p = s_pStream[fd];
	return p != 0 && p->bActive ? p : 0;
}

// ── Demande au cœur 0 ────────────────────────────────────────────────────

struct TJob;

struct TRelayRequest
{
	long (*pCall) (void *pArgs);	// appel fait dans la boucle du cœur 0
	void *pArgs;
	TJob *pJob;			// ou appel long fait dans une tâche (voir TJob)
	long nResult;
	int nErrno;
};

static TRelayRequest * volatile s_pRequest;
static volatile bool s_bDone;

// Cœur 1 : confie la demande au cœur 0 et attend la réponse
static long RelayRequest (TRelayRequest *pRequest)
{
	s_bDone = false;
	DataMemBarrier ();
	s_pRequest = pRequest;
	while (!s_bDone)
	{
		// attente active : le cœur 0 exécute l'appel
	}
	DataMemBarrier ();

	errno = pRequest->nErrno;
	return pRequest->nResult;
}

static long Relay (long (*pCall) (void *), void *pArgs)
{
	if (CMultiCoreSupport::ThisCore () == 0)
	{
		return pCall (pArgs);
	}

	TRelayRequest Request = {pCall, pArgs, 0, 0, 0};
	return RelayRequest (&Request);
}

// Cœur 0 : réponse rendue au cœur 1, qui repart
static void Answer (TRelayRequest *pRequest, long nResult, int nErrno)
{
	pRequest->nResult = nResult;
	pRequest->nErrno = nErrno;
	s_pRequest = 0;
	DataMemBarrier ();
	s_bDone = true;
}

// Appel de la boucle du cœur 0 en cours (page d'état : un appel qui rend la
// main à l'ordonnanceur et ne revient pas se voit là)
static long (* volatile s_pBusyCall) (void *);
static volatile unsigned s_nBusySince;

static void ServiceStreams (void);
static struct TJob * volatile s_pJob;	// appel long en cours (voir TJob)
static void ServiceJob (void);
static void StartJob (TRelayRequest *pRequest);
static void CleanAbandoned (void);

// Appel du cœur 0 plus long que ce seuil : noté au journal avec son nom.
// Le 06/12/2026 (vitrine), la boucle du cœur 0 est restée 3096 ms dans
// NetRelayService, l'Oric arrêté 3119 ms, sans une ligne au journal.
#define APPEL_LENT_MS	100
static const char *CallName (long (*pCall) (void *));
static void NoteSlow (const char *pName, int fd, unsigned nStart);

void NetRelayService (void)
{
	TRelayRequest *pRequest = s_pRequest;
	if (s_pJob != 0)
	{
		ServiceJob ();			// tâche en cours : sa réponse, ou le délai
	}
	else if (pRequest != 0 && pRequest->pJob != 0)
	{
		DataMemBarrier ();
		CleanAbandoned ();		// le cœur 1 attend
		StartJob (pRequest);		// sans attendre : réponse par ServiceJob
	}
	else if (pRequest != 0)
	{
		DataMemBarrier ();
		CleanAbandoned ();		// le cœur 1 attend

		s_nBusySince = CTimer::GetClockTicks ();
		s_pBusyCall = pRequest->pCall;
		errno = 0;
		long nResult = pRequest->pCall (pRequest->pArgs);
		int nErrno = errno;
		NoteSlow (CallName (pRequest->pCall), -1, s_nBusySince);
		s_pBusyCall = 0;

		Answer (pRequest, nResult, nErrno);
	}

	if (s_nActiveStreams > 0)
	{
		ServiceStreams ();
	}
}

void NetRelaySetReady (void)
{
	s_bNetReady = true;
}

// ── Files des connexions TCP ─────────────────────────────────────────────

extern "C"
{
ssize_t __real_recv (int fd, void *buf, size_t len, int flags);
ssize_t __real_send (int fd, const void *buf, size_t len, int flags);
}

// Cœur 0 : connexion établie, début de la lecture anticipée
static void StreamStart (int fd)
{
	if (fd < 0 || fd >= MAX_FDS || !(s_FdFlags[fd] & FD_STREAM))
	{
		return;
	}
	TStream *p = s_pStream[fd];
	if (p == 0)
	{
		p = s_pStream[fd] = new TStream;
	}
	p->nRxIn = p->nRxOut = 0;
	p->bRxEnd = false;
	p->nRxErrno = 0;
	p->nTxIn = p->nTxOut = 0;
	p->nTxErrno = 0;
	p->bTxWaiting = false;
	p->pCircleQueue = 0;
	DataMemBarrier ();
	p->bActive = true;
	s_nActiveStreams++;
}

// File d'émission de Circle (CTCPConnection::m_TxQueue, privée) : repérée
// pendant le premier envoi d'une connexion, oubliée quand Circle la détruit.
// Le send peut attendre un verrou et laisser passer d'autres tâches : le
// paquet doit contenir les octets envoyés.
static TStream *s_pCapture;
static const unsigned char *s_pCaptureData;
static unsigned s_nCaptureLen;

extern "C"
{
void __real__ZN15CNetBufferQueue7EnqueueEP10CNetBuffer (CNetBufferQueue *pQueue,
							CNetBuffer *pBuffer);
void __wrap__ZN15CNetBufferQueue7EnqueueEP10CNetBuffer (CNetBufferQueue *pQueue,
							CNetBuffer *pBuffer)
{
	if (   s_pCapture != 0
	    && CMultiCoreSupport::ThisCore () == 0
	    && CurrentExecutionLevel () == TASK_LEVEL
	    && pBuffer->GetLength () > 0
	    && pBuffer->GetLength () <= s_nCaptureLen
	    && memcmp (pBuffer->GetPtr (), s_pCaptureData, pBuffer->GetLength ()) == 0)
	{
		s_pCapture->pCircleQueue = pQueue;
		s_pCapture = 0;
	}
	__real__ZN15CNetBufferQueue7EnqueueEP10CNetBuffer (pQueue, pBuffer);
}

// Un destructeur rend « this » (ABI ARM)
void *__real__ZN15CNetBufferQueueD1Ev (CNetBufferQueue *pQueue);
void *__wrap__ZN15CNetBufferQueueD1Ev (CNetBufferQueue *pQueue)
{
	for (int fd = 0; fd < MAX_FDS; fd++)
	{
		if (s_pStream[fd] != 0 && s_pStream[fd]->pCircleQueue == pQueue)
		{
			s_pStream[fd]->pCircleQueue = 0;
		}
	}
	return __real__ZN15CNetBufferQueueD1Ev (pQueue);
}
}

// Octets envoyés que l'autre côté n'a pas acquittés
static unsigned StreamPending (TStream *p)
{
	return p->pCircleQueue != 0 ? p->pCircleQueue->GetBytesQueued () : 0;
}

// Cœur 0 : plus rien d'acquitté depuis TX_STALL_US ? Tant que la boucle du
// cœur 0 est elle-même arrêtée (plus de 1 s), le réseau l'est aussi : ce temps
// ne compte pas.
static bool StreamStalled (TStream *p)
{
	unsigned nNow = CTimer::GetClockTicks ();
	unsigned nPending = StreamPending (p);
	unsigned nAcked = p->nTxOut - nPending;
	if (nPending == 0 || nAcked != p->nTxAcked || nNow - p->nTxChecked > 1000000)
	{
		p->nTxAcked = nAcked;
		p->nTxProgress = nNow;
	}
	p->nTxChecked = nNow;
	return nNow - p->nTxProgress >= TX_STALL_US;
}

// Cœur 0 : coupure vue du modem : fin de la connexion en lecture (NO CARRIER
// tout de suite), erreur en écriture. Le modem ferme ensuite la socket.
static void StreamCut (int fd, TStream *p)
{
	JournalPrintf ("Relais : fd %d coupee, rien d'acquitte depuis %u s (%u octets en attente)\n",
		       fd, TX_STALL_US / 1000000, StreamPending (p));
	p->nTxErrno = ETIMEDOUT;
	if (!p->bRxEnd)
	{
		p->nRxErrno = 0;
		DataMemBarrier ();
		p->bRxEnd = true;
	}
}

// Cœur 0 : envoie ce que le cœur 1 a mis dans la file d'émission
static void StreamSend (int fd, TStream *p)
{
	while (p->nTxErrno == 0 && StreamPending (p) < TX_PENDING)
	{
		unsigned nOut = p->nTxOut;
		unsigned nCount = p->nTxIn - nOut;
		if (nCount == 0)
		{
			break;
		}
		DataMemBarrier ();
		unsigned nPos = nOut & (TX_SIZE-1);
		if (nCount > TX_SIZE - nPos)
		{
			nCount = TX_SIZE - nPos;
		}
		s_pCaptureData = p->Tx + nPos;
		s_nCaptureLen = nCount;
		s_pCapture = p->pCircleQueue == 0 ? p : 0;
		int nResult = __real_send (fd, p->Tx + nPos, nCount, MSG_DONTWAIT);
		s_pCapture = 0;
		if (nResult < 0)
		{
			p->nTxErrno = errno != 0 ? errno : EPIPE;
			break;
		}
		DataMemBarrier ();
		p->nTxOut = nOut + nResult;
	}
}

// Cœur 0 : la file d'émission est-elle à envoyer maintenant ?
static bool StreamSendDue (TStream *p)
{
	unsigned nIn = p->nTxIn;
	unsigned nCount = nIn - p->nTxOut;
	if (nCount == 0)
	{
		p->bTxWaiting = false;
		return false;
	}

	unsigned nNow = CTimer::GetClockTicks ();
	if (!p->bTxWaiting)
	{
		p->bTxWaiting = true;
		p->nTxSeen = nIn;
		p->nTxFirst = p->nTxLast = nNow;
	}
	else if (nIn != p->nTxSeen)
	{
		p->nTxSeen = nIn;
		p->nTxLast = nNow;
	}

	if (   nCount < TX_GROUP
	    && nNow - p->nTxLast < TX_SILENCE_US
	    && nNow - p->nTxFirst < TX_MAX_US)
	{
		return false;
	}
	p->bTxWaiting = false;
	return true;
}

// Cœur 0 : lit un segment s'il y a de la place pour lui
static void StreamReceive (int fd, TStream *p)
{
	static unsigned char Segment[FRAME_BUFFER_SIZE];

	if (p->bRxEnd || RX_SIZE - (p->nRxIn - p->nRxOut) < FRAME_BUFFER_SIZE)
	{
		return;
	}

	int nResult = __real_recv (fd, Segment, sizeof Segment, MSG_DONTWAIT);
	if (nResult > 0)
	{
		unsigned nIn = p->nRxIn;
		for (int i = 0; i < nResult; i++)
		{
			p->Rx[(nIn + i) & (RX_SIZE-1)] = Segment[i];
		}
		DataMemBarrier ();
		p->nRxIn = nIn + nResult;
	}
	else if (nResult == 0 || (errno != EWOULDBLOCK && errno != EAGAIN))
	{
		p->nRxErrno = nResult == 0 ? 0 : errno;
		DataMemBarrier ();
		p->bRxEnd = true;		// fin de la connexion ou erreur
	}
}

static void ServiceStreams (void)
{
	for (int fd = 0; fd < MAX_FDS; fd++)
	{
		TStream *p = s_pStream[fd];
		if (p != 0 && p->bActive)
		{
			// send et recv ne peuvent attendre ici que le verrou de la
			// table des fichiers de circle-newlib, tenu par _open
			unsigned nStart = CTimer::GetClockTicks ();
			if (StreamSendDue (p))
			{
				StreamSend (fd, p);
			}
			if (p->nTxErrno == 0 && StreamStalled (p))
			{
				StreamCut (fd, p);
			}
			NoteSlow ("send (file d'emission)", fd, nStart);
			nStart = CTimer::GetClockTicks ();
			StreamReceive (fd, p);
			NoteSlow ("recv (lecture anticipee)", fd, nStart);
		}
	}
}

// Cœur 0, avant la fermeture : envoie le reste, arrête la lecture
static void StreamStop (int fd)
{
	TStream *p = fd >= 0 && fd < MAX_FDS ? s_pStream[fd] : 0;
	if (p == 0 || !p->bActive)
	{
		return;
	}
	StreamSend (fd, p);
	p->bActive = false;
	s_nActiveStreams--;
}

// Cœur 1 : prêt à lire (données, fin ou erreur) ?
static bool StreamReadable (TStream *p)
{
	return p->nRxIn != p->nRxOut || p->bRxEnd;
}

// Cœur 1 : lecture dans la file ; attend si la socket est bloquante
static ssize_t StreamRead (int fd, TStream *p, void *buf, size_t len, int flags)
{
	if (len == 0)
	{
		return 0;
	}
	while (true)
	{
		bool bEnd = p->bRxEnd;		// avant les compteurs : fin posée après les données
		DataMemBarrier ();
		unsigned nOut = p->nRxOut;
		unsigned nCount = p->nRxIn - nOut;
		if (nCount > 0)
		{
			DataMemBarrier ();
			if (nCount > len)
			{
				nCount = len;
			}
			unsigned char *pBuf = (unsigned char *) buf;
			for (unsigned i = 0; i < nCount; i++)
			{
				pBuf[i] = p->Rx[(nOut + i) & (RX_SIZE-1)];
			}
			DataMemBarrier ();
			p->nRxOut = nOut + nCount;
			return nCount;
		}
		if (bEnd)
		{
			if (p->nRxErrno == 0)
			{
				return 0;
			}
			errno = p->nRxErrno;
			return -1;
		}
		if ((flags & MSG_DONTWAIT) || (s_FdFlags[fd] & FD_NONBLOCK))
		{
			errno = EWOULDBLOCK;
			return -1;
		}
		// socket bloquante : attente active, le cœur 0 remplit la file
	}
}

// Cœur 1 : écriture dans la file (attend la place) ; erreur d'un envoi
// précédent rendue ici, comme le ferait la pile TCP
static ssize_t StreamWrite (TStream *p, const void *buf, size_t len)
{
	const unsigned char *pBuf = (const unsigned char *) buf;
	size_t nDone = 0;
	while (nDone < len)
	{
		if (p->nTxErrno != 0)
		{
			if (nDone > 0)
			{
				break;
			}
			errno = p->nTxErrno;
			return -1;
		}
		unsigned nIn = p->nTxIn;
		unsigned nFree = TX_SIZE - (nIn - p->nTxOut);
		if (nFree == 0)
		{
			continue;		// file pleine : le cœur 0 envoie
		}
		DataMemBarrier ();
		if (nFree > len - nDone)
		{
			nFree = len - nDone;
		}
		for (unsigned i = 0; i < nFree; i++)
		{
			p->Tx[(nIn + i) & (TX_SIZE-1)] = pBuf[nDone + i];
		}
		DataMemBarrier ();
		p->nTxIn = nIn + nFree;
		nDone += nFree;
	}
	return nDone;
}

// ── Appels longs dans une tâche du cœur 0 (connect, getaddrinfo) ─────────
//
// Faits dans la boucle principale du cœur 0, ces appels l'arrêtaient le
// temps de leur réponse : le 27/11/2026, REMOTE relancé après REMOTE OFF,
// l'hôte n'a jamais vu l'appel ; plus de trames, de clavier (Ctrl+Alt+Suppr
// compris) ni de journal, courant coupé. Ils passent maintenant dans une
// tâche (une par appel) ; la boucle continue et rend la réponse au cœur 1
// quand la tâche a fini, ou un échec après le délai (ETIMEDOUT, EAI_AGAIN).
// Le cœur 1 attend toujours (l'Oric est arrêté pendant la composition, comme
// avant), mais repart : le modem répond NO CARRIER. Une tâche abandonnée
// finit seule ; sa socket (même établie trop tard : le close du modem est
// alors sans effet) et le résultat de getaddrinfo sont libérés par la boucle
// à une demande suivante du cœur 1, quand il attend : jamais pendant qu'il
// tourne (il ouvre et lit lui-même des fichiers par newlib, LOCI ; jusqu'ici
// aucune fermeture ne se faisait en même temps). Au journal : chaque appel,
// sa durée et son résultat.

#define CONNECT_DELAI_MS	15000
#define NOM_DELAI_MS		10000
#define MAX_ABANDONS		2	// tâches abandonnées encore en cours

extern "C"
{
int __real_connect (int fd, const struct sockaddr *addr, socklen_t len);
int __real_getaddrinfo (const char *node, const char *service,
			const struct addrinfo *hints, struct addrinfo **res);
int __real__close (int fd);
}

static int GetAddrInfo (const char *node, const char *service,
			const struct addrinfo *hints, struct addrinfo **res);

enum TJobKind { JobConnect, JobGetAddrInfo };

struct TJob
{
	TJobKind Kind;
	unsigned nStart;		// GetClockTicks (µs)
	volatile bool bDone;		// la tâche a fini (résultat ci-dessous)
	unsigned nDuration;		// ms
	long nResult;
	int nErrno;

	// connect
	int fd;
	unsigned char Addr[32];
	socklen_t nAddrLen;
	char Peer[32];			// adresse:port, pour le journal

	// getaddrinfo (copies : le cœur 1 repart avant une tâche abandonnée)
	char Node[128];
	char Service[16];
	bool bNode, bService, bHints;
	struct addrinfo Hints;
	struct addrinfo *pRes;
	struct addrinfo **ppRes;	// variable du cœur 1, remplie à la réponse
};

// Appel en cours et appels abandonnés : cœur 0 (boucle et tâches,
// l'ordonnanceur est coopératif : pas de verrou)
static TRelayRequest *s_pJobRequest;
static TJob *s_Abandoned[MAX_ABANDONS];
static unsigned s_nAbandons;

static unsigned MsSince (unsigned nStart)
{
	return (CTimer::GetClockTicks () - nStart) / 1000;
}

static void NoteSlow (const char *pName, int fd, unsigned nStart)
{
	unsigned nMs = MsSince (nStart);
	if (nMs < APPEL_LENT_MS)
	{
		return;
	}
	if (fd >= 0)
	{
		JournalPrintf ("Relais : %s fd %d en %u ms\n", pName, fd, nMs);
	}
	else
	{
		JournalPrintf ("Relais : appel %s en %u ms\n", pName, nMs);
	}
}

static bool IsAbandonedFd (int fd)
{
	for (unsigned i = 0; i < MAX_ABANDONS; i++)
	{
		TJob *j = s_Abandoned[i];
		if (j != 0 && j->Kind == JobConnect && j->fd == fd)
		{
			return true;
		}
	}
	return false;
}

// Cœur 0, boucle, le cœur 1 attendant une réponse : tâches abandonnées qui
// ont fini, socket fermée, résultat libéré
static void CleanAbandoned (void)
{
	for (unsigned i = 0; i < MAX_ABANDONS; i++)
	{
		TJob *j = s_Abandoned[i];
		if (j == 0 || !j->bDone)
		{
			continue;
		}
		if (j->Kind == JobConnect)
		{
			JournalPrintf ("Relais : connect fd %d vers %s abandonne, fini en %u ms (%s), socket fermee\n",
				       j->fd, j->Peer, j->nDuration,
				       j->nResult == 0 ? "etablie" : strerror (j->nErrno));
			__real__close (j->fd);
		}
		else
		{
			JournalPrintf ("Relais : getaddrinfo(%s) abandonne, fini en %u ms (%d)\n",
				       j->Node, j->nDuration, (int) j->nResult);
			if (j->nResult == 0 && j->pRes != 0)
			{
				freeaddrinfo (j->pRes);
			}
		}
		s_Abandoned[i] = 0;
		s_nAbandons--;
		delete j;
	}
}

class CRelayTask : public CTask
{
public:
	CRelayTask (TJob *pJob) : m_pJob (pJob)
	{
		SetName ("relais");
	}

	void Run (void)
	{
		TJob *j = m_pJob;
		errno = 0;
		if (j->Kind == JobConnect)
		{
			j->nResult = __real_connect (j->fd, (const struct sockaddr *) j->Addr,
						     j->nAddrLen);
		}
		else
		{
			j->nResult = GetAddrInfo (j->bNode ? j->Node : 0,
						  j->bService ? j->Service : 0,
						  j->bHints ? &j->Hints : 0, &j->pRes);
		}
		j->nErrno = errno;
		j->nDuration = MsSince (j->nStart);
		j->bDone = true;	// j relevé et libéré par la boucle
	}

private:
	TJob *m_pJob;
};

// Cœur 0, boucle : démarre la tâche de l'appel demandé par le cœur 1
static void StartJob (TRelayRequest *pRequest)
{
	TJob *j = pRequest->pJob;
	if (s_nAbandons >= MAX_ABANDONS)
	{
		// Pile réseau sans réponse : pas de tâche de plus (MAX_TASKS)
		JournalPrintf ("Relais : %u appels toujours sans reponse, %s refuse\n",
			       s_nAbandons, j->Kind == JobConnect ? "connect" : "getaddrinfo");
		bool bConnect = j->Kind == JobConnect;
		delete j;
		Answer (pRequest, bConnect ? -1 : EAI_AGAIN, ETIMEDOUT);
		return;
	}

	if (j->Kind == JobConnect)
	{
		JournalPrintf ("Relais : connect fd %d vers %s\n", j->fd, j->Peer);
	}
	j->nStart = CTimer::GetClockTicks ();
	s_pJob = j;
	s_pJobRequest = pRequest;
	new CRelayTask (j);		// démarre au prochain Yield ; détruite à la fin
}

// Cœur 0, boucle : réponse de la tâche, ou délai dépassé
static void ServiceJob (void)
{
	TJob *j = s_pJob;
	if (j == 0)
	{
		return;
	}
	unsigned nMs = MsSince (j->nStart);

	if (j->bDone)
	{
		if (j->Kind == JobConnect)
		{
			if (j->nResult == 0)
			{
				StreamStart (j->fd);
				JournalPrintf ("Relais : connect fd %d etablie en %u ms\n", j->fd, nMs);
			}
			else
			{
				JournalPrintf ("Relais : connect fd %d echec en %u ms (%s)\n",
					       j->fd, nMs, strerror (j->nErrno));
			}
		}
		else
		{
			if (j->nResult == 0)
			{
				*j->ppRes = j->pRes;
			}
			if (j->nResult != 0 || nMs >= 1000)
			{
				JournalPrintf ("Relais : getaddrinfo(%s) en %u ms (%d)\n",
					       j->Node, nMs, (int) j->nResult);
			}
		}
		s_pJob = 0;
		Answer (s_pJobRequest, j->nResult, j->nErrno);
		delete j;
		return;
	}

	unsigned nDelai = j->Kind == JobConnect ? CONNECT_DELAI_MS : NOM_DELAI_MS;
	if (nMs < nDelai)
	{
		return;
	}

	// Délai dépassé : le cœur 1 repart, la tâche finira seule
	for (unsigned i = 0; i < MAX_ABANDONS; i++)
	{
		if (s_Abandoned[i] == 0)
		{
			s_Abandoned[i] = j;	// place libre : vérifié par StartJob
			break;
		}
	}
	s_nAbandons++;
	s_pJob = 0;
	if (j->Kind == JobConnect)
	{
		JournalPrintf ("Relais : connect fd %d vers %s sans reponse en %u ms, abandonne\n",
			       j->fd, j->Peer, nMs);
		Answer (s_pJobRequest, -1, ETIMEDOUT);
	}
	else
	{
		JournalPrintf ("Relais : getaddrinfo(%s) sans reponse en %u ms, abandonne\n",
			       j->Node, nMs);
		Answer (s_pJobRequest, EAI_AGAIN, ETIMEDOUT);
	}
}

// Cœur 1 : appel long confié au cœur 0 (pJob rempli, libéré par le cœur 0)
static long RelayJob (TJob *pJob)
{
	TRelayRequest Request = {0, 0, pJob, 0, 0};
	return RelayRequest (&Request);
}

// ── Fonctions détournées ─────────────────────────────────────────────────

extern "C"
{

int __real_socket (int domain, int type, int protocol);
int __real_connect (int fd, const struct sockaddr *addr, socklen_t len);
int __real_bind (int fd, const struct sockaddr *addr, socklen_t len);
int __real_listen (int fd, int backlog);
int __real_accept (int fd, struct sockaddr *addr, socklen_t *len);
int __real_getsockname (int fd, struct sockaddr *addr, socklen_t *len);
int __real_getsockopt (int fd, int level, int name, void *value, socklen_t *len);
int __real_setsockopt (int fd, int level, int name, const void *value, socklen_t len);
int __real_poll (struct pollfd fds[], nfds_t nfds, int timeout);
int __real_getaddrinfo (const char *node, const char *service,
			const struct addrinfo *hints, struct addrinfo **res);
int __real__read (int fd, char *ptr, int len);
int __real__write (int fd, char *ptr, int len);
int __real__close (int fd);
int __real__fcntl (int fd, int cmd, ...);

// socket, accept : le descripteur obtenu est noté comme socket

struct TSocketArgs { int domain, type, protocol; };
static long CallSocket (void *p)
{
	TSocketArgs *a = (TSocketArgs *) p;
	return __real_socket (a->domain, a->type, a->protocol);
}
int __wrap_socket (int domain, int type, int protocol)
{
	if (!s_bNetReady)
	{
		errno = ENETDOWN;
		return -1;
	}
	TSocketArgs a = {domain, type, protocol};
	int fd = (int) Relay (CallSocket, &a);
	if (fd >= 0 && fd < MAX_FDS)
	{
		s_FdFlags[fd] = FD_SOCKET | (type == SOCK_STREAM ? FD_STREAM : 0);
	}
	return fd;
}

// connect, accept réussis : le cœur 0 commence la lecture anticipée
struct TAddrArgs { int fd; const struct sockaddr *addr; socklen_t len; };
static long CallConnect (void *p)
{
	TAddrArgs *a = (TAddrArgs *) p;
	int nResult = __real_connect (a->fd, a->addr, a->len);
	if (nResult == 0)
	{
		StreamStart (a->fd);
	}
	return nResult;
}
int __wrap_connect (int fd, const struct sockaddr *addr, socklen_t len)
{
	TAddrArgs a = {fd, addr, len};
	if (CMultiCoreSupport::ThisCore () == 0 || addr == 0 || len > sizeof ((TJob *) 0)->Addr)
	{
		return (int) Relay (CallConnect, &a);
	}

	// Cœur 1 : dans une tâche du cœur 0, avec délai (voir TJob)
	TJob *j = new TJob ();
	j->Kind = JobConnect;
	j->fd = fd;
	memcpy (j->Addr, addr, len);
	j->nAddrLen = len;
	if (addr->sa_family == AF_INET && len >= sizeof (struct sockaddr_in))
	{
		const unsigned char *ip = (const unsigned char *)
			&((const struct sockaddr_in *) addr)->sin_addr;
		const unsigned char *port = (const unsigned char *)
			&((const struct sockaddr_in *) addr)->sin_port;
		snprintf (j->Peer, sizeof j->Peer, "%u.%u.%u.%u:%u",
			  ip[0], ip[1], ip[2], ip[3], port[0] << 8 | port[1]);
	}
	else
	{
		strcpy (j->Peer, "?");
	}
	return (int) RelayJob (j);
}

static long CallBind (void *p)
{
	TAddrArgs *a = (TAddrArgs *) p;
	return __real_bind (a->fd, a->addr, a->len);
}
int __wrap_bind (int fd, const struct sockaddr *addr, socklen_t len)
{
	TAddrArgs a = {fd, addr, len};
	return (int) Relay (CallBind, &a);
}

struct TListenArgs { int fd, backlog; };
static long CallListen (void *p)
{
	TListenArgs *a = (TListenArgs *) p;
	return __real_listen (a->fd, a->backlog);
}
int __wrap_listen (int fd, int backlog)
{
	TListenArgs a = {fd, backlog};
	return (int) Relay (CallListen, &a);
}

struct TAddrOutArgs { int fd; struct sockaddr *addr; socklen_t *len; };
static long CallAccept (void *p)
{
	TAddrOutArgs *a = (TAddrOutArgs *) p;
	int nNew = __real_accept (a->fd, a->addr, a->len);
	if (nNew >= 0 && nNew < MAX_FDS)
	{
		s_FdFlags[nNew] = FD_SOCKET | FD_STREAM;
		StreamStart (nNew);
	}
	return nNew;
}
int __wrap_accept (int fd, struct sockaddr *addr, socklen_t *len)
{
	TAddrOutArgs a = {fd, addr, len};
	return (int) Relay (CallAccept, &a);
}

static long CallGetSockName (void *p)
{
	TAddrOutArgs *a = (TAddrOutArgs *) p;
	return __real_getsockname (a->fd, a->addr, a->len);
}
int __wrap_getsockname (int fd, struct sockaddr *addr, socklen_t *len)
{
	TAddrOutArgs a = {fd, addr, len};
	return (int) Relay (CallGetSockName, &a);
}

struct TSockOptArgs { int fd, level, name; void *value; socklen_t len; socklen_t *plen; };
static long CallGetSockOpt (void *p)
{
	TSockOptArgs *a = (TSockOptArgs *) p;
	return __real_getsockopt (a->fd, a->level, a->name, a->value, a->plen);
}
int __wrap_getsockopt (int fd, int level, int name, void *value, socklen_t *len)
{
	TSockOptArgs a = {fd, level, name, value, 0, len};
	return (int) Relay (CallGetSockOpt, &a);
}
static long CallSetSockOpt (void *p)
{
	TSockOptArgs *a = (TSockOptArgs *) p;
	return __real_setsockopt (a->fd, a->level, a->name, a->value, a->len);
}
int __wrap_setsockopt (int fd, int level, int name, const void *value, socklen_t len)
{
	TSockOptArgs a = {fd, level, name, (void *) value, len, 0};
	return (int) Relay (CallSetSockOpt, &a);
}

// recv, send : par les files sur une connexion établie, sinon relayés
struct TIOArgs { int fd; void *buf; size_t len; int flags; };
static long CallRecv (void *p)
{
	TIOArgs *a = (TIOArgs *) p;
	return __real_recv (a->fd, a->buf, a->len, a->flags);
}
ssize_t __wrap_recv (int fd, void *buf, size_t len, int flags)
{
	TStream *pStream = Stream (fd);
	if (pStream != 0)
	{
		return StreamRead (fd, pStream, buf, len, flags);
	}
	if (IsSocket (fd) && (s_FdFlags[fd] & FD_NONBLOCK))
	{
		flags |= MSG_DONTWAIT;
	}
	TIOArgs a = {fd, buf, len, flags};
	return Relay (CallRecv, &a);
}
static long CallSend (void *p)
{
	TIOArgs *a = (TIOArgs *) p;
	return __real_send (a->fd, a->buf, a->len, a->flags);
}
ssize_t __wrap_send (int fd, const void *buf, size_t len, int flags)
{
	TStream *pStream = Stream (fd);
	if (pStream != 0)
	{
		return StreamWrite (pStream, buf, len);
	}
	TIOArgs a = {fd, (void *) buf, len, flags};
	return Relay (CallSend, &a);
}

// poll : réponse sur place si tous les descripteurs sont des connexions
// établies (cas du modem, qui scrute sa socket) ; sinon relayé
static bool PollStreams (struct pollfd fds[], nfds_t nfds, int *pReady)
{
	int nReady = 0;
	for (nfds_t i = 0; i < nfds; i++)
	{
		TStream *p = Stream (fds[i].fd);
		if (p == 0)
		{
			return false;
		}
		fds[i].revents = 0;
		if ((fds[i].events & POLLIN) && StreamReadable (p))
		{
			fds[i].revents |= POLLIN;
		}
		if ((fds[i].events & POLLOUT)
		    && (p->nTxErrno != 0 || p->nTxIn - p->nTxOut < TX_SIZE))
		{
			fds[i].revents |= POLLOUT;
		}
		if (p->nTxErrno != 0)
		{
			fds[i].revents |= POLLERR;
		}
		if (fds[i].revents != 0)
		{
			nReady++;
		}
	}
	*pReady = nReady;
	return true;
}

struct TPollArgs { struct pollfd *fds; nfds_t nfds; int timeout; };
static long CallPoll (void *p)
{
	TPollArgs *a = (TPollArgs *) p;
	return __real_poll (a->fds, a->nfds, a->timeout);
}
int __wrap_poll (struct pollfd fds[], nfds_t nfds, int timeout)
{
	int nReady;
	if (nfds > 0 && PollStreams (fds, nfds, &nReady))
	{
		unsigned nStart = CTimer::GetClockTicks ();
		while (nReady == 0
		       && (timeout < 0 || CTimer::GetClockTicks () - nStart < (unsigned) timeout * 1000))
		{
			PollStreams (fds, nfds, &nReady);	// attente active
		}
		return nReady;
	}

	TPollArgs a = {fds, nfds, timeout};
	return (int) Relay (CallPoll, &a);
}

struct TAddrInfoArgs { const char *node, *service; const struct addrinfo *hints; struct addrinfo **res; };
}	// extern "C"

// Nom en .local (ATDT, HOSTS de CP/A) : inconnu du DNS de la box, trouvé
// par mDNS (mdns.cpp), puis passé en chiffres à circle-newlib
static int GetAddrInfo (const char *node, const char *service,
			const struct addrinfo *hints, struct addrinfo **res)
{
	if (node != 0 && IsLocalHostName (node))
	{
		CIPAddress Address;
		if (!COricMDNS::Resolve (node, &Address))
		{
			return EAI_NONAME;
		}
		CString Text;
		Address.Format (&Text);
		return __real_getaddrinfo (Text, service, hints, res);
	}
	return __real_getaddrinfo (node, service, hints, res);
}

extern "C"
{

static long CallGetAddrInfo (void *p)
{
	TAddrInfoArgs *a = (TAddrInfoArgs *) p;
	return GetAddrInfo (a->node, a->service, a->hints, a->res);
}
int __wrap_getaddrinfo (const char *node, const char *service,
			const struct addrinfo *hints, struct addrinfo **res)
{
	if (!s_bNetReady)
	{
		return EAI_AGAIN;
	}
	TAddrInfoArgs a = {node, service, hints, res};
	if (   CMultiCoreSupport::ThisCore () == 0
	    || (node != 0 && strlen (node) >= sizeof ((TJob *) 0)->Node)
	    || (service != 0 && strlen (service) >= sizeof ((TJob *) 0)->Service))
	{
		return (int) Relay (CallGetAddrInfo, &a);
	}

	// Cœur 1 : dans une tâche du cœur 0, avec délai (voir TJob)
	TJob *j = new TJob ();
	j->Kind = JobGetAddrInfo;
	j->bNode = node != 0;
	if (node != 0)
	{
		strcpy (j->Node, node);
	}
	j->bService = service != 0;
	if (service != 0)
	{
		strcpy (j->Service, service);
	}
	j->bHints = hints != 0;
	if (hints != 0)
	{
		j->Hints = *hints;
		j->Hints.ai_addr = 0;
		j->Hints.ai_canonname = 0;
		j->Hints.ai_next = 0;
	}
	j->ppRes = res;
	return (int) RelayJob (j);
}

// read, write, close, fcntl de newlib (bas niveau _read...) : seuls les
// sockets sont relayés (read et write par les files sur une connexion
// établie), sauf _close, relayé pour tout descripteur (il rend la main à
// l'ordonnanceur).

struct TRWArgs { int fd; char *ptr; int len; };
int __wrap__read (int fd, char *ptr, int len)
{
	if (!IsSocket (fd))
	{
		return __real__read (fd, ptr, len);
	}
	return (int) __wrap_recv (fd, ptr, len, 0);
}

static long CallWrite (void *p)
{
	TRWArgs *a = (TRWArgs *) p;
	return __real__write (a->fd, a->ptr, a->len);
}
int __wrap__write (int fd, char *ptr, int len)
{
	if (!IsSocket (fd))
	{
		return __real__write (fd, ptr, len);
	}
	TStream *pStream = Stream (fd);
	if (pStream != 0)
	{
		return (int) StreamWrite (pStream, ptr, len);
	}
	TRWArgs a = {fd, ptr, len};
	return (int) Relay (CallWrite, &a);
}

// close : le cœur 0 envoie le reste de la file et arrête la lecture avant
// (socket d'un connect abandonné : fermée par sa tâche, à sa fin)
static long CallClose (void *p)
{
	int fd = *(int *) p;
	if (IsAbandonedFd (fd))
	{
		JournalPrintf ("Relais : close fd %d differe (connect abandonne)\n", fd);
		return 0;
	}
	bool bStream = fd >= 0 && fd < MAX_FDS && s_pStream[fd] != 0 && s_pStream[fd]->bActive;
	unsigned nRx = bStream ? s_pStream[fd]->nRxIn - s_pStream[fd]->nRxOut : 0;
	unsigned nStart = CTimer::GetClockTicks ();
	StreamStop (fd);
	int nResult = __real__close (fd);
	if (!bStream)
	{
		NoteSlow (IsSocket (fd) ? "close (socket)" : "close (fichier)", fd, nStart);
	}
	if (bStream)
	{
		JournalPrintf ("Relais : close fd %d en %u ms (%u octets recus non lus)\n",
			       fd, MsSince (nStart), nRx);
	}
	return nResult;
}
int __wrap__close (int fd)
{
	int nResult = (int) Relay (CallClose, &fd);
	if (fd >= 0 && fd < MAX_FDS)
	{
		s_FdFlags[fd] = 0;
	}
	return nResult;
}

int __wrap__fcntl (int fd, int cmd, ...)
{
	va_list args;
	va_start (args, cmd);
	int arg = va_arg (args, int);
	va_end (args);

	if (IsSocket (fd))
	{
		// Seuls F_GETFL et F_SETFL (O_NONBLOCK) sont utilisés par le modem
		if (cmd == F_GETFL)
		{
			return O_RDWR | ((s_FdFlags[fd] & FD_NONBLOCK) ? O_NONBLOCK : 0);
		}
		if (cmd == F_SETFL)
		{
			if (arg & O_NONBLOCK)
			{
				s_FdFlags[fd] |= FD_NONBLOCK;
			}
			else
			{
				s_FdFlags[fd] &= ~FD_NONBLOCK;
			}
			return 0;
		}
	}

	return __real__fcntl (fd, cmd, arg);
}

// _open (fopen) : seulement mesuré. circle-newlib y garde le verrou tournant
// de sa table des fichiers pendant tout f_open ; send et recv du cœur 0
// (ServiceStreams) l'attendent alors sans rendre la main.
int __real__open (char *file, int flags, int mode);
int __wrap__open (char *file, int flags, int mode)
{
	unsigned nStart = CTimer::GetClockTicks ();
	int nResult = __real__open (file, flags, mode);
	unsigned nMs = MsSince (nStart);
	if (nMs >= APPEL_LENT_MS)
	{
		JournalPrintf ("Fichier : open(%s) en %u ms (coeur %u)\n",
			       file, nMs, CMultiCoreSupport::ThisCore ());
	}
	return nResult;
}

}

static const char *CallName (long (*pCall) (void *))
{
	return   pCall == CallClose ? "close"
	       : pCall == CallSocket ? "socket"
	       : pCall == CallConnect ? "connect"
	       : pCall == CallBind ? "bind"
	       : pCall == CallListen ? "listen"
	       : pCall == CallAccept ? "accept"
	       : pCall == CallGetSockName ? "getsockname"
	       : pCall == CallGetSockOpt ? "getsockopt"
	       : pCall == CallSetSockOpt ? "setsockopt"
	       : pCall == CallRecv ? "recv"
	       : pCall == CallSend ? "send"
	       : pCall == CallPoll ? "poll"
	       : pCall == CallWrite ? "write"
	       : pCall == CallGetAddrInfo ? "getaddrinfo"
	       : "appel";
}

// Cœur 0 : le cœur 1 attend une réponse du relais (sa trame ne finira pas
// avant) ; voir WaitEmulationIdle
bool NetRelayPending (void)
{
	return s_pRequest != 0 || s_pJob != 0;
}

// ── Page d'état ──────────────────────────────────────────────────────────

void NetRelayStatus (CString *pText)
{
	TJob *j = s_pJob;
	long (*pCall) (void *) = s_pBusyCall;
	if (j != 0)
	{
		pText->Format ("%s %s depuis %u ms", j->Kind == JobConnect ? "connect vers" : "getaddrinfo",
			       j->Kind == JobConnect ? j->Peer : j->Node, MsSince (j->nStart));
	}
	else if (pCall != 0)
	{
		pText->Format ("%s depuis %u ms", CallName (pCall), MsSince (s_nBusySince));
	}
	else
	{
		pText->Format ("libre");
	}
	if (s_nAbandons > 0)
	{
		CString More;
		More.Format (", %u appel(s) abandonne(s) en cours", s_nAbandons);
		pText->Append (More);
	}
}
