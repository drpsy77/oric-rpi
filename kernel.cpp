//
// kernel.cpp — Kernel Circle de l'émulateur Oric (port de Phosphoric)
//
// Code d'intégration propre au port. Les motifs Circle sont repris de
// (GPL-3.0, voir SOURCES.md) :
//   - circle-stdlib samples/03-stdio-fatfs  : classe CStdlibAppStdio, SD + stdio
//   - Circle sample/08-usbkeyboard          : clavier USB en mode brut
//   - Circle sample/10-usbmouse             : souris USB (mouse1)
//   - Circle sample/34-sounddevices         : son HDMI via file d'attente Write()
// La table clavier est la table QWERTY de Phosphoric (src/io/keyboard.c,
// elle-même reprise d'Oricutron), transposée des codes SDL en codes HID USB.
//
// Options dans cmdline.txt (carte SD) :
//   width=590 height=448          taille du framebuffer (le GPU agrandit) :
//                                 590x448 pour pixels=tele, 240x224 pour carres
//   pixels=tele|carres            forme des points (défaut tele, 1,23:1)
//   couleurs=tele|pures           couleurs du téléviseur ou 00/FF (défaut tele)
//   saturation=100 luminosite=100 couleurs plus vives / plus claires (en %)
//   rouge=FF2A1A ...              une couleur imposée (RRGGBB) : noir, rouge,
//                                 vert, jaune, bleu, magenta, cyan, blanc
//   keymap=FR                     clavier AZERTY (A/Q, Z/W, M, ; : ù * ² !)
//   clavier=oric/azerty.kma       correspondance d'Oricutron (remplace la table)
//   rom=oric/basic11b.rom         ROM système (défaut)
//   diskrom=oric/microdis.rom     ROM du Microdisc  } les deux pour activer
//   disk=oric/xxx.dsk             disquette lecteur A } le Microdisc
//   tape=oric/xxx.tap             cassette, lue par CLOAD""
//   fdctiming=fast                Microdisc sans délais mécaniques
//                                 (défaut real = vitesse du vrai lecteur)
//   loci=1                        cartouche LOCI ; ROM par défaut : son menu
//   lociflash=oric/loci           mémoire flash interne « 0: » (défaut)
//   lociusb=oric/usb              clé USB « 1: » (défaut)
//   modem=1                       modem Wi-Fi de LOCI (picowifi de Phosphoric,
//                                 ACIA en $0380) ; firmware/ et
//                                 wpa_supplicant.conf à la racine de la carte
//                                 (sauf reseau=ethernet)
//   reseau=wifi|ethernet          liaison de la Pi pour modem=1 et tftp=
//                                 (défaut wifi) ; ethernet : prise de la 3B+
//                                 (LAN7515), sans firmware/ ni wpa_supplicant ;
//                                 cmdline.txt seulement (pas oric.cfg)
//   modemcadence=1                ACIA du modem cadencée sur son débit (9600
//                                 bauds, --loci-acia-pacing) ; défaut 0 : sans
//                                 cadence, comme LOCI
//   clesusb=apres|remplace|non    avec loci=1 : vraies clés USB de la Pi (deux,
//                                 FAT ou exFAT) servies par LOCI après lociusb
//                                 (défaut), ou la 1re à sa place ; branchement
//                                 et retrait à chaud (cles.cpp)
//   (souris USB : avec loci=1, vue par l'API de LOCI, comme une souris
//    branchée sur la cartouche ; branchement et retrait à chaud)
//   locidisk=0:/cpa-en.dsk        avec loci=1 : image montée en A: de LOCI et
//                                 démarrage direct dessus, sans le menu
//                                 (--loci-mount A:... de Phosphoric)
//   ntp=pool.ntp.org              avec modem=1 : serveur de l'heure (dates
//                                 des fichiers écrits sur la carte SD)
//   fuseau=CET-1CEST,M3.5.0,M10.5.0/3  fuseau horaire, règle POSIX de TZ
//                                 (défaut : Paris, heure d'été comprise)
//   tftp=cyberlab.local           serveur TFTP de la carte SD (port 69), pour
//                                 ce client seulement (nom ou adresse) ;
//                                 démarre le réseau même sans modem (tftp.cpp)
//   web=80                        avec tftp= : page web de la carte SD sur ce
//                                 port (liste, lecture, envoi, état,
//                                 redémarrage), même client seulement (web.cpp)
//   dav=81                        avec tftp= : serveur WebDAV de la carte SD et
//                                 des clés USB sur ce port (dav://oric.local:81/
//                                 dans PCManFM : copier, effacer, renommer,
//                                 dossiers), même client seulement (dav.cpp)
//   nom=oric                      avec le réseau : nom de la Pi (oric.local,
//                                 mDNS) ; les noms en .local des autres
//                                 machines sont aussi trouvés (mdns.cpp)
// Ces réglages (sauf width, height, lociflash, reseau) peuvent aussi être mis dans
// oric.cfg du dossier lociflash (0:ORIC.CFG pour l'Oric), qui l'emporte.
// Journal de Phosphoric : oric/journal.txt (session précédente :
// oric/journal-precedent.txt). Émulation sur le cœur 1, le reste sur le cœur 0.
// Touches : F5 = reset, Maj+F5 = NMI, F8 = bouton Action de LOCI (comme
//           Phosphoric), F12 = ajoute une mesure de performance à oric/perf.txt,
//           Ctrl+Alt+Suppr = disquettes réécrites, puis redémarrage de la Pi,
//           Ctrl+Alt+Fin = idem, puis arrêt : la Pi peut être débranchée
//           (message à l'écran, LED allumée fixe).
//
#include "kernel.h"
#include "oric_machine.h"
#include "journal.h"
#include "netrelay.h"
#include "tftp.h"
#include "mdns.h"
#include "web.h"
#include "dav.h"
#include "cles.h"
#include "carte.h"

#include <circle/bcmpropertytags.h>
#include <circle/machineinfo.h>
#include <circle/netdevice.h>
#include <circle/memory.h>
#include <circle/synchronize.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/timer.h>
#include <circle/usb/usbhid.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FRAME_US        ORIC_FRAME_US               // une trame PAL Oric = 20 ms
#define MAX_SAMPLES     1024                        // > 882 (44,1 kHz / 50)
#define SOUND_QUEUE_MS  100
#define CHUNK_WORDS     (384 * 10)                  // bloc du son HDMI : 1920 échantillons stéréo
// Appareil USB en panne : au-delà de USB_LONG_MAX appels de plus de
// USB_LONG_US, à moins de USB_SUITE_US l'un de l'autre, un seul appel toutes
// les USB_PAUSE_US (UpdateKeyboard)
#define USB_LONG_US     50000
#define USB_LONG_MAX    5
#define USB_SUITE_US    1000000
#define USB_PAUSE_US    10000000

#define PRIME_MAX_US    2000000                     // remplissage du son au démarrage, au plus

#define SOUND_TARGET    (3 * 882)                   // réserve moyenne visée : ~60 ms
#define MAX_CORRECTION_US 200                       // ±1 % au plus
#define STATS_FRAMES    500                         // mesure toutes les 10 s

static const char FromOric[] = "oric";

static int16_t s_SoundBuf[MAX_SAMPLES * 2];         // stéréo entrelacé
static unsigned s_nSamplesFrame;                    // échantillons par trame

CKernel *CKernel::s_pThis = 0;

CEmuCores::CEmuCores (CKernel *pKernel)
:	CMultiCoreSupport (CMemorySystem::Get ()),
	m_pKernel (pKernel)
{
}

void CEmuCores::Run (unsigned nCore)
{
	if (nCore == 1)
	{
		m_pKernel->RunEmulation ();
	}
	else if (nCore == 2)
	{
		CarteCoeur2 ();		// fichiers du réseau (carte.cpp), disquettes (disquette.c)
	}
}

// reseau= : Wi-Fi (défaut) ou Ethernet. Le type de périphérique est fixé à
// la construction de CNetSubSystem (membre de CStdlibAppNetwork), avant que
// mOptions existe et que la carte SD soit montée : la ligne de commande est
// lue ici directement (comme CKernelOptions), donc cmdline.txt seulement.
static TNetDeviceType NetworkDeviceType (void)
{
	static TPropertyTagCommandLine TagCommandLine;	// 2 Ko : pas sur la pile
	CBcmPropertyTags Tags;
	if (   !Tags.GetTag (PROPTAG_GET_COMMAND_LINE, &TagCommandLine, sizeof TagCommandLine)
	    || TagCommandLine.Tag.nValueLength >= sizeof TagCommandLine.String)
	{
		return NetDeviceTypeWLAN;
	}
	const char *pLine = (const char *) TagCommandLine.String;
	TagCommandLine.String[TagCommandLine.Tag.nValueLength] = '\0';

	static const char Option[] = "reseau=ethernet";
	for (const char *p = pLine; *p != '\0'; p++)
	{
		if (   (p == pLine || p[-1] == ' ' || p[-1] == '\n')
		    && strncmp (p, Option, sizeof Option - 1) == 0
		    && (p[sizeof Option - 1] == '\0' || p[sizeof Option - 1] == ' '
			|| p[sizeof Option - 1] == '\n'))
		{
			return NetDeviceTypeEthernet;
		}
	}
	return NetDeviceTypeWLAN;
}

CKernel::CKernel (void)
:	CStdlibAppNetwork (FromOric, CSTDLIBAPP_DEFAULT_PARTITION, 0, 0, 0, 0, NetworkDeviceType ()),
	m_CPUThrottle (CPUSpeedMaximum),
	m_EmuCores (this),
	m_PanicScreen (&mScreen),
	m_bModem (false),
	m_bTFTP (false),
	m_bNetStarting (false),
	m_bLinkUp (false),
	m_pTFTP (0),
	m_pMDNS (0),
	m_pWeb (0),
	m_pDAV (0),
	m_pNTPDaemon (0),
	m_nClockCheck (0),
	m_bClockSet (false),
	m_nUSBLong (0), m_nUSBLongAt (0), m_bUSBSpaced (false),
	m_pKeyboard (0),
	m_pMouse (0),
	m_nMouseButtons (0),
	m_nMouseX (0), m_nMouseY (0), m_nMouseWheel (0),
	m_nMouseLastButtons (0),
	m_nMouseLastX (0), m_nMouseLastY (0), m_nMouseLastWheel (0),
	m_pSound (0),
	m_nScaleY (1),
	m_nOutWidth (0), m_nOutHeight (0),
	m_nOffsetX (0), m_nOffsetY (0),
	m_bResetRequest (false),
	m_bNMIRequest (false),
	m_bPerfRequest (false),
	m_bRebootRequest (false),
	m_bHaltRequest (false),
	m_bWebReboot (false),
	m_nWebRebootAt (0),
	m_bLociDown (false),
	m_bLociUp (false),
	m_bHIDChanged (false),
	m_ucHIDModifiers (0),
	m_bF8Held (false),
	m_bMachineReady (false),
	m_nFramesRequested (0),
	m_nFramesDone (0),
	m_nLastAvg (0), m_nLastMax (0), m_nLastSkipped (0),
	m_nWorst (0), m_nWindows (0),
	m_nPerfCount (0),
	m_nLateMax (0), m_nLateLast (0), m_nLateWorst (0),
	m_nLateCount (0), m_nLateCountLast (0),
	m_nLateLogged (0), m_nRecal (0),
	m_nCore0WindowStart (0), m_nCore0Windows (0),
	m_nHourNext (3600),
	m_nHourLate5 (0), m_nHourLate10 (0), m_nHourLateMax (0), m_nHourLateAt (0),
	m_nHourRecal (0), m_nHourUnlogged (0), m_nHourEmuMax (0), m_nHourSkipped (0),
	m_nHourWindowsSeen (0),
	m_nLastEmu (0), m_nLastAudio (0), m_nLastBlit (0),
	m_nKeyReports (0), m_nKeyReportsLogged (0), m_nKeyReportsTicks (0)
{
	s_pThis = this;
	memset (m_nAct0Max, 0, sizeof m_nAct0Max);
	memset (m_nAct0Last, 0, sizeof m_nAct0Last);
	memset (m_nAct0Worst, 0, sizeof m_nAct0Worst);
	memset (m_nAct0Request, 0, sizeof m_nAct0Request);
	memset (m_nAct0Hour, 0, sizeof m_nAct0Hour);
	mActLED.Blink (5);	// show we are alive
}

