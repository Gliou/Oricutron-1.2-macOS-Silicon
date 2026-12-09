/*
**  Oricutron - émulateur Oric, Copyright (C) 2009-2014 Peter Gordon
**  6551_midi.c - Copyright (C) 2026 GliouCNR©70
**  (licence GPL version 2, comme le reste d'Oricutron)
**
**  This program is free software; you can redistribute it and/or
**  modify it under the terms of the GNU General Public License
**  as published by the Free Software Foundation, version 2
**  of the License.
**
**  This program is distributed in the hope that it will be useful,
**  but WITHOUT ANY WARRANTY; without even the implied warranty of
**  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**  GNU General Public License for more details.
**
**  You should have received a copy of the GNU General Public License
**  along with this program; if not, write to the Free Software
**  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
**
**  6551 ACIA back-end : MIDI input (CoreMIDI, macOS / iOS)
**
**  Créé le 2026-12-06 by GliouCNR©70
**
**  Les octets MIDI reçus d'un clavier (Arturia KeyStep ou tout clavier
**  USB-MIDI reconnu par macOS) arrivent dans le registre de données de
**  l'ACIA, comme sur un vrai Oric équipé d'une LOCI dont le firmware passe
**  le MIDI USB à son ACIA imitée en $0380. Le programme Oric lit l'état en
**  base+1 (bit 3 = octet reçu) et l'octet en base+0.
**
**  Réglage : serial = 'midi'          (toutes les sources MIDI)
**            serial = 'midi:KeyStep'  (seulement les sources dont le nom
**                                      contient « KeyStep »)
**            serial_address = $380    (adresse de l'ACIA de la LOCI)
**  Oricutron crée aussi une destination MIDI virtuelle « Oricutron » à
**  laquelle n'importe quel logiciel du Mac peut envoyer des notes.
**
**  Modifié le 2026-12-06 by GliouCNR©70 : sortie MIDI - les octets que
**  l'Oric écrit dans l'ACIA partent vers les claviers (demande d'identité).
**  Modifié le 2026-12-06 by GliouCNR©70 : clavier débranché puis rebranché,
**  ou remplacé par un autre - la liste des sources est relue chaque seconde.
**  Modifié le 2026-12-07 by GliouCNR©70 : l'ACIA MIDI reste en place quand
**  la machine est relancée (double-clic sur une disquette).
**  Modifié le 2026-12-07 by GliouCNR©70 : nom du clavier - quand l'Oric
**  envoie une demande d'identité (F0 7E xx 06 01 F7), il reçoit aussi
**  F0 7D 4E 41 4D 45 <nom en majuscules> F7 ("NAME" ; d'abord "NOM",
**  modifié le 2026-12-09 by GliouCNR©70), avec le nom que macOS donne au
**  clavier, comme le fait le firmware MIDI de la LOCI.
*/

#include "system.h"
#include "6502.h"
#include "via.h"
#include "8912.h"
#include "gui.h"
#include "disk.h"
#include "monitor.h"
#include "6551.h"
#include "machine.h"

#ifdef BACKEND_MIDI

#include <CoreMIDI/CoreMIDI.h>
#include <CoreFoundation/CoreFoundation.h>

/* File d'attente à un seul producteur (fil CoreMIDI) et un seul consommateur
** (fil de l'émulateur) : pas de verrou, seulement des accès atomiques. */
#define MIDI_BUF_SIZE 1024              /* puissance de 2 */
static Uint8 midi_buf[MIDI_BUF_SIZE];
static volatile unsigned int midi_head = 0;   /* écrit par CoreMIDI */
static volatile unsigned int midi_tail = 0;   /* écrit par l'émulateur */

static MIDIClientRef   midi_client = 0;
static MIDIPortRef     midi_inport = 0;
static MIDIPortRef     midi_outport = 0;
static MIDIEndpointRef midi_virtual = 0;
static char            midi_filter[ACIA_BACKEND_NAME_LEN] = "";

static void midi_push(Uint8 b)
{
  unsigned int head = __atomic_load_n(&midi_head, __ATOMIC_RELAXED);
  unsigned int tail = __atomic_load_n(&midi_tail, __ATOMIC_ACQUIRE);
  if(((head + 1) & (MIDI_BUF_SIZE-1)) == tail)
    return;                             /* plein : octet perdu */
  midi_buf[head] = b;
  __atomic_store_n(&midi_head, (head + 1) & (MIDI_BUF_SIZE-1), __ATOMIC_RELEASE);
}

