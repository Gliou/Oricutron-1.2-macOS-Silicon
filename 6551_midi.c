/*
**  Oricutron
**  Copyright (C) 2009-2014 Peter Gordon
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

/* Branche une source si son nom correspond au filtre (vide = toutes). */
static void midi_connect_source(MIDIEndpointRef src)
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
      return;
  }
  MIDIPortConnectSource(midi_inport, src, NULL);
}

static void midi_connect_all(void)
{
  ItemCount n = MIDIGetNumberOfSources(), i;
  for(i = 0; i < n; i++)
    midi_connect_source(MIDIGetSource(i));
}

/* Un clavier branché après le démarrage est relié automatiquement. */
static void midi_notify_proc(const MIDINotification *msg, void *refcon)
{
  if(msg->messageID == kMIDIMsgObjectAdded)
  {
    const MIDIObjectAddRemoveNotification *add = (const MIDIObjectAddRemoveNotification *)msg;
    if(add->childType == kMIDIObjectType_Source)
      midi_connect_source((MIDIEndpointRef)add->child);
  }
}

static void midi_done(struct acia* acia)
{
  /* Le client CoreMIDI reste ouvert (un seul par processus) ; on vide
  ** seulement la file pour repartir proprement. */
  midi_tail = midi_head;
  acia_init_none(acia);
}

static Uint8 midi_stat(Uint8 stat)
{
  /* Porteuse et DSR toujours présents (bits actifs à 0) */
  return (stat & ~(ASTF_CARRIER|ASTF_DSR));
}

static SDL_bool midi_has_byte(Uint8* data)
{
  unsigned int tail = __atomic_load_n(&midi_tail, __ATOMIC_RELAXED);
  if(tail == __atomic_load_n(&midi_head, __ATOMIC_ACQUIRE))
    return SDL_FALSE;
  *data = midi_buf[tail];
  return SDL_TRUE;
}

static SDL_bool midi_get_byte(Uint8* data)
{
  unsigned int tail = __atomic_load_n(&midi_tail, __ATOMIC_RELAXED);
  if(tail == __atomic_load_n(&midi_head, __ATOMIC_ACQUIRE))
    return SDL_FALSE;
  *data = midi_buf[tail];
  __atomic_store_n(&midi_tail, (tail + 1) & (MIDI_BUF_SIZE-1), __ATOMIC_RELEASE);
  return SDL_TRUE;
}

static SDL_bool midi_put_byte(Uint8 data)
{
  /* Pas de sortie MIDI : l'octet est accepté et ignoré. */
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
    MIDIDestinationCreate(midi_client, CFSTR("Oricutron"), midi_read_proc, NULL, &midi_virtual);
    midi_connect_all();
  }

  midi_tail = midi_head;
  acia->done = midi_done;
  acia->stat = midi_stat;
  acia->has_byte = midi_has_byte;
  acia->get_byte = midi_get_byte;
  acia->put_byte = midi_put_byte;

  acia->oric->aciabackend = ACIA_TYPE_MIDI;
  return SDL_TRUE;
}

#endif /* BACKEND_MIDI */