// Comme CStdlibAppNetwork::InitializeNoWaitForActivate, mais le réseau n'est
// démarré qu'avec modem=1 ou tftp=, et son échec n'empêche pas l'Oric de
// démarrer. En Ethernet (reseau=ethernet), ni pilote Wi-Fi ni wpa_supplicant :
// le LAN7515 de la 3B+ est un périphérique USB, trouvé par la pile réseau
// (CNetDeviceLayer::Process) dès que l'USB l'a énuméré.
// Le support multicœur se démarre en dernier (doc/multicore.txt de Circle) ;
// le cœur 1 attend ensuite que Run() ait préparé la machine.
bool CKernel::Initialize (void)
{
	if (!CStdlibAppStdio::Initialize ())
	{
		return false;
	}

	ReadSettings ();		// carte SD montée : oric.cfg

	m_bModem = OptionDecimal ("modem", 0) == 1;
	m_bTFTP = Option ("tftp") != 0 && *Option ("tftp") != '\0';
	if (m_bModem || m_bTFTP)
	{
		bool bWLAN = mDeviceType == NetDeviceTypeWLAN;
		m_bNetStarting =    (!bWLAN || mWLAN.Initialize ())
				 && mNet.Initialize (FALSE)
				 && (!bWLAN || mWPASupplicant.Initialize ());
		if (!m_bNetStarting)
		{
			mLogger.Write (FromOric, LogWarning, bWLAN
				       ? "Wi-Fi indisponible (firmware/ et wpa_supplicant.conf sur la carte SD ?)"
				       : "Ethernet indisponible");
		}
	}

	return m_EmuCores.Initialize ();
}

// Réglages de oric.cfg, dans la mémoire flash de LOCI (lociflash=, vue par
// l'Oric comme 0:ORIC.CFG) : modifiable depuis CP/A, alors que cmdline.txt,
// à la racine de la carte, est hors de portée de LOCI. Mêmes noms que dans
// cmdline.txt, « nom=valeur » séparés par des espaces ou des fins de ligne,
// « # » jusqu'à la fin de la ligne = commentaire. Ils remplacent ceux de
// cmdline.txt, sauf width, height et lociflash (lus avant).
#define MAX_SETTINGS	32
static char s_SettingsText[4096];
static const char *s_pSettingName[MAX_SETTINGS];
static const char *s_pSettingValue[MAX_SETTINGS];
static unsigned s_nSettings;
static bool s_bSettingsFile;

void CKernel::ReadSettings (void)
{
	char Path[128];
	snprintf (Path, sizeof Path, "%s/oric.cfg",
		  mOptions.GetAppOptionString ("lociflash", "oric/loci"));
	FILE *pFile = fopen (Path, "r");
	if (pFile == 0)
	{
		return;
	}
	size_t nLength = fread (s_SettingsText, 1, sizeof s_SettingsText - 1, pFile);
	fclose (pFile);
	s_SettingsText[nLength] = '\0';
	s_bSettingsFile = true;

	char *pLine = s_SettingsText;
	while (pLine != 0)
	{
		char *pNext = strchr (pLine, '\n');
		if (pNext != 0)
		{
			*pNext++ = '\0';
		}
		char *pComment = strchr (pLine, '#');
		if (pComment != 0)
		{
			*pComment = '\0';
		}

		char *pSave;
		for (char *pWord = strtok_r (pLine, " \t\r", &pSave); pWord != 0;
		     pWord = strtok_r (0, " \t\r", &pSave))
		{
			char *pEqual = strchr (pWord, '=');
			if (pEqual != 0 && pEqual != pWord && s_nSettings < MAX_SETTINGS)
			{
				*pEqual = '\0';			// mot sans « = » : ignoré
				s_pSettingName[s_nSettings] = pWord;
				s_pSettingValue[s_nSettings] = pEqual + 1;
				s_nSettings++;
			}
		}

		pLine = pNext;
	}
}

const char *CKernel::Option (const char *pName, const char *pDefault)
{
	for (unsigned i = 0; i < s_nSettings; i++)
	{
		if (strcmp (s_pSettingName[i], pName) == 0)
		{
			return s_pSettingValue[i];
		}
	}
	return mOptions.GetAppOptionString (pName, pDefault);
}

unsigned CKernel::OptionDecimal (const char *pName, unsigned nDefault)
{
	for (unsigned i = 0; i < s_nSettings; i++)
	{
		if (strcmp (s_pSettingName[i], pName) == 0)
		{
			char *pEnd;
			unsigned long nValue = strtoul (s_pSettingValue[i], &pEnd, 10);
			return *pEnd == '\0' && pEnd != s_pSettingValue[i] ? nValue : nDefault;
		}
	}
	return mOptions.GetAppOptionDecimal (pName, nDefault);
}

// Ctrl+Alt+Fin : écran noir et message (police de Circle, 8x16), LED fixe.
// La carte est démontée juste après (main.cpp), puis la Pi s'arrête.
void CKernel::ShowHalted (void)
{
	CBcmFrameBuffer *pFrameBuffer = mScreen.GetFrameBuffer ();
	u16 *pDest = (u16 *) (uintptr) pFrameBuffer->GetBuffer ();
	unsigned nPitch = pFrameBuffer->GetPitch () / sizeof (u16);
	for (unsigned y = 0; y < pFrameBuffer->GetHeight (); y++)
	{
		memset (pDest + y * nPitch, 0, pFrameBuffer->GetWidth () * sizeof (u16));
	}

	static const char Message[] = "Oric arrete : vous pouvez debrancher.";
	char Text[80];
	snprintf (Text, sizeof Text, "\x1b[%u;%uH%s",
		  mScreen.GetRows () / 2,
		  (mScreen.GetColumns () - (sizeof Message - 1)) / 2 + 1, Message);
	mScreen.Write (Text, strlen (Text));
	mActLED.On ();
}

// Messages de Circle (Wi-Fi, USB...) : de la mémoire du logger au journal.
void CKernel::LogToJournal (void)
{
	char Text[200];
	int nLength;
	while ((nLength = mLogger.Read (Text, sizeof Text - 1)) > 0)
	{
		Text[nLength] = '\0';
		JournalPrintf ("%s", Text);
	}
}

int CPanicScreen::Write (const void *pBuffer, size_t nCount)
{
	if (nCount >= 4 && memcmp (pBuffer, "\x1b[1m", 4) == 0)
	{
		return m_pScreen->Write (pBuffer, nCount);	// panique : visible
	}
	return nCount;
}

const char *CKernel::NetworkName (void) const
{
	return mDeviceType == NetDeviceTypeEthernet ? "Ethernet" : "Wi-Fi";
}

// Cœur 0 : le réseau est prêt dès que la Pi a une adresse (DHCP).
void CKernel::UpdateNetwork (void)
{
	// Ethernet : câble branché ou retiré (état lu par la tâche PHY de Circle
	// toutes les 2 s). Sans câble au démarrage, le DHCP réessaie : le réseau
	// démarre quand on le branche. Bail gardé si le câble est retiré.
	if (mDeviceType == NetDeviceTypeEthernet && (m_bModem || m_bTFTP))
	{
		CNetDevice *pDevice = CNetDevice::GetNetDevice (NetDeviceTypeEthernet);
		if (pDevice != 0 && pDevice->IsLinkUp () != (boolean) m_bLinkUp)
		{
			m_bLinkUp = !m_bLinkUp;
			if (m_bLinkUp)
			{
				JournalPrintf ("Ethernet : liaison etablie, %s\n",
					       CNetDevice::GetSpeedString (pDevice->GetLinkSpeed ()));
			}
			else
			{
				JournalPrintf ("Ethernet : liaison perdue (cable ?)\n");
			}
		}
	}

	if (!m_bNetStarting || !mNet.IsRunning ())
	{
		return;
	}
	m_bNetStarting = false;

	CGlueNetworkInit (mNet);
	NetRelaySetReady ();

	CString IPAddress;
	mNet.GetConfig ()->GetIPAddress ()->Format (&IPAddress);
	JournalPrintf ("%s : connecte, adresse %s\n", NetworkName (), (const char *) IPAddress);

	// Heure par NTP : une tâche du cœur 0, nouvel essai toutes les 5 min
	// tant que le serveur ne répond pas, puis toutes les 15 min
	m_pNTPDaemon = new CNTPDaemon (Option ("ntp", "pool.ntp.org"), &mNet);

	// mDNS : la Pi répond au nom de nom= (oric.local) et trouve les autres
	// noms en .local (tftp=, ATDT et HOSTS du modem) ; une tâche du cœur 0
	m_pMDNS = new COricMDNS (&mNet, Option ("nom", "oric"));

	// Lectures et écritures de TFTP et de la page web : cœur 2 (carte.cpp)
	CarteInitialiser (WaitEmulationIdle);

	// Serveur TFTP : une tâche du cœur 0 aussi
	if (m_bTFTP)
	{
		m_pTFTP = new COricTFTP (&mNet, Option ("tftp"), WaitEmulationIdle);
		JournalPrintf ("TFTP : actif, client autorise %s\n", Option ("tftp"));
	}

	// Page web de la carte : même client que TFTP, une tâche par connexion
	unsigned nWeb = OptionDecimal ("web", 0);
	if (nWeb == 1)
	{
		nWeb = 80;			// web=1 : port habituel
	}
	if (nWeb != 0 && nWeb < 65536)
	{
		if (!m_bTFTP)
		{
			JournalPrintf ("Web : web= demande tftp= (client autorise), serveur non demarre\n");
		}
		else
		{
			static const TWebHooks Hooks = { WaitEmulationIdle, WebStatus, WebReboot };
			m_pWeb = new COricWeb (&mNet, (u16) nWeb, Option ("tftp"), &Hooks);
			JournalPrintf ("Web : actif, http://%s.local%s%s/ , client autorise %s\n",
				       Option ("nom", "oric"), nWeb != 80 ? ":" : "",
				       nWeb != 80 ? Option ("web") : "", Option ("tftp"));
		}
	}

	// Serveur WebDAV de la carte : même client, une tâche par connexion
	// (DAV_CONNEXIONS au plus)
	unsigned nDAV = OptionDecimal ("dav", 0);
	if (nDAV == 1)
	{
		nDAV = 81;			// dav=1 : à côté de la page web
	}
	if (nDAV != 0 && nDAV < 65536)
	{
		if (!m_bTFTP)
		{
			JournalPrintf ("DAV : dav= demande tftp= (client autorise), serveur non demarre\n");
		}
		else
		{
			m_pDAV = new COricDAV (&mNet, (u16) nDAV, Option ("tftp"));
			JournalPrintf ("DAV : actif, dav://%s.local:%u/ , client autorise %s\n",
				       Option ("nom", "oric"), nDAV, Option ("tftp"));
		}
	}
}