static void midi_read_proc(const MIDIPacketList *list, void *readcon, void *srccon)
{
  const MIDIPacket *pkt = &list->packet[0];
  UInt32 i, j;
  for(i = 0; i < list->numPackets; i++)
  {
    for(j = 0; j < pkt->length; j++)
      midi_push(pkt->data[j]);
    pkt = MIDIPacketNext(pkt);
  }
}

/* Sources déjà branchées : leur identifiant CoreMIDI et leur référence.
** (Modifié le 2026-12-06 by GliouCNR©70 - la liste des sources est relue
** chaque seconde par l'émulateur : un clavier débranché puis un autre
** branché est relié tout seul, sans compter sur les avis de CoreMIDI, qui
** n'arrivent pas toujours.) */
#define MIDI_MAX_SRC 64
static SInt32          conn_uid[MIDI_MAX_SRC];
static MIDIEndpointRef conn_ref[MIDI_MAX_SRC];
static int             conn_n = 0;
static Uint32          midi_scan_ticks = 0;

/* Branche une source si son nom correspond au filtre (vide = toutes). */
static SDL_bool midi_connect_source(MIDIEndpointRef src)
{
  if(midi_filter[0])
  {
    CFStringRef name = NULL;
    char cname[256] = "";
    if(MIDIObjectGetStringProperty(src, kMIDIPropertyDisplayName, &name) == noErr && name)
    {
      CFStringGetCString(name, cname, sizeof(cname), kCFStringEncodingUTF8);
      CFRelease(name);
    }
    if(!strcasestr(cname, midi_filter))
      return SDL_FALSE;
  }
  return (MIDIPortConnectSource(midi_inport, src, NULL) == noErr) ? SDL_TRUE : SDL_FALSE;
}

/* Relit la liste des sources : branche les nouvelles, oublie les disparues. */
static void midi_connect_all(void)
{
  SInt32          new_uid[MIDI_MAX_SRC];
  MIDIEndpointRef new_ref[MIDI_MAX_SRC];
  int new_n = 0, k;
  ItemCount n = MIDIGetNumberOfSources(), i;
  for(i = 0; i < n && new_n < MIDI_MAX_SRC; i++)
  {
    MIDIEndpointRef src = MIDIGetSource(i);
    SInt32 uid = 0;
    SDL_bool deja = SDL_FALSE;
    MIDIObjectGetIntegerProperty(src, kMIDIPropertyUniqueID, &uid);
    for(k = 0; k < conn_n; k++)
      if(conn_uid[k] == uid && conn_ref[k] == src)
        deja = SDL_TRUE;
    if(deja || midi_connect_source(src))
    {
      new_uid[new_n] = uid;
      new_ref[new_n] = src;
      new_n++;
    }
  }
  memcpy(conn_uid, new_uid, sizeof(SInt32) * new_n);
  memcpy(conn_ref, new_ref, sizeof(MIDIEndpointRef) * new_n);
  conn_n = new_n;
}

/* Avis de CoreMIDI : rien à faire ici, la liste est relue chaque seconde. */
static void midi_notify_proc(const MIDINotification *msg, void *refcon)
{
}

static void midi_done(struct acia* acia)
{
  /* Le client CoreMIDI reste ouvert (un seul par processus) ; on vide
  ** seulement la file pour repartir proprement. */
  midi_tail = midi_head;
  /* Pas acia_init_none : elle met aciabackend à « none », et l'ACIA MIDI
  ** était perdue quand Oricutron relance la machine (double-clic sur une
  ** .dsk : passage au Microdisc). On retire seulement nos fonctions. */
  acia->done = NULL;
  acia->stat = NULL;
  acia->has_byte = NULL;
  acia->get_byte = NULL;
  acia->put_byte = NULL;
}

/* --- Nom du clavier (ajouté le 2026-12-07 by GliouCNR©70) ------------------
** Préparé par le fil de l'émulateur (dans midi_put_byte), servi avant les
** octets du clavier, mais jamais au milieu d'un SysEx du clavier. */
#define NOM_MAX 29
static Uint8    nom_buf[NOM_MAX + 7];
static int      nom_len = 0, nom_pos = 0;
static SDL_bool rx_sysex = SDL_FALSE;   /* flux du clavier dans un SysEx */

static void midi_cfstr(CFStringRef s, char *buf, int len)
{
  buf[0] = 0;
  if(s)
  {
    CFStringGetCString(s, buf, len, kCFStringEncodingUTF8);
    CFRelease(s);
  }
}