// Page web : redémarrage demandé (bouton). Laissé au cœur 0 dans 1,5 s,
// le temps que la page de réponse parte.
void CKernel::WebReboot (void)
{
	s_pThis->m_nWebRebootAt = CTimer::GetClockTicks () + 1500000;
	s_pThis->m_bWebReboot = true;
}

// Page web : état de la machine, en lignes de tableau HTML
void CKernel::WebStatus (CString *pHTML)
{
	CKernel *k = s_pThis;
	CString Ligne;

	pHTML->Append ("<tr><th>Phosphoric</th><td>");
	pHTML->Append (oric_machine_version ());
	pHTML->Append ("</td></tr>");

	unsigned nUptime = CTimer::Get ()->GetUptime ();
	Ligne.Format ("<tr><th>En marche depuis</th><td>%u j %02u h %02u min</td></tr>",
		      nUptime / 86400, nUptime / 3600 % 24, nUptime / 60 % 60);
	pHTML->Append (Ligne);

	if (k->m_bClockSet)
	{
		time_t nLocal = CTimer::Get ()->GetLocalTime ();	// heure locale
		struct tm Tm;
		if (gmtime_r (&nLocal, &Tm) != 0)
		{
			Ligne.Format ("<tr><th>Heure</th><td>%02d/%02d/%04d %02d:%02d:%02d</td></tr>",
				      Tm.tm_mday, Tm.tm_mon + 1, Tm.tm_year + 1900,
				      Tm.tm_hour, Tm.tm_min, Tm.tm_sec);
			pHTML->Append (Ligne);
		}
	}

	CString IP;
	k->mNet.GetConfig ()->GetIPAddress ()->Format (&IP);
	Ligne.Format ("<tr><th>Réseau</th><td>%s.local, %s, %s%s</td></tr>",
		      k->Option ("nom", "oric"), (const char *) IP, k->NetworkName (),
		      k->m_bModem ? ", modem de LOCI" : "");
	pHTML->Append (Ligne);

	if (k->m_bModem)
	{
		CString Relais;
		NetRelayStatus (&Relais);
		Ligne.Format ("<tr><th>Relais du modem</th><td>%s</td></tr>", (const char *) Relais);
		pHTML->Append (Ligne);
	}

	if (k->m_bUSBSpaced)
	{
		Ligne.Format ("<tr><th>USB</th><td class=\"monte\">un appareil ne démarre pas "
			      "(clé en panne ?) : le retirer ; nouvel essai toutes les %u s</td></tr>",
			      USB_PAUSE_US / 1000000);
		pHTML->Append (Ligne);
	}

	Ligne.Format ("<tr><th>Processeur</th><td>%u MHz (maximum %u), %u °C</td></tr>",
		      CMachineInfo::Get ()->GetClockRate (CLOCK_ID_ARM) / 1000000,
		      k->m_CPUThrottle.GetMaxClockRate () / 1000000,
		      k->m_CPUThrottle.GetTemperature ());
	pHTML->Append (Ligne);

	if (k->m_nWindows == 0)
	{
		pHTML->Append ("<tr><th>Trame</th><td>pas encore de mesure (10 s)</td></tr>");
	}
	else
	{
		Ligne.Format ("<tr><th>Trame (20 ms)</th><td>moyenne %u.%01u ms (%u %%), "
			      "max %u.%01u ms, %u image(s) sautée(s) sur 10 s ; "
			      "pire %u.%01u ms</td></tr>",
			      k->m_nLastAvg / 1000, k->m_nLastAvg / 100 % 10,
			      k->m_nLastAvg * 100 / FRAME_US,
			      k->m_nLastMax / 1000, k->m_nLastMax / 100 % 10, k->m_nLastSkipped,
			      k->m_nWorst / 1000, k->m_nWorst / 100 % 10);
		pHTML->Append (Ligne);
	}

	Ligne.Format ("<tr><th>Son HDMI</th><td>%s</td></tr>",
		      k->m_pSound != 0 ? "actif" : "inactif");
	pHTML->Append (Ligne);

	Ligne.Format ("<tr><th>Mémoire libre</th><td>%u Mo</td></tr>",
		      (unsigned) (CMemorySystem::Get ()->GetHeapFreeSpace (HEAP_ANY) >> 20));
	pHTML->Append (Ligne);
}

// Tâche TFTP (cœur 0) : attend que le cœur 1 ait fini sa trame. Il reste
// arrêté tant que le cœur 0 ne demande pas la suivante, donc tant que la
// tâche ne rend pas la main à l'ordonnanceur.
// Si le cœur 1 attend le relais au milieu de sa trame (connect du modem :
// 15 s au plus ; close), la trame ne finit qu'après la réponse, donnée par
// la boucle principale et la pile réseau : la tâche leur rend la main,
// sinon tout le cœur 0 s'arrête (Pi figée le 04/12/2026, page web demandée
// pendant un appel sans réponse). Au retour, la trame est faite et la tâche
// n'a pas rendu la main depuis.
void CKernel::WaitEmulationIdle (void)
{
	while (s_pThis->m_nFramesDone != s_pThis->m_nFramesRequested)
	{
		// le cœur 1 calcule la trame (quelques ms)
		if (NetRelayPending ())
		{
			s_pThis->mScheduler.Yield ();
		}
	}
	DataMemBarrier ();
}

// Cœur 0, à chaque tour : une fois l'heure reçue (NTP, en temps universel),
// décalage du fuseau (fuseau=, heure d'été comprise) recalculé chaque
// seconde et appliqué à l'horloge de Circle, dont la FatFs date les
// fichiers. circle-newlib (time, localtime de Phosphoric) suit TZ.
void CKernel::UpdateClock (void)
{
	unsigned nNow = CTimer::GetClockTicks ();
	if (nNow - m_nClockCheck < 1000000)
	{
		return;
	}
	m_nClockCheck = nNow;

	CTimer *pTimer = CTimer::Get ();
	time_t nUTC = pTimer->GetUniversalTime ();
	if (nUTC < 1600000000)		// pas encore d'heure (avant 2020)
	{
		return;
	}

	struct tm Local;
	if (localtime_r (&nUTC, &Local) == 0)
	{
		return;
	}
	// Heure locale en secondes depuis 1970 (jours depuis le 1er janvier 1970
	// du calendrier civil : H. Hinnant, « days_from_civil »)
	int y = Local.tm_year + 1900 - (Local.tm_mon < 2);
	int era = y / 400;
	int yoe = y - era * 400;
	int doy = (153 * (Local.tm_mon + (Local.tm_mon < 2 ? 10 : -2)) + 2) / 5 + Local.tm_mday - 1;
	int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	long long nLocal = (long long) (era * 146097 + doe - 719468) * 86400
			   + Local.tm_hour * 3600 + Local.tm_min * 60 + Local.tm_sec;
	int nMinutes = (int) ((nLocal - nUTC) / 60);

	if (nMinutes != pTimer->GetTimeZone () || !m_bClockSet)
	{
		// L'horloge de Circle garde l'heure locale : la reposer avec le fuseau
		pTimer->SetTimeZone (nMinutes);
		pTimer->SetTime ((unsigned) nUTC, FALSE);
		m_bClockSet = true;
		JournalPrintf ("Heure : %04d-%02d-%02d %02d:%02d:%02d (UTC%+d min)\n",
			       Local.tm_year + 1900, Local.tm_mon + 1, Local.tm_mday,
			       Local.tm_hour, Local.tm_min, Local.tm_sec, nMinutes);
	}
}

// Cœur 0 : préparation, puis clavier USB, son, température, carte SD.
CStdlibApp::TShutdownMode CKernel::Run (void)
{
	mLogger.Write (FromOric, LogNotice, "Phosphoric %s sur Circle", oric_machine_version ());

	// Journal de Phosphoric dans oric/journal.txt (plus rien sur l'image)
	FILE *pJournal = JournalOpen ("oric/journal.txt", "oric/journal-precedent.txt");
	if (pJournal != 0)
	{
		oric_machine_log_to (pJournal);
	}

	if (s_bSettingsFile)
	{
		JournalPrintf ("oric.cfg : %u reglage(s)\n", s_nSettings);
		for (unsigned i = 0; i < s_nSettings; i++)
		{
			JournalPrintf ("  %s=%s\n", s_pSettingName[i], s_pSettingValue[i]);
		}
	}

	SetupKeyMap ();

	// Fuseau horaire (règle POSIX de TZ), avant que le cœur 1 ne démarre
	setenv ("TZ", Option ("fuseau", "CET-1CEST,M3.5.0,M10.5.0/3"), 1);
	tzset ();

	// reseau= : lu dans cmdline.txt à la construction (NetworkDeviceType)
	const char *pReseau = mOptions.GetAppOptionString ("reseau");
	if (   pReseau != 0 && strcmp (pReseau, "wifi") != 0
	    && strcmp (pReseau, "ethernet") != 0)
	{
		JournalPrintf ("reseau=%s inconnu (wifi ou ethernet) : Wi-Fi\n", pReseau);
	}
	for (unsigned i = 0; i < s_nSettings; i++)
	{
		if (strcmp (s_pSettingName[i], "reseau") == 0)
		{
			JournalPrintf ("oric.cfg : reseau= ignore (cmdline.txt seulement)\n");
		}
	}
	if (m_bModem || m_bTFTP)
	{
		if (!m_bNetStarting)
		{
			JournalPrintf (mDeviceType == NetDeviceTypeWLAN
				       ? "Wi-Fi : demarrage impossible (firmware/, wpa_supplicant.conf ?)\n"
				       : "Ethernet : demarrage impossible\n");
		}
		else
		{
			JournalPrintf ("%s : en attente d'une adresse (DHCP)\n", NetworkName ());
		}
	}

	oric_media_t Media;
	memset (&Media, 0, sizeof Media);
	if (m_bModem)
	{
		// Modem Wi-Fi de LOCI, ACIA en $0380. Le picowifi de Phosphoric simule
		// l'association au Wi-Fi dès qu'il a un nom de réseau ; la vraie
		// liaison est celle de la Pi (wpa_supplicant.conf).
		Media.serial = "picowifi:oric-rpi";
		// Réglages du modem gardés par AT&W (numéros abrégés...) : dans la
		// mémoire flash de LOCI, comme sur le vrai Pico W
		setenv ("PHOSPHORIC_PICOWIFI_NVRAM", "oric/loci/picowifi.cfg", 1);
		// ACIA sans cadence (comme le vrai LOCI), sauf modemcadence=1
		Media.serial_cadence = OptionDecimal ("modemcadence", 0) == 1;
	}
	Media.loci = OptionDecimal ("loci", 0) == 1;
	Media.loci_flash_dir = mOptions.GetAppOptionString ("lociflash", "oric/loci");
	Media.loci_usb_dir   = Option ("lociusb", "oric/usb");
	Media.loci_disk      = Option ("locidisk");	// ex. 0:/cpa.dsk : démarrage direct

	// Vraies clés USB (cles.cpp) : celles déjà branchées sont montées avant
	// LOCI (locidisk= peut viser une clé) ; places réservées dans LOCI
	ClesUSBMiseAJour (false);
	const char *pCles = Option ("clesusb", "apres");
	bool bCles = Media.loci && strcmp (pCles, "non") != 0;
	if (bCles && strcmp (pCles, "remplace") == 0)
	{
		Media.loci_usb_dir = 0;		// la 1re clé prend son numéro
	}
	for (unsigned i = 0; bCles && i < CLES_MAX && i < ORIC_MAX_KEYS; i++)
	{
		Media.loci_keys[i] = ClesUSBVolume (i);
		Media.loci_key_status[i] = ClesUSBTexte (i);
	}

	// ROM système : rom= ; à défaut, le menu LOCI (si LOCI) ou le BASIC 1.1
	static char LociMenuROM[128];
	snprintf (LociMenuROM, sizeof LociMenuROM, "%s/locirom", Media.loci_flash_dir);
	Media.rom_file = Option ("rom",
				Media.loci ? LociMenuROM : "oric/basic11b.rom");
	Media.tape_file     = Option ("tape");
	Media.fdc_timing    = Option ("fdctiming");	// fast | real
	const char *pDisk    = Option ("disk");
	const char *pDiskROM = Option ("diskrom");
	if (pDisk != 0 && pDiskROM != 0)	// Microdisc seulement avec ROM + disquette
	{
		Media.disk_rom_file = pDiskROM;
		Media.disk_files[0] = pDisk;
	}

	if (!oric_machine_init (&Media))
	{
		JournalFlush ();
		mLogger.Write (FromOric, LogPanic, "Initialisation de l'Oric impossible (voir oric/journal.txt)");
	}
	SetupDisplay ();
	mLogger.SetNewTarget (&m_PanicScreen);	// plus de messages sur l'image
	LogToJournal ();
	JournalFlush ();

	s_nSamplesFrame = oric_machine_audio_rate () * FRAME_US / 1000000;	// 882

	StartSound ();

	DataMemBarrier ();
	m_bMachineReady = true;			// le cœur 1 peut démarrer

	// Cadence : une trame toutes les 20 ms du timer, régulière. Le son HDMI
	// prend sa file par blocs de ~43 ms (CHUNK_WORDS) : cadencer sur sa file
	// donnait des trames par paires suivies d'un trou (saccades). La file ne
	// sert plus qu'à corriger lentement l'écart entre l'horloge du son et le
	// timer (nCorrection, quelques µs par trame), sur sa moyenne de 1 s.
	unsigned nWritten = 0;			// trames dont le son est parti
	unsigned nDeadline = CTimer::GetClockTicks ();
	unsigned nLastFlush = nDeadline;
	unsigned nPrimeStart = nDeadline;
	bool bPrimed = m_pSound == 0;		// file du son remplie au démarrage
	unsigned nShortWrites = 0;		// écritures refusées d'affilée (file pleine)
	unsigned nLevelSum = 0, nLevelCount = 0;
	int nCorrection = 0;			// µs ajoutées à chaque trame

	m_nCore0WindowStart = CTimer::GetClockTicks ();
	while (true)
	{
		unsigned nT = CTimer::GetClockTicks ();
		mScheduler.Yield ();		// pile réseau, Wi-Fi ou Ethernet
		nT = Core0Time (Act0Taches, nT);
		NetRelayService ();		// sockets et fermetures demandés par le cœur 1
		nT = Core0Time (Act0Relais, nT);
		UpdateNetwork ();
		UpdateClock ();
		m_CPUThrottle.Update ();	// surveille la température (toutes les 2 à 5 s)
		nT = Core0Time (Act0Divers, nT);
		Core0Window (nT);

		if (m_nFramesDone != m_nFramesRequested)
		{
			continue;		// le cœur 1 calcule la trame
		}
		DataMemBarrier ();

		// Trame faite : le cœur 1 attend, on peut toucher au son et aux fichiers
		// Branchements USB (clavier, clés) seulement ici : le retrait d'une clé
		// libère le périphérique que le cœur 1 lit pendant sa trame (LOCI)
		nT = CTimer::GetClockTicks ();
		UpdateKeyboard ();
		nT = Core0Time (Act0USB, nT);
		if (nWritten != m_nFramesDone)
		{
			nWritten = m_nFramesDone;
			if (m_pSound != 0)
			{
				int nBytes = s_nSamplesFrame * 2 * sizeof (int16_t);
				nShortWrites = m_pSound->Write (s_SoundBuf, nBytes) < nBytes ? nShortWrites + 1 : 0;
				Core0Time (Act0Son, nT);
				if (nShortWrites > 10)
				{
					// le son ne se vide plus (pas de récepteur HDMI audio ?)
					mLogger.Write (FromOric, LogWarning, "Son HDMI bloque, cadence sur le timer");
					m_pSound->Cancel ();
					m_pSound = 0;
					bPrimed = true;
					nCorrection = 0;
				}
				else if (bPrimed)
				{
					nLevelSum += m_pSound->GetQueueFramesAvail ();
					if (++nLevelCount == 50)
					{
						// excès moyen de la file, résorbé en ~5 s (250 trames)
						int nExcess = (int) (nLevelSum / 50) - (int) SOUND_TARGET;
						nCorrection = (int) (nExcess * 1000000LL / oric_machine_audio_rate () / 250);
						if (nCorrection > MAX_CORRECTION_US)
						{
							nCorrection = MAX_CORRECTION_US;
						}
						else if (nCorrection < -MAX_CORRECTION_US)
						{
							nCorrection = -MAX_CORRECTION_US;
						}
						nLevelSum = nLevelCount = 0;
					}
				}
			}
		}

		if (m_bWebReboot && (int) (CTimer::GetClockTicks () - m_nWebRebootAt) >= 0)
		{
			m_bWebReboot = false;
			m_bRebootRequest = true;	// bouton de la page web
		}
		if (m_bRebootRequest || m_bHaltRequest)
		{
			// Ctrl+Alt+Suppr, Ctrl+Alt+Fin : le cœur 1 attend la trame
			// suivante, qui ne viendra plus. Disquettes, fichiers de LOCI et
			// journal sur la carte ; main.cpp démonte ensuite la carte
			// (Cleanup : f_mount) puis redémarre ou arrête la Pi.
			if (m_pSound != 0)
			{
				m_pSound->Cancel ();
			}
			CarteCoeur2Attendre ();		// fichier en cours (TFTP, page web)
			oric_machine_shutdown ();
			JournalPrintf (m_bHaltRequest ? "Arret (Ctrl+Alt+Fin)\n"
						      : "Redemarrage (Ctrl+Alt+Suppr ou page web)\n");
			if (pJournal != 0)
			{
				fflush (pJournal);
			}
			LogToJournal ();
			JournalFlush ();
			if (!m_bHaltRequest)
			{
				return ShutdownReboot;
			}
			ShowHalted ();
			return ShutdownHalt;
		}

		if (m_bPerfRequest)
		{
			m_bPerfRequest = false;
			LogToJournal ();
			JournalFlush ();
			WritePerf ();
		}
		if (CTimer::GetClockTicks () - nLastFlush > 2000000)	// toutes les 2 s
		{
			nT = CTimer::GetClockTicks ();
			LogToJournal ();
			JournalFlush ();
			nLastFlush = Core0Time (Act0Journal, nT);
		}

		if (!bPrimed)
		{
			// Démarrage : trames sans attendre jusqu'à la réserve de son
			// (PRIME_MAX_US au plus : si l'Oric est trop lent pour la
			// remplir, les retards doivent être notés au journal)
			if (   m_pSound->GetQueueFramesAvail () >= SOUND_TARGET
			    || CTimer::GetClockTicks () - nPrimeStart > PRIME_MAX_US)
			{
				bPrimed = true;
				nDeadline = CTimer::GetClockTicks ();
			}
		}
		else
		{
			unsigned nNow = CTimer::GetClockTicks ();
			if ((int) (nNow - nDeadline) < 0)
			{
				continue;
			}
			Core0Late (nNow - nDeadline);
			nDeadline += FRAME_US + nCorrection;
			if ((int) (CTimer::GetClockTicks () - nDeadline) > 5 * FRAME_US)
			{
				nDeadline = CTimer::GetClockTicks ();	// trop en retard : on recale
				m_nRecal++;
			}
		}

		DataMemBarrier ();
		m_nFramesRequested = m_nFramesDone + 1;		// trame suivante
	}

	return ShutdownHalt;
}

// Demandes du clavier, prises en compte entre deux trames (cœur 1)
void CKernel::ApplyRequests (void)
{
	if (m_bResetRequest)
	{
		m_bResetRequest = false;
		oric_machine_reset ();
	}
	if (m_bNMIRequest)
	{
		m_bNMIRequest = false;
		oric_machine_nmi ();
	}
	if (m_bLociDown)
	{
		m_bLociDown = false;
		oric_machine_loci_button (true);
	}
	if (m_bLociUp)
	{
		m_bLociUp = false;
		oric_machine_loci_button (false);
	}
	if (m_bHIDChanged)
	{
		m_bHIDChanged = false;
		unsigned char Keys[6];
		for (unsigned i = 0; i < 6; i++)
		{
			Keys[i] = m_HIDKeys[i];
		}
		oric_machine_loci_kbd_report (m_ucHIDModifiers, Keys);
	}
	ApplyMouse ();
}