static void midi_prepare_name(void)
{
  char nom[256] = "", fab[128] = "", tout[400];
  CFStringRef s;
  int i, n = 0;
  if(conn_n == 0)
    return;
  s = NULL;
  MIDIObjectGetStringProperty(conn_ref[0], kMIDIPropertyDisplayName, &s);
  midi_cfstr(s, nom, sizeof(nom));
  s = NULL;
  MIDIObjectGetStringProperty(conn_ref[0], kMIDIPropertyManufacturer, &s);
  midi_cfstr(s, fab, sizeof(fab));
  /* "Akai LPK25 Wireless" contient déjà le fabricant : on ne le double pas */
  if(fab[0] && strncasecmp(nom, fab, strlen(fab)) != 0)
    snprintf(tout, sizeof(tout), "%s %s", fab, nom);
  else
    snprintf(tout, sizeof(tout), "%s", nom);
  nom_buf[0] = 0xF0; nom_buf[1] = 0x7D;
  nom_buf[2] = 'N';  nom_buf[3] = 'A';  nom_buf[4] = 'M';  nom_buf[5] = 'E';
  for(i = 0; tout[i] && n < NOM_MAX; i++)
  {
    unsigned char c = (unsigned char)tout[i];
    if(c < 0x20 || c > 0x7E)
      c = ' ';                           /* accents : l'Oric n'a que l'ASCII */
    if(c >= 'a' && c <= 'z')
      c -= 32;
    if(c == ' ' && (n == 0 || nom_buf[6 + n - 1] == ' '))
      continue;
    nom_buf[6 + n++] = c;
  }
  while(n && nom_buf[6 + n - 1] == ' ')
    n--;
  if(n == 0)
    return;
  nom_buf[6 + n] = 0xF7;
  nom_pos = 0;
  nom_len = n + 7;
}

static SDL_bool midi_name_ready(void)
{
  return (nom_pos < nom_len && !rx_sysex) ? SDL_TRUE : SDL_FALSE;
}

static Uint8 midi_stat(Uint8 stat)
{
  /* Porteuse et DSR toujours présents (bits actifs à 0) */
  return (stat & ~(ASTF_CARRIER|ASTF_DSR));
}

static SDL_bool midi_has_byte(Uint8* data)
{
  unsigned int tail;
  Uint32 now = SDL_GetTicks();
  if(now - midi_scan_ticks >= 1000)     /* un clavier de plus ou de moins ? */
  {
    midi_scan_ticks = now;
    midi_connect_all();
  }
  if(midi_name_ready())
  {
    *data = nom_buf[nom_pos];
    return SDL_TRUE;
  }
  tail = __atomic_load_n(&midi_tail, __ATOMIC_RELAXED);
  if(tail == __atomic_load_n(&midi_head, __ATOMIC_ACQUIRE))
    return SDL_FALSE;
  *data = midi_buf[tail];
  return SDL_TRUE;
}

static SDL_bool midi_get_byte(Uint8* data)
{
  unsigned int tail;
  if(midi_name_ready())
  {
    *data = nom_buf[nom_pos++];
    return SDL_TRUE;
  }
  tail = __atomic_load_n(&midi_tail, __ATOMIC_RELAXED);
  if(tail == __atomic_load_n(&midi_head, __ATOMIC_ACQUIRE))
    return SDL_FALSE;
  *data = midi_buf[tail];
  if(*data == 0xF0)
    rx_sysex = SDL_TRUE;
  else if(*data >= 0x80 && *data < 0xF8)
    rx_sysex = SDL_FALSE;               /* F7 ou autre octet d'état */
  __atomic_store_n(&midi_tail, (tail + 1) & (MIDI_BUF_SIZE-1), __ATOMIC_RELEASE);
  return SDL_TRUE;
}

/* --- Sortie MIDI (ajoutée le 2026-12-06 by GliouCNR©70) ---------------------
** Les octets écrits par l'Oric dans l'ACIA sont regroupés en messages
** complets, puis envoyés à toutes les destinations MIDI du Mac (sauf la
** nôtre, et seulement celles du filtre s'il y en a un). Sert par exemple à la
** demande d'identité F0 7E 7F 06 01 F7, à laquelle le clavier répond par son
** fabricant et son modèle. */
static Uint8 out_buf[256];
static int   out_len = 0;
static int   out_need = 0;               /* octets attendus pour finir le message */
static Uint8 out_status = 0;             /* dernier octet d'état (running status) */

static int midi_data_len(Uint8 status)
{
  switch(status & 0xF0)
  {
    case 0xC0: case 0xD0: return 1;
    case 0xF0:
      if(status == 0xF1 || status == 0xF3) return 1;
      if(status == 0xF2) return 2;
      return 0;
    default:   return 2;
  }
}