// Cœur 1, début de trame : déplacements de la souris depuis la trame
// précédente, transmis à LOCI (sans effet tant que le 6502 n'a pas donné
// l'adresse du rapport en XRAM)
void CKernel::ApplyMouse (void)
{
	unsigned nButtons = m_nMouseButtons;
	int nX = m_nMouseX, nY = m_nMouseY, nWheel = m_nMouseWheel;
	if (   nButtons == m_nMouseLastButtons && nX == m_nMouseLastX
	    && nY == m_nMouseLastY && nWheel == m_nMouseLastWheel)
	{
		return;
	}
	oric_machine_loci_mou_report ((unsigned char) (nButtons & 7),
				      nX - m_nMouseLastX, nY - m_nMouseLastY,
				      nWheel - m_nMouseLastWheel);
	m_nMouseLastButtons = nButtons;
	m_nMouseLastX = nX;
	m_nMouseLastY = nY;
	m_nMouseLastWheel = nWheel;
}

// Cœur 1 : une trame (image + son) à chaque demande du cœur 0.
void CKernel::RunEmulation (void)
{
	while (!m_bMachineReady)
	{
		// attente de la préparation par le cœur 0
	}
	DataMemBarrier ();

	unsigned nFrames = 0, nEmuSum = 0, nEmuMax = 0, nSkipped = 0;
	bool bSkipBlit = false;

	while (true)
	{
		while (m_nFramesRequested == m_nFramesDone)
		{
			// attente active de la demande suivante
		}
		DataMemBarrier ();

		ApplyRequests ();

		// Émulation d'une trame + son correspondant
		unsigned nStart = CTimer::GetClockTicks ();
		oric_machine_run_frame ();
		unsigned nAudio = CTimer::GetClockTicks ();
		oric_machine_audio (s_SoundBuf, s_nSamplesFrame);
		unsigned nEnd = CTimer::GetClockTicks ();
		unsigned nEmu = nEnd - nStart;
		m_nLastEmu = nEmu;
		m_nLastAudio = nEnd - nAudio;

		// Affichage, sauté si la trame précédente a dépassé son budget
		if (!bSkipBlit)
		{
			Blit ();
			m_nLastBlit = CTimer::GetClockTicks () - nEnd;
		}
		else
		{
			nSkipped++;
		}
		bSkipBlit = nEmu > FRAME_US;

		// Mesure de performance, gardée en mémoire (rien à l'écran :
		// le journal s'afficherait par-dessus l'image)
		nEmuSum += nEmu;
		if (nEmu > nEmuMax)
		{
			nEmuMax = nEmu;
		}
		if (++nFrames == STATS_FRAMES)
		{
			m_nLastAvg = nEmuSum / STATS_FRAMES;
			m_nLastMax = nEmuMax;
			m_nLastSkipped = nSkipped;
			if (nEmuMax > m_nWorst)
			{
				m_nWorst = nEmuMax;
			}
			m_nWindows++;
			nFrames = nEmuSum = nEmuMax = nSkipped = 0;
		}

		DataMemBarrier ();
		m_nFramesDone = m_nFramesDone + 1;
	}
}

// Repris de Circle sample/34-sounddevices (cas "sndhdmi") : le Pi Zero
// n'a pas de sortie jack, le son passe par le HDMI.
void CKernel::StartSound (void)
{
	m_pSound = new CHDMISoundBaseDevice (&mInterrupt, oric_machine_audio_rate (), CHUNK_WORDS);

	if (   !m_pSound->AllocateQueue (SOUND_QUEUE_MS)
	    || (m_pSound->SetWriteFormat (SoundFormatSigned16, 2), !m_pSound->Start ()))
	{
		mLogger.Write (FromOric, LogWarning, "Son HDMI indisponible, cadence sur le timer");
		delete m_pSound;
		m_pSound = 0;
	}
}

// Repris de Circle sample/08-usbkeyboard (branchement à chaud du clavier) ;
// les clés USB suivent le même chemin (cles.cpp)
void CKernel::UpdateKeyboard (void)
{
	// Le cœur 2 lit ou écrit une clé (TFTP, page web) : son retrait
	// libérerait le périphérique sous ses pieds ; repris après le fichier
	if (CarteCoeur2SurCle ())
	{
		return;
	}

	// Une clé en panne (port jamais actif) : Circle réinitialise le port,
	// attend 100 ms, et le port signale aussitôt un nouveau changement. Un
	// tel appel entre deux trames ramenait l'Oric à 8 trames par seconde
	// (27/12/2026).
	unsigned nStart = CTimer::GetClockTicks ();
	if (m_bUSBSpaced && nStart - m_nUSBLongAt < USB_PAUSE_US)
	{
		return;
	}
	boolean bUpdated = mUSBHCI.UpdatePlugAndPlay ();
	unsigned nEnd = CTimer::GetClockTicks ();
	if (nEnd - nStart > USB_LONG_US)
	{
		m_nUSBLong = nStart - m_nUSBLongAt < USB_SUITE_US ? m_nUSBLong + 1 : 1;
		m_nUSBLongAt = nEnd;
		if (!m_bUSBSpaced && m_nUSBLong >= USB_LONG_MAX)
		{
			m_bUSBSpaced = true;
			JournalPrintf ("USB : un appareil ne demarre pas (cle en panne ?), le retirer ; "
				       "nouvel essai toutes les %u s\n", USB_PAUSE_US / 1000000);
		}
	}
	else if (m_bUSBSpaced)
	{
		m_bUSBSpaced = false;		// appareil retiré, ou enfin en marche
		m_nUSBLong = 0;
		JournalPrintf ("USB : appareil en panne retire ou reparti, surveillance normale\n");
	}

	if (bUpdated)
	{
		ClesUSBMiseAJour (true);	// clés USB branchées ou retirées, LOCI informé
	}

	if (bUpdated && m_pKeyboard == 0)
	{
		m_pKeyboard = (CUSBKeyboardDevice *) mDeviceNameService.GetDevice ("ukbd1", FALSE);
		if (m_pKeyboard != 0)
		{
			m_pKeyboard->RegisterRemovedHandler (KeyboardRemovedHandler);
			m_pKeyboard->RegisterKeyStatusHandlerRaw (KeyStatusHandlerRaw);
			mLogger.Write (FromOric, LogNotice, "Clavier USB connecte");
		}
	}

	if (bUpdated && m_pMouse == 0)
	{
		m_pMouse = (CMouseDevice *) mDeviceNameService.GetDevice ("mouse1", FALSE);
		if (m_pMouse != 0)
		{
			m_pMouse->RegisterRemovedHandler (MouseRemovedHandler);
			m_pMouse->RegisterStatusHandler (MouseStatusHandler);
			mLogger.Write (FromOric, LogNotice, "Souris USB connectee (%u boutons%s)",
				       m_pMouse->GetButtonCount (),
				       m_pMouse->HasWheel () ? ", molette" : "");
		}
	}
}

void CKernel::KeyboardRemovedHandler (CDevice *pDevice, void *pContext)
{
	s_pThis->m_pKeyboard = 0;
	oric_machine_keyboard_release_all ();
}

// Interruption USB (cœur 0) : boutons et déplacements cumulés
void CKernel::MouseStatusHandler (unsigned nButtons, int nDisplacementX,
				  int nDisplacementY, int nWheelMove)
{
	CKernel *k = s_pThis;
	k->m_nMouseX = k->m_nMouseX + nDisplacementX;
	k->m_nMouseY = k->m_nMouseY + nDisplacementY;
	k->m_nMouseWheel = k->m_nMouseWheel + nWheelMove;
	k->m_nMouseButtons = nButtons;
}

void CKernel::MouseRemovedHandler (CDevice *pDevice, void *pContext)
{
	s_pThis->m_pMouse = 0;
	s_pThis->m_nMouseButtons = 0;		// boutons relâchés
	CLogger::Get ()->Write (FromOric, LogNotice, "Souris USB retiree");
}

// ── Clavier ──────────────────────────────────────────────────────────────
// Table QWERTY de Phosphoric src/io/keyboard.c (qwerty_tab, d'après
// Oricutron), même ordre : index = colonne * 8 + ligne, codes SDL remplacés
// par les codes d'usage HID USB de la même touche. 0 = pas de touche ;
// les modificateurs (Ctrl, Shift, Alt) sont traités à part.
static const unsigned char s_OricKeys[64] =
{
	/* Col 0 */ 0x24, 0x11, 0x22, 0x19,  0,    0x1E, 0x1B, 0x20,	// 7 n 5 v RCTRL 1 x 3
	/* Col 1 */ 0x0D, 0x17, 0x15, 0x09,  0,    0x29, 0x14, 0x07,	// j t r f - ESC q d
	/* Col 2 */ 0x10, 0x23, 0x05, 0x21,  0,    0x1D, 0x1F, 0x06,	// m 6 b 4 LCTRL z 2 c
	/* Col 3 */ 0x0E, 0x26, 0x33, 0x2D,  0,    0,    0x31, 0x34,	// k 9 ; - - - \ '
	/* Col 4 */ 0x2C, 0x36, 0x37, 0x52,  0,    0x50, 0x51, 0x4F,	// SPC , . UP LSHIFT LEFT DOWN RIGHT
	/* Col 5 */ 0x18, 0x0C, 0x12, 0x13,  0,    0x2A, 0x30, 0x2F,	// u i o p LALT BKSP ] [
	/* Col 6 */ 0x1C, 0x0B, 0x0A, 0x08,  0,    0x04, 0x16, 0x1A,	// y h g e RALT a s w
	/* Col 7 */ 0x25, 0x0F, 0x27, 0x38,  0,    0x28, 0x35, 0x2E	// 8 l 0 / RSHIFT RETURN ` =
};

// Modificateurs HID -> position Oric (ligne 4 de la table de Phosphoric)
static const struct { unsigned char ucMask; int nCol, nRow; } s_OricMods[] =
{
	{ RCTRL,  0, 4 }, { LCTRL,  2, 4 }, { LSHIFT, 4, 4 },
	{ ALT,    5, 4 }, { ALTGR,  6, 4 }, { RSHIFT, 7, 4 }	// Alt = FUNCT
};

// Clavier AZERTY (keymap=FR) : ramène les lettres déplacées à leur code QWERTY ;
// signes choisis par Pierre (touche du PC -> touche de l'Oric, MAJ donnant le
// second signe de celle-ci) : ù -> ;  * -> '  ; -> .  : -> /  ² et ! -> \ .
// Comme keymap/azerty.kma d'Oricutron chez Pierre.
static unsigned char AzertyToQwerty (unsigned char ucKey)
{
	switch (ucKey)
	{
	case 0x14: return 0x04;	// touche A  -> a
	case 0x04: return 0x14;	// touche Q  -> q
	case 0x1A: return 0x1D;	// touche Z  -> z
	case 0x1D: return 0x1A;	// touche W  -> w
	case 0x33: return 0x10;	// touche M  -> m
	case 0x10: return 0x36;	// touche ,  -> ,
	case 0x36: return 0x37;	// touche ;  -> .
	case 0x37: return 0x38;	// touche :  -> /
	case 0x34: return 0x33;	// touche ù  -> ;
	case 0x32:			// touche *  -> ' (ISO ; 0x31 sur
	case 0x31: return 0x34;	//   certains claviers)
	case 0x35:			// touche ²  -> antislash
	case 0x38: return 0x31;	// touche !  -> antislash
	default:   return ucKey;
	}
}

// Fichier de correspondance d'Oricutron (clavier=oric/azerty.kma) : lignes
// « hôte : oric », codes de touche de SDL 1 (le caractère de la touche sans
// MAJ : 249 = ù, 92 = antislash ; 8, 9, 13, 27, 127, flèches 273-276).
// La Pi reçoit des positions (codes HID) : chaque code de SDL 1 est ramené à
// la position qui porte ce caractère, sur le clavier de l'hôte (AZERTY avec
// keymap=FR, sinon QWERTY) à gauche, sur le QWERTY de la table de l'Oric à
// droite. Une touche absente du fichier garde sa position.
static const struct { unsigned char ucHID; unsigned short usQwerty, usAzerty; } s_Layout[] =
{
	{ 0x04, 'a', 'q' }, { 0x05, 'b', 'b' }, { 0x06, 'c', 'c' }, { 0x07, 'd', 'd' },
	{ 0x08, 'e', 'e' }, { 0x09, 'f', 'f' }, { 0x0A, 'g', 'g' }, { 0x0B, 'h', 'h' },
	{ 0x0C, 'i', 'i' }, { 0x0D, 'j', 'j' }, { 0x0E, 'k', 'k' }, { 0x0F, 'l', 'l' },
	{ 0x10, 'm', ',' }, { 0x11, 'n', 'n' }, { 0x12, 'o', 'o' }, { 0x13, 'p', 'p' },
	{ 0x14, 'q', 'a' }, { 0x15, 'r', 'r' }, { 0x16, 's', 's' }, { 0x17, 't', 't' },
	{ 0x18, 'u', 'u' }, { 0x19, 'v', 'v' }, { 0x1A, 'w', 'z' }, { 0x1B, 'x', 'x' },
	{ 0x1C, 'y', 'y' }, { 0x1D, 'z', 'w' },
	{ 0x1E, '1', '&' }, { 0x1F, '2', 233 }, { 0x20, '3', '"' }, { 0x21, '4', '\'' },
	{ 0x22, '5', '(' }, { 0x23, '6', '-' }, { 0x24, '7', 232 }, { 0x25, '8', '_' },
	{ 0x26, '9', 231 }, { 0x27, '0', 224 },
	{ 0x28, 13, 13 }, { 0x29, 27, 27 }, { 0x2A, 8, 8 }, { 0x2B, 9, 9 }, { 0x2C, ' ', ' ' },
	{ 0x2D, '-', ')' }, { 0x2E, '=', '=' }, { 0x2F, '[', '^' }, { 0x30, ']', '$' },
	{ 0x31, '\\', '*' }, { 0x32, '#', '*' }, { 0x33, ';', 'm' }, { 0x34, '\'', 249 },
	{ 0x35, '`', 178 }, { 0x36, ',', ';' }, { 0x37, '.', ':' }, { 0x38, '/', '!' },
	{ 0x4C, 127, 127 }, { 0x4F, 275, 275 }, { 0x50, 276, 276 }, { 0x51, 274, 274 },
	{ 0x52, 273, 273 }, { 0x64, '\\', '<' }
};

// Code HID de la touche du PC -> code HID QWERTY cherché dans s_OricKeys
static unsigned char s_KeyMap[256];

static bool IsOricKey (unsigned char ucKey)
{
	for (unsigned j = 0; j < 64; j++)
	{
		if (s_OricKeys[j] == ucKey)
		{
			return true;
		}
	}
	return false;
}

void CKernel::SetupKeyMap (void)
{
	const char *pKeyMap = Option ("keymap", mOptions.GetKeyMap ());
	bool bAzerty = pKeyMap != 0 && strcmp (pKeyMap, "FR") == 0;
	const char *pFile = Option ("clavier");

	FILE *pKma = pFile != 0 ? fopen (pFile, "r") : 0;
	for (unsigned i = 0; i < 256; i++)
	{
		s_KeyMap[i] = bAzerty && pKma == 0 ? AzertyToQwerty (i) : i;
	}
	if (pFile == 0)
	{
		return;
	}
	if (pKma == 0)
	{
		JournalPrintf ("clavier=%s : fichier absent, table %s\n", pFile,
			       bAzerty ? "AZERTY" : "QWERTY");
		return;
	}

	unsigned nLine = 0, nOK = 0;
	char Line[80];
	while (fgets (Line, sizeof Line, pKma) != 0)
	{
		nLine++;
		Line[strcspn (Line, "#\r\n")] = '\0';	// commentaire, fin de ligne
		unsigned nHost, nOric;
		char cEnd;
		int nFields = sscanf (Line, "%u : %u %c", &nHost, &nOric, &cEnd);
		if (nFields <= 0)
		{
			continue;			// ligne vide ou commentaire
		}

		int nTarget = -1;			// position QWERTY de la touche de l'Oric
		for (unsigned k = 0; k < sizeof s_Layout / sizeof s_Layout[0]; k++)
		{
			if (s_Layout[k].usQwerty == nOric && IsOricKey (s_Layout[k].ucHID))
			{
				nTarget = s_Layout[k].ucHID;
				break;
			}
		}
		bool bHost = false;			// toutes les positions qui portent ce caractère
		for (unsigned k = 0; nFields == 2 && nTarget >= 0
				     && k < sizeof s_Layout / sizeof s_Layout[0]; k++)
		{
			if ((bAzerty ? s_Layout[k].usAzerty : s_Layout[k].usQwerty) == nHost)
			{
				s_KeyMap[s_Layout[k].ucHID] = nTarget;
				bHost = true;
			}
		}
		if (bHost)
		{
			nOK++;
		}
		else
		{
			JournalPrintf ("clavier=%s : ligne %u refusee : %s\n", pFile, nLine, Line);
		}
	}
	fclose (pKma);
	JournalPrintf ("clavier=%s : %u correspondance(s) (clavier %s)\n", pFile, nOK,
		       bAzerty ? "AZERTY" : "QWERTY");
}

// Appelé en interruption à chaque rapport du clavier : on reconstruit toute
// la matrice (actif bas, comme oric_keyboard_t.matrix de Phosphoric).
void CKernel::KeyStatusHandlerRaw (unsigned char ucModifiers, const unsigned char RawKeys[6])
{
	// Rapport brut transmis tel quel à LOCI (appliqué dans la boucle principale)
	s_pThis->m_nKeyReports = s_pThis->m_nKeyReports + 1;
	s_pThis->m_ucHIDModifiers = ucModifiers;
	for (unsigned i = 0; i < 6; i++)
	{
		s_pThis->m_HIDKeys[i] = RawKeys[i];
	}
	s_pThis->m_bHIDChanged = true;

	// F8 = bouton Action de LOCI : appui et relâchement
	bool bF8 = false;
	for (unsigned i = 0; i < 6; i++)
	{
		if (RawKeys[i] == 0x41)
		{
			bF8 = true;
		}
	}
	if (bF8 && !s_pThis->m_bF8Held)
	{
		s_pThis->m_bLociDown = true;
	}
	else if (!bF8 && s_pThis->m_bF8Held)
	{
		s_pThis->m_bLociUp = true;
	}
	s_pThis->m_bF8Held = bF8;

	unsigned char Matrix[8];
	memset (Matrix, 0xFF, sizeof Matrix);

	for (unsigned i = 0; i < sizeof s_OricMods / sizeof s_OricMods[0]; i++)
	{
		if (ucModifiers & s_OricMods[i].ucMask)
		{
			Matrix[s_OricMods[i].nCol] &= ~(1 << s_OricMods[i].nRow);
		}
	}

	for (unsigned i = 0; i < 6; i++)
	{
		unsigned char ucKey = RawKeys[i];
		if (ucKey == 0)
		{
			continue;
		}

		if (ucKey == 0x3E)			// F5 : reset, Maj+F5 : NMI
		{
			if (ucModifiers & (LSHIFT | RSHIFT))
			{
				s_pThis->m_bNMIRequest = true;
			}
			else
			{
				s_pThis->m_bResetRequest = true;
			}
			continue;
		}
		if (ucKey == 0x45)			// F12 : mesure de performance
		{
			s_pThis->m_bPerfRequest = true;
			continue;
		}
		if (   (ucKey == 0x4C || ucKey == 0x4D)	// Ctrl+Alt+Suppr : redémarrage
		    && (ucModifiers & (LCTRL | RCTRL))	// Ctrl+Alt+Fin : arrêt
		    && (ucModifiers & (ALT | ALTGR)))
		{
			if (ucKey == 0x4C)
			{
				s_pThis->m_bRebootRequest = true;
			}
			else
			{
				s_pThis->m_bHaltRequest = true;
			}
			continue;
		}
		if (ucKey == 0x4C)			// Suppr = BKSP (comme Phosphoric)
		{
			ucKey = 0x2A;
		}
		ucKey = s_KeyMap[ucKey];

		for (unsigned j = 0; j < 64; j++)
		{
			if (s_OricKeys[j] == ucKey)
			{
				Matrix[j / 8] &= ~(1 << (j % 8));
				break;
			}
		}
	}

	memcpy (oric_machine_keyboard_matrix (), Matrix, sizeof Matrix);
}

// ── Mesure de performance ─────────────────────────────────────────────────
// Ajoutée sur demande (F12) à la fin de oric/perf.txt, pour être lue sur un
// autre ordinateur : chaque appui donne une mesure numérotée, avec le temps
// écoulé depuis le démarrage. L'écriture sur la carte SD peut provoquer un
// petit à-coup.
// Cœur 0 : durée d'une activité commencée à nStart ; rend l'heure actuelle
unsigned CKernel::Core0Time (unsigned nActivity, unsigned nStart)
{
	unsigned nNow = CTimer::GetClockTicks ();
	unsigned nTime = nNow - nStart;
	if (nTime > m_nAct0Max[nActivity])
	{
		m_nAct0Max[nActivity] = nTime;
	}
	if (nTime > m_nAct0Request[nActivity])
	{
		m_nAct0Request[nActivity] = nTime;
	}
	return nNow;
}