static SDL_bool midi_dest_ok(MIDIEndpointRef dst)
{
  CFStringRef name = NULL;
  char cname[256] = "";
  if(dst == midi_virtual)
    return SDL_FALSE;
  if(!midi_filter[0])
    return SDL_TRUE;
  if(MIDIObjectGetStringProperty(dst, kMIDIPropertyDisplayName, &name) == noErr && name)
  {
    CFStringGetCString(name, cname, sizeof(cname), kCFStringEncodingUTF8);
    CFRelease(name);
  }
  return strcasestr(cname, midi_filter) ? SDL_TRUE : SDL_FALSE;
}

static void midi_send(const Uint8 *bytes, int len)
{
  Byte storage[512];
  MIDIPacketList *list = (MIDIPacketList *)storage;
  MIDIPacket *pkt = MIDIPacketListInit(list);
  ItemCount n = MIDIGetNumberOfDestinations(), i;
  pkt = MIDIPacketListAdd(list, sizeof(storage), pkt, 0, len, bytes);
  if(!pkt || !midi_outport)
    return;
  for(i = 0; i < n; i++)
  {
    MIDIEndpointRef dst = MIDIGetDestination(i);
    if(midi_dest_ok(dst))
      MIDISend(midi_outport, dst, list);
  }
}

static SDL_bool midi_put_byte(Uint8 data)
{
  if(data >= 0xF8)                       /* temps réel : envoyé tout seul */
  {
    midi_send(&data, 1);
    return SDL_TRUE;
  }
  if(data == 0xF0)                       /* début de SysEx */
  {
    out_buf[0] = data;
    out_len = 1;
    out_need = -1;                       /* jusqu'à F7 */
    out_status = 0;
    return SDL_TRUE;
  }
  if(out_need < 0)                       /* dans un SysEx */
  {
    if(out_len < (int)sizeof(out_buf))
      out_buf[out_len++] = data;
    if(data == 0xF7)
    {
      /* Demande d'identité : on prépare aussi le nom du clavier */
      if(out_len == 6 && out_buf[1] == 0x7E && out_buf[3] == 0x06 && out_buf[4] == 0x01)
        midi_prepare_name();
      midi_send(out_buf, out_len);
      out_len = 0;
      out_need = 0;
    }
    return SDL_TRUE;
  }
  if(data & 0x80)                        /* octet d'état */
  {
    out_status = (data < 0xF0) ? data : 0;
    out_buf[0] = data;
    out_len = 1;
    out_need = midi_data_len(data);
  }
  else                                   /* donnée */
  {
    if(out_len == 0)
    {
      if(!out_status)
        return SDL_TRUE;                 /* donnée sans état : ignorée */
      out_buf[0] = out_status;
      out_len = 1;
      out_need = midi_data_len(out_status);
    }
    out_buf[out_len++] = data;
    out_need--;
  }
  if(out_need == 0)
  {
    midi_send(out_buf, out_len);
    out_len = 0;
  }
  return SDL_TRUE;
}

SDL_bool acia_init_midi(struct acia* acia)
{
  const char *p = strchr(acia->oric->aciabackendname, ':');
  strncpy(midi_filter, p ? p+1 : "", sizeof(midi_filter)-1);
  midi_filter[sizeof(midi_filter)-1] = 0;

  if(!midi_client)
  {
    if(MIDIClientCreate(CFSTR("Oricutron"), midi_notify_proc, NULL, &midi_client) != noErr ||
       MIDIInputPortCreate(midi_client, CFSTR("Oricutron entrée"), midi_read_proc, NULL, &midi_inport) != noErr)
    {
      midi_client = 0;
      return acia_init_none(acia);
    }
    MIDIOutputPortCreate(midi_client, CFSTR("Oricutron sortie"), &midi_outport);
    MIDIDestinationCreate(midi_client, CFSTR("Oricutron"), midi_read_proc, NULL, &midi_virtual);
    midi_connect_all();
  }

  midi_tail = midi_head;
  nom_len = nom_pos = 0;
  rx_sysex = SDL_FALSE;
  out_len = 0;
  out_need = 0;
  out_status = 0;
  acia->done = midi_done;
  acia->stat = midi_stat;
  acia->has_byte = midi_has_byte;
  acia->get_byte = midi_get_byte;
  acia->put_byte = midi_put_byte;

  acia->oric->aciabackend = ACIA_TYPE_MIDI;
  return SDL_TRUE;
}

#endif /* BACKEND_MIDI */