// Fréquence, température et état du firmware (bit 0 sous-tension, 1
// fréquence plafonnée, 2 ralenti, 3 limite de température douce ; bits
// 16-19 : déjà arrivé depuis le démarrage) : appels au firmware
void CKernel::FirmwareState (unsigned *pMHz, unsigned *pTemp, unsigned *pThrottled)
{
	*pMHz = CMachineInfo::Get ()->GetClockRate (CLOCK_ID_ARM) / 1000000;
	*pTemp = s_pThis->m_CPUThrottle.GetTemperature ();
	CBcmPropertyTags Tags;
	TPropertyTagSimple TagThrottled;
	TagThrottled.nValue = 0;
	*pThrottled = Tags.GetTag (PROPTAG_GET_THROTTLED, &TagThrottled, sizeof TagThrottled, 4)
		      ? TagThrottled.nValue : 0xFFFFFFFF;
}

#define LATE_LINES_MAX	1000		// lignes détaillées des retards

// Cœur 0 : une trame demandée nLate µs après son échéance. Au-delà de 10 ms,
// une ligne dans le journal avec l'activité la plus longue depuis la demande
// précédente (au plus LATE_LINES_MAX lignes, le journal écrit lui-même sur
// la carte ; ensuite, seulement le résumé de chaque heure)
void CKernel::Core0Late (unsigned nLate)
{
	if (nLate > m_nLateMax)
	{
		m_nLateMax = nLate;
	}
	if (nLate > 5000)
	{
		m_nLateCount++;
		m_nHourLate5++;
	}
	if (nLate > 10000)
	{
		m_nHourLate10++;
		if (nLate > m_nHourLateMax)
		{
			m_nHourLateMax = nLate;
			m_nHourLateAt = CTimer::Get ()->GetUptime ();
		}
		if (m_nLateLogged >= LATE_LINES_MAX)
		{
			m_nHourUnlogged++;
		}
	}
	if (nLate > 10000 && m_nLateLogged < LATE_LINES_MAX)
	{
		static const char *Names[Act0Nb] =
			{ "taches", "relais", "divers", "USB", "son", "journal" };
		unsigned nMax = 0;
		for (unsigned i = 1; i < Act0Nb; i++)
		{
			if (m_nAct0Request[i] > m_nAct0Request[nMax])
			{
				nMax = i;
			}
		}
		unsigned nUptime = CTimer::Get ()->GetUptime ();
		// Fréquence et température : une fois par seconde au plus (appels
		// au firmware) ; rapports du clavier USB par seconde depuis la
		// ligne précédente
		static unsigned s_nLastSecond = ~0U;
		static unsigned s_nMHz, s_nTemp, s_nThrottled;
		if (nUptime != s_nLastSecond)
		{
			s_nLastSecond = nUptime;
			FirmwareState (&s_nMHz, &s_nTemp, &s_nThrottled);
		}
		unsigned nNow = CTimer::GetClockTicks ();
		unsigned nReports = m_nKeyReports;
		unsigned nElapsed = nNow - m_nKeyReportsTicks;
		unsigned nPerSecond = nElapsed > 0
			? (unsigned) ((u64) (nReports - m_nKeyReportsLogged) * 1000000 / nElapsed) : 0;
		m_nKeyReportsLogged = nReports;
		m_nKeyReportsTicks = nNow;
		JournalPrintf ("Coeur 0 : trame en retard de %u ms a %u:%02u:%02u"
			       " (plus long : %s %u ms ; coeur 1 : trame %u ms dont son %u,"
			       " image %u ms ; %u MHz %u C etat %X ; clavier %u rapports/s)\n",
			       nLate / 1000,
			       nUptime / 3600, nUptime / 60 % 60, nUptime % 60,
			       Names[nMax], m_nAct0Request[nMax] / 1000, m_nLastEmu / 1000,
			       m_nLastAudio / 1000, m_nLastBlit / 1000,
			       s_nMHz, s_nTemp, s_nThrottled, nPerSecond);
		m_nLateLogged++;
		if (m_nLateLogged == LATE_LINES_MAX)
		{
			JournalPrintf ("Coeur 0 : %u lignes de retard notees, la suite dans le"
				       " resume de chaque heure\n", LATE_LINES_MAX);
		}
	}
	memset (m_nAct0Request, 0, sizeof m_nAct0Request);
}

// Cœur 0 : fenêtres de 10 s, comme les mesures du cœur 1
void CKernel::Core0Window (unsigned nNow)
{
	// Fenêtre de 10 s du cœur 1 terminée : relevée pour le résumé de l'heure
	// (à chaque tour : les deux fenêtres ne sont pas en phase)
	unsigned nWindows = m_nWindows;
	if (nWindows != m_nHourWindowsSeen)
	{
		DataMemBarrier ();
		m_nHourWindowsSeen = nWindows;
		if (m_nLastMax > m_nHourEmuMax)
		{
			m_nHourEmuMax = m_nLastMax;
		}
		m_nHourSkipped += m_nLastSkipped;
	}

	if (nNow - m_nCore0WindowStart < STATS_FRAMES * FRAME_US)
	{
		return;
	}
	m_nCore0WindowStart = nNow;
	m_nCore0Windows++;
	for (unsigned i = 0; i < Act0Nb; i++)
	{
		m_nAct0Last[i] = m_nAct0Max[i];
		if (m_nAct0Max[i] > m_nAct0Worst[i])
		{
			m_nAct0Worst[i] = m_nAct0Max[i];
		}
		if (m_nAct0Max[i] > m_nAct0Hour[i])
		{
			m_nAct0Hour[i] = m_nAct0Max[i];
		}
		m_nAct0Max[i] = 0;
	}
	if (CTimer::Get ()->GetUptime () >= m_nHourNext)
	{
		HourSummary ();
	}
	m_nLateLast = m_nLateMax;
	if (m_nLateMax > m_nLateWorst)
	{
		m_nLateWorst = m_nLateMax;
	}
	m_nLateMax = 0;
	m_nLateCountLast = m_nLateCount;
	m_nLateCount = 0;
}

// Cœur 0, chaque heure de marche : une ligne dans le journal, même sans
// retard (la Pi tourne encore, fréquence, température)
void CKernel::HourSummary (void)
{
	unsigned nHour = m_nHourNext / 3600;

	char Fin[40] = "heure inconnue";
	if (m_bClockSet)
	{
		time_t nUTC = CTimer::Get ()->GetUniversalTime ();
		struct tm Local;
		if (localtime_r (&nUTC, &Local) != 0)
		{
			snprintf (Fin, sizeof Fin, "%02d/%02d/%04d %02d:%02d",
				  Local.tm_mday, Local.tm_mon + 1, Local.tm_year + 1900,
				  Local.tm_hour, Local.tm_min);
		}
	}

	static const char *Names[Act0Nb] =
		{ "taches", "relais", "divers", "USB", "son", "journal" };
	unsigned nMax = 0;
	for (unsigned i = 1; i < Act0Nb; i++)
	{
		if (m_nAct0Hour[i] > m_nAct0Hour[nMax])
		{
			nMax = i;
		}
	}

	unsigned nMHz, nTemp, nThrottled;
	FirmwareState (&nMHz, &nTemp, &nThrottled);

	CString Pire;
	if (m_nHourLate10 > 0)
	{
		Pire.Format (", pire %u ms a %u:%02u:%02u", m_nHourLateMax / 1000,
			     m_nHourLateAt / 3600, m_nHourLateAt / 60 % 60, m_nHourLateAt % 60);
	}
	CString NonNotes;
	if (m_nHourUnlogged > 0)
	{
		NonNotes.Format (" (%u sans ligne detaillee)", m_nHourUnlogged);
	}
	JournalPrintf ("Heure %u de marche (fin le %s) : coeur 0 : %u trame(s) en retard"
		       " de plus de 10 ms%s%s, %u de plus de 5 ms, %u recalage(s) ;"
		       " coeur 1 : pire trame %u ms, %u image(s) sautee(s) ;"
		       " plus long au coeur 0 : %s %u ms ; %u MHz %u C etat %X\n",
		       nHour, Fin, m_nHourLate10, (const char *) Pire, (const char *) NonNotes,
		       m_nHourLate5, m_nRecal - m_nHourRecal,
		       m_nHourEmuMax / 1000, m_nHourSkipped,
		       Names[nMax], m_nAct0Hour[nMax] / 1000,
		       nMHz, nTemp, nThrottled);

	m_nHourNext += 3600;
	m_nHourLate5 = m_nHourLate10 = m_nHourLateMax = m_nHourLateAt = 0;
	m_nHourRecal = m_nRecal;
	m_nHourUnlogged = 0;
	m_nHourEmuMax = m_nHourSkipped = 0;
	memset (m_nAct0Hour, 0, sizeof m_nAct0Hour);
}

void CKernel::WritePerf (void)
{
	FILE *pFile = fopen ("oric/perf.txt", "a");
	if (pFile == 0)
	{
		return;
	}

	unsigned nUptime = CTimer::Get ()->GetUptime ();	// secondes
	unsigned nARM = CMachineInfo::Get ()->GetClockRate (CLOCK_ID_ARM);

	fprintf (pFile, "=== mesure %u, %u min %02u s apres le demarrage ===\n",
		 ++m_nPerfCount, nUptime / 60, nUptime % 60);
	fprintf (pFile, "Phosphoric %s sur Circle - temps d'emulation d'une trame\n",
		 oric_machine_version ());
	fprintf (pFile, "processeur ARM         : %u MHz (maximum %u MHz), %u C\n",
		 nARM / 1000000, m_CPUThrottle.GetMaxClockRate () / 1000000,
		 m_CPUThrottle.GetTemperature ());
	fprintf (pFile, "budget par trame       : %u us (50 Hz)\n", FRAME_US);
	if (m_nWindows == 0)
	{
		fprintf (pFile, "pas encore de mesure : attendre 10 s apres le demarrage\n");
	}
	else
	{
		fprintf (pFile, "dernieres 10 s        : moyenne %u us, max %u us, %u images sautees\n",
			 m_nLastAvg, m_nLastMax, m_nLastSkipped);
		fprintf (pFile, "pire trame depuis le demarrage : %u us (%u mesures de 10 s)\n",
			 m_nWorst, m_nWindows);
		fprintf (pFile, "charge moyenne        : %u %%\n", m_nLastAvg * 100 / FRAME_US);
	}
	fprintf (pFile, "son HDMI              : %s\n", m_pSound != 0 ? "actif" : "inactif");
	if (m_nCore0Windows != 0)
	{
		// Cœur 0 : retard des demandes de trame, durées de ses activités
		fprintf (pFile, "coeur 0, dernieres 10 s : retard max %u us, %u trames en retard (> 5 ms)\n",
			 m_nLateLast, m_nLateCountLast);
		fprintf (pFile, "coeur 0 depuis le demarrage : retard max %u us, %u recalages, %u lignes au journal (> 10 ms)\n",
			 m_nLateWorst, m_nRecal, m_nLateLogged);
		static const char *Names[Act0Nb] =
			{ "taches (reseau...)", "relais reseau", "divers", "USB", "son", "journal" };
		fprintf (pFile, "activites du coeur 0, plus longue duree (us) : 10 s / depuis le demarrage\n");
		for (unsigned i = 0; i < Act0Nb; i++)
		{
			fprintf (pFile, "  %-20s : %6u / %6u\n", Names[i], m_nAct0Last[i],
				 m_nAct0Worst[i] > m_nAct0Last[i] ? m_nAct0Worst[i] : m_nAct0Last[i]);
		}
	}
	fprintf (pFile, "\n");
	fclose (pFile);
}

// ── Affichage ────────────────────────────────────────────────────────────
// L'image RGB888 de Phosphoric (240x224) est copiée dans le framebuffer
// 16 bits de Circle (taille : width= height= de cmdline.txt), puis le GPU
// l'agrandit à l'écran en gardant les proportions (avec un léger flou).
//   pixels=tele   : points 1,23 fois plus larges que hauts, comme sur un
//                   téléviseur PAL (point de l'Oric à 6 MHz, points carrés
//                   à 14,75 MHz : 14,75 / 6 / 2 trames) ; width=590 height=448
//   pixels=carres : points carrés (comme Oricutron) ; width=240 height=224
//   couleurs=tele : les 6 couleurs comme sur le téléviseur de Pierre (réglage
//                   de cpa-oric, docs/console-distance.md § 9) ; =pures : 00/FF
//   saturation=, luminosite= (en %, défaut 100), puis rouge=RRGGBB... : la
//                   palette des 8 couleurs, calculée une fois
// En hauteur, chaque ligne est répétée un nombre entier de fois ; en largeur,
// chaque point de l'écran prend la part des points de l'Oric qu'il couvre :
// au plus un point adouci par bord, comme la page web de cpa-oric.

#define TELE_RATIO_X100	123
#define MAX_SRC_WIDTH	512
#define MAX_OUT_WIDTH	4096

// Couleurs Tele de cpa-oric (tools/remote.html), dans l'ordre de l'Oric
// (bit 0 rouge, bit 1 vert, bit 2 bleu)
static const u8 s_TeleRGB[8][3] =
{
	{0x00, 0x00, 0x00}, {0xFF, 0x2A, 0x1A}, {0x2E, 0xC2, 0x2E}, {0xFD, 0xDE, 0x53},
	{0x0A, 0x3C, 0xFF}, {0xEE, 0x22, 0xEE}, {0x18, 0xE8, 0xE8}, {0xFF, 0xFF, 0xFF}
};

// Palette affichée (SetupDisplay), et noms des couleurs dans oric.cfg
static u8 s_Palette[8][3];
static const char *const s_ColorName[8] =
{
	"noir", "rouge", "vert", "jaune", "bleu", "magenta", "cyan", "blanc"
};

static u8 Clamp255 (int nValue)
{
	return nValue < 0 ? 0 : nValue > 255 ? 255 : nValue;
}

static u16 s_SrcCol[MAX_OUT_WIDTH];	// point de l'Oric à gauche de chaque point de l'écran
static u16 s_Weight[MAX_OUT_WIDTH];	// sa part, sur 256 (le reste au point suivant)

// Calcule l'agrandissement une fois pour toutes (cœur 0, avant l'émulation).
void CKernel::SetupDisplay (void)
{
	const char *pPixels = Option ("pixels", "tele");
	const char *pColors = Option ("couleurs", "tele");
	bool bTelePixels = strcmp (pPixels, "carres") != 0;
	bool bTeleColors = strcmp (pColors, "pures") != 0;
	int nSaturation = OptionDecimal ("saturation", 100);
	int nBrightness = OptionDecimal ("luminosite", 100);

	for (unsigned i = 0; i < 8; i++)
	{
		u8 *pRGB = s_Palette[i];
		for (unsigned c = 0; c < 3; c++)
		{
			pRGB[c] = bTeleColors ? s_TeleRGB[i][c] : (i >> c & 1) * 0xFF;
		}

		// Saturation autour du gris de même luminance, puis luminosité
		int nGray = (pRGB[0] * 77 + pRGB[1] * 150 + pRGB[2] * 29) >> 8;
		for (unsigned c = 0; c < 3; c++)
		{
			int nValue = nGray + (pRGB[c] - nGray) * nSaturation / 100;
			pRGB[c] = Clamp255 (nValue * nBrightness / 100);
		}

		const char *pValue = Option (s_ColorName[i]);	// rouge=FF2A1A
		if (pValue != 0)
		{
			char *pEnd;
			unsigned long nRGB = strtoul (pValue, &pEnd, 16);
			if (*pEnd == '\0' && pEnd - pValue == 6)
			{
				pRGB[0] = nRGB >> 16;
				pRGB[1] = nRGB >> 8;
				pRGB[2] = nRGB;
			}
			else
			{
				JournalPrintf ("Affichage : %s=%s ignore (RRGGBB attendu)\n",
					       s_ColorName[i], pValue);
			}
		}
	}

	int nSrcWidth, nSrcHeight;
	oric_machine_framebuffer (&nSrcWidth, &nSrcHeight);

	CBcmFrameBuffer *pFrameBuffer = mScreen.GetFrameBuffer ();
	unsigned nFBWidth  = pFrameBuffer->GetWidth ();
	unsigned nFBHeight = pFrameBuffer->GetHeight ();

	m_nScaleY = nFBHeight / nSrcHeight;
	if (m_nScaleY == 0)
	{
		m_nScaleY = 1;			// écran trop petit : image coupée en bas
	}
	m_nOutHeight = nSrcHeight * m_nScaleY;
	if (m_nOutHeight > nFBHeight)
	{
		m_nOutHeight = nFBHeight;
	}

	unsigned nWanted = nSrcWidth * m_nScaleY * (bTelePixels ? TELE_RATIO_X100 : 100) / 100;
	m_nOutWidth = nWanted;
	if (m_nOutWidth > nFBWidth)
	{
		m_nOutWidth = nFBWidth;
	}
	if (m_nOutWidth > MAX_OUT_WIDTH)
	{
		m_nOutWidth = MAX_OUT_WIDTH;
	}
	m_nOffsetX = (nFBWidth  - m_nOutWidth) / 2;
	m_nOffsetY = (nFBHeight - m_nOutHeight) / 2;

	// Point j de l'écran = intervalle [j, j+1[ * nSrcWidth / m_nOutWidth de la ligne de l'Oric
	for (unsigned j = 0; j < m_nOutWidth; j++)
	{
		u64 nStart = (u64) j * nSrcWidth * 65536 / m_nOutWidth;
		u64 nEnd   = (u64) (j + 1) * nSrcWidth * 65536 / m_nOutWidth;
		unsigned nCol = nStart >> 16;
		u64 nBoundary = (u64) (nCol + 1) << 16;
		s_SrcCol[j] = nCol;
		s_Weight[j] = (nEnd <= nBoundary || nCol + 1 >= (unsigned) nSrcWidth)
			      ? 256 : (unsigned) ((nBoundary - nStart) * 256 / (nEnd - nStart));
	}

	// Cadre noir autour de l'image
	u16 *pDest = (u16 *) (uintptr) pFrameBuffer->GetBuffer ();
	unsigned nPitch = pFrameBuffer->GetPitch () / sizeof (u16);
	for (unsigned y = 0; y < nFBHeight; y++)
	{
		memset (pDest + y * nPitch, 0, nFBWidth * sizeof (u16));
	}

	JournalPrintf ("Affichage : framebuffer %ux%u, image %ux%u, pixels=%s, couleurs=%s,"
		       " saturation=%d, luminosite=%d\n",
		       nFBWidth, nFBHeight, m_nOutWidth, m_nOutHeight,
		       bTelePixels ? "tele" : "carres", bTeleColors ? "tele" : "pures",
		       nSaturation, nBrightness);
	JournalPrintf ("Palette :");
	for (unsigned i = 0; i < 8; i++)
	{
		JournalPrintf (" %s=%02X%02X%02X", s_ColorName[i],
			       s_Palette[i][0], s_Palette[i][1], s_Palette[i][2]);
	}
	JournalPrintf ("\n");
	if (m_nOutWidth < nWanted || m_nOutHeight < (unsigned) nSrcHeight)
	{
		JournalPrintf ("Affichage : framebuffer trop petit, mettre %s dans cmdline.txt\n",
			       bTelePixels ? "width=590 height=448" : "width=240 height=224");
	}
}

void CKernel::Blit (void)
{
	CBcmFrameBuffer *pFrameBuffer = mScreen.GetFrameBuffer ();
	unsigned nPitch = pFrameBuffer->GetPitch () / sizeof (u16);
	u16 *pDest = (u16 *) (uintptr) pFrameBuffer->GetBuffer () + m_nOffsetY * nPitch + m_nOffsetX;

	int nSrcWidth, nSrcHeight;
	const u8 *pSrc = oric_machine_framebuffer (&nSrcWidth, &nSrcHeight);
	if (nSrcWidth > MAX_SRC_WIDTH)
	{
		return;
	}

	static u8 Line[MAX_SRC_WIDTH][3];	// ligne de l'Oric, palette appliquée

	for (unsigned y = 0; y < m_nOutHeight / m_nScaleY; y++)
	{
		const u8 *pIn = pSrc + y * nSrcWidth * 3;
		for (int x = 0; x < nSrcWidth; x++, pIn += 3)
		{
			const u8 *pRGB = pIn;
			unsigned r = pIn[0], g = pIn[1], b = pIn[2];
			if (   (r == 0 || r == 0xFF) && (g == 0 || g == 0xFF)
			    && (b == 0 || b == 0xFF))
			{
				pRGB = s_Palette[(r & 1) | (g & 2) | (b & 4)];
			}
			Line[x][0] = pRGB[0];
			Line[x][1] = pRGB[1];
			Line[x][2] = pRGB[2];
		}

		u16 *pOut = pDest + y * m_nScaleY * nPitch;
		for (unsigned j = 0; j < m_nOutWidth; j++)
		{
			const u8 *p0 = Line[s_SrcCol[j]];
			unsigned w = s_Weight[j];
			if (w == 256)
			{
				pOut[j] = COLOR16 (p0[0] >> 3, p0[1] >> 3, p0[2] >> 3);
			}
			else
			{
				const u8 *p1 = p0 + 3;
				unsigned r = (p0[0] * w + p1[0] * (256 - w)) >> 8;
				unsigned g = (p0[1] * w + p1[1] * (256 - w)) >> 8;
				unsigned b = (p0[2] * w + p1[2] * (256 - w)) >> 8;
				pOut[j] = COLOR16 (r >> 3, g >> 3, b >> 3);
			}
		}
		for (unsigned k = 1; k < m_nScaleY; k++)
		{
			memcpy (pOut + k * nPitch, pOut, m_nOutWidth * sizeof (u16));
		}
	}
}
