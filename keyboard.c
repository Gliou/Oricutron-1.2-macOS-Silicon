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
 **  visual keyboard source
 */

#ifdef _MSC_VER
#include <stdlib.h>
#endif

#include <string.h>

#include "system.h"
#include "6502.h"
#include "via.h"
#include "8912.h"
#include "gui.h"
#include "disk.h"
#include "monitor.h"
#include "6551.h"
#include "machine.h"
#include "filereq.h"
#include "render_sw.h"
#include "render_sw8.h"
#include "render_gl.h"
#include "render_null.h"
#include "ula.h"
#include "tape.h"
#include "joystick.h"
#include "msgbox.h"
#include "keyboard.h"


static struct kbdkey kbd_atmos[65], kbd_oric1[65], kbd_pravetz[65];

SDL_Surface* CreateSurface(int width, int height)
{
  uint32_t rmask, gmask, bmask, amask;
  SDL_Surface* surface;

  /* SDL interprets each pixel as a 32-bit number, so our masks must depend
   on the endianness (byte order) of the machine */
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
  rmask = 0xff000000;
  gmask = 0x00ff0000;
  bmask = 0x0000ff00;
  amask = 0x000000ff;
#else
  rmask = 0x000000ff;
  gmask = 0x0000ff00;
  bmask = 0x00ff0000;
  amask = 0xff000000;
#endif

  surface = SDL_CreateRGBSurface(0, width, height, 32, rmask, gmask, bmask, amask);
  if(surface == NULL)
  {
    error_printf("CreateRGBSurface failed: %s", SDL_GetError());
    exit(EXIT_FAILURE);
  }

  return surface;
}

#define KEYSIM_FLAG ((SDL_COMPAT_KEY)0x8000)
#define KEYSIM_MASK ((SDL_COMPAT_KEY)0x7FFF)

static SDL_COMPAT_KEY keyMap[] =
{
  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\\',
  SDLK_ESCAPE, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', SDLK_BACKSPACE,
  SDLK_LCTRL, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', SDLK_RETURN,
  SDLK_LSHIFT, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', SDLK_RSHIFT,
  // FUNCT : SDLK_LALT = position FUNCT de la matrice Oric et modificateur « Funct »
  // (SDLK_RALT tombait sur une position sans touche). Modifié le 2026-11-22 by GliouCNR©70
  SDLK_LEFT, SDLK_DOWN, ' ', SDLK_UP, SDLK_RIGHT, SDLK_LALT, ' ', ' ', ' ', ' ', ' ', ' '
};

static SDL_COMPAT_KEY keyMapPravetz[] =
{
  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', KEYSIM_FLAG|';', '-', ';',
  SDLK_ESCAPE, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', KEYSIM_FLAG|'2', '\\', SDLK_BACKSPACE,
  SDLK_LCTRL, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '[', ']', SDLK_RETURN,
  SDLK_LSHIFT, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', SDLK_RSHIFT,
  SDLK_LEFT, SDLK_DOWN, ' ', SDLK_UP, SDLK_RIGHT, SDLK_RALT, KEYSIM_FLAG|'6', ' ', ' ', ' ', ' ', ' '
};

static SDL_COMPAT_KEY keyMapShiftedPravetz[] =
{
  '1', '\'', '3', '4', '5', '7', KEYSIM_FLAG|'\'', '9', '0', '-', '8', KEYSIM_FLAG|'=', '=',
  SDLK_ESCAPE, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '~', '\\', SDLK_BACKSPACE,
  SDLK_LCTRL, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '[', ']', SDLK_RETURN,
  SDLK_LSHIFT, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', SDLK_RSHIFT,
  SDLK_LEFT, SDLK_DOWN, ' ', SDLK_UP, SDLK_RIGHT, SDLK_RALT, '`', ' ', ' ', ' ', ' ', ' '
};

enum
{
  MOD_CTRL = 0,
  MOD_LSHIFT,
  MOD_RSHIFT,
  MOD_FUNCT,
  MODKEY_MAX
};

/* Clavier à l'écran disposé en AZERTY (version macOS, mode Clavier « AZERTY »).
   Ajouté le 2026-12-04 by GliouCNR©70.
   Images affichées : gfx_atmoskbd_azerty.bmp (Atmos) et gfx_oric1kbd_azerty.bmp
   (Oric-1, Oric-1 16K), fabriquées par macos/clavier_azerty.swift.
   - Lettres : A<->Q, Z<->W, et M à la place de « ; » : l'emplacement envoie
     la lettre qu'il montre (tableau azerty_letters).
   - Chiffres et ponctuation : chaque touche montre en bas le caractère sans Maj
     et en haut le caractère avec Maj, comme sur un Mac AZERTY. Un clic envoie
     celui du bas, ou celui du haut si SHIFT est enfoncé ; SHIFT est ajouté ou
     retiré si l'Oric en a besoin (ex. « & » = SHIFT + 7). Les caractères que
     l'Oric n'a pas (§ ° _ ` ¨) ne tapent rien ; é è ç à ù donnent la lettre simple. */
static const int azerty_letters[][2] = { {14, 28}, {28, 14}, {15, 41}, {41, 15}, {37, 47} };
#define AZERTY_LETTERS_N ((int)(sizeof(azerty_letters) / sizeof(azerty_letters[0])))

/* { touche, sans Maj : touche Oric + SHIFT voulu, avec Maj : touche Oric + SHIFT voulu }
   SHIFT : 0 = relâché, 1 = enfoncé, -1 = laissé tel quel ; touche Oric 0 = rien. */
struct azerty_vkey { int key; SDL_COMPAT_KEY plain; int plainshift; SDL_COMPAT_KEY shifted; int shiftedshift; };
static const struct azerty_vkey azerty_vkeys[] =
{
  {  0, '7', 1,  '1', 0 },    /* &  1 */
  {  1, 'e', 0,  '2', 0 },    /* é  2 */
  {  2, '\'', 1, '3', 0 },   /* "  3 */
  {  3, '\'', 0, '4', 0 },   /* '  4 */
  {  4, '9', 1,  '5', 0 },    /* (  5 */
  {  5, 0,   0,  '6', 0 },    /* §  6 */
  {  6, 'e', 0,  '7', 0 },    /* è  7 */
  {  7, '1', 1,  '8', 0 },    /* !  8 */
  {  8, 'c', 0,  '9', 0 },    /* ç  9 */
  {  9, 'a', 0,  '0', 0 },    /* à  0 */
  { 10, '0', 1,  0,   0 },    /* )  ° */
  { 11, '-', 0,  0,   0 },    /* -  _ */
  { 12, 0,   0,  '-', 1 },    /* `  £ */
  { 24, '6', 1,  0,   0 },    /* ^  ¨ */
  { 25, '4', 1,  '8', 1 },    /* $  * */
  { 38, 'u', 0,  '5', 1 },    /* ù  % */
  { 47, ',', 0,  '/', 1 },    /* ,  ? */
  { 48, ';', 0,  '.', 0 },    /* ;  . */
  { 49, ';', 1,  '/', 0 },    /* :  / */
  { 50, '=', 0,  '=', 1 },    /* =  + */
};
#define AZERTY_VKEYS_N ((int)(sizeof(azerty_vkeys) / sizeof(azerty_vkeys[0])))

static SDL_bool kbd_azerty = SDL_FALSE;
static SDL_bool azerty_vk_active = SDL_FALSE; /* le clic en cours est géré par azerty_vkeys */
static SDL_COMPAT_KEY azerty_vk_down = 0;      /* touche Oric enfoncée par ce clic (0 = aucune) */
static SDL_bool azerty_vk_forced = SDL_FALSE;  /* SHIFT a été forcé pour ce clic */

void kbd_set_azerty_layout(SDL_bool on)
{
  int i;
  kbd_azerty = on ? SDL_TRUE : SDL_FALSE;
  for(i=0; i<AZERTY_LETTERS_N; i++)
  {
    int where = azerty_letters[i][0], which = azerty_letters[i][1];
    kbd_atmos[where].keysim = keyMap[kbd_azerty ? which : where];
    kbd_oric1[where].keysim = keyMap[kbd_azerty ? which : where];   // Oric-1 et Oric-1 16K
  }
}

SDL_bool kbd_azerty_layout_on(void)
{
  return kbd_azerty;
}

static SDL_bool modKeyPressed_shift(int left);

/* Clic sur une touche de caractère du clavier AZERTY : envoie le caractère montré.
   Renvoie SDL_FALSE si cette touche n'est pas concernée (traitement normal). */
static SDL_bool azerty_virtual_press(struct machine *oric, int num, SDL_bool shifted)
{
  int i;
  if(!kbd_azerty) return SDL_FALSE;
  for(i=0; i<AZERTY_VKEYS_N; i++)
  {
    if(azerty_vkeys[i].key != num) continue;
    azerty_vk_active = SDL_TRUE;
    azerty_vk_down   = shifted ? azerty_vkeys[i].shifted : azerty_vkeys[i].plain;
    azerty_vk_forced = SDL_FALSE;
    if(!azerty_vk_down) return SDL_TRUE;                /* caractère absent de l'Oric */
    if((shifted ? azerty_vkeys[i].shiftedshift : azerty_vkeys[i].plainshift) >= 0)
    {
      SDL_bool want = (shifted ? azerty_vkeys[i].shiftedshift : azerty_vkeys[i].plainshift) ? SDL_TRUE : SDL_FALSE;
      ay_keypress(&oric->ay, SDLK_LSHIFT, want);
      ay_keypress(&oric->ay, SDLK_RSHIFT, SDL_FALSE);
      azerty_vk_forced = SDL_TRUE;
    }
    ay_keypress(&oric->ay, azerty_vk_down, SDL_TRUE);
    return SDL_TRUE;
  }
  return SDL_FALSE;
}

/* Relâche la touche d'un clic AZERTY et remet SHIFT comme les touches SHIFT affichées. */
static SDL_bool azerty_virtual_release(struct machine *oric)
{
  if(!azerty_vk_active) return SDL_FALSE;
  if(azerty_vk_down) ay_keypress(&oric->ay, azerty_vk_down, SDL_FALSE);
  if(azerty_vk_forced)
  {
    ay_keypress(&oric->ay, SDLK_LSHIFT, modKeyPressed_shift(1));
    ay_keypress(&oric->ay, SDLK_RSHIFT, modKeyPressed_shift(0));
  }
  azerty_vk_active = SDL_FALSE;
  azerty_vk_down = 0;
  azerty_vk_forced = SDL_FALSE;
  return SDL_TRUE;
}

static SDL_COMPAT_KEY modKeys[MODKEY_MAX] = { SDLK_LCTRL, SDLK_LSHIFT, SDLK_RSHIFT, SDLK_LALT };
static char* modKeyNames[MODKEY_MAX] = { "Ctrl", "Left shift", "Right shift", "Funct" };
static const int modKeyMax = MODKEY_MAX;
static SDL_bool modKeyPressed[MODKEY_MAX];
static SDL_bool modKeyFakePressed[MODKEY_MAX];

/* État des touches SHIFT du clavier affiché (pour le clavier AZERTY) */
static SDL_bool modKeyPressed_shift(int left)
{
  return modKeyPressed[left ? MOD_LSHIFT : MOD_RSHIFT];
}

int kbd_init(struct machine *oric)
{
  int i, j;

  memset(&modKeyPressed[0], 0, sizeof(modKeyPressed));
  memset(&modKeyFakePressed[0], 0, sizeof(modKeyFakePressed));

  oric->keyboard_mapping.nb_map = 0;

  for(i=0; i<62; i++)
  {
    kbd_atmos[i].w = 43;
    kbd_atmos[i].h = 43;
    kbd_atmos[i].highlight = 0;
    kbd_atmos[i].highlightfade = 0;
    kbd_atmos[i].is_mod_key = 0;
    kbd_atmos[i].keysim = keyMap[i];

    kbd_oric1[i].w = 43;
    kbd_oric1[i].h = 43;
    kbd_oric1[i].highlight = 0;
    kbd_oric1[i].highlightfade = 0;
    kbd_oric1[i].is_mod_key = 0;
    kbd_oric1[i].keysim = keyMap[i];

    kbd_pravetz[i].w = 41;
    kbd_pravetz[i].h = 41;
    kbd_pravetz[i].highlight = 0;
    kbd_pravetz[i].highlightfade = 0;
    kbd_pravetz[i].is_mod_key = 0;
    kbd_pravetz[i].keysim = keyMapPravetz[i];
    kbd_pravetz[i].keysimshifted = keyMapShiftedPravetz[i];


    // mod keys
    for(j = 0; j < modKeyMax; j++)
    {
      if(kbd_atmos[i].keysim == modKeys[j])
      {
        kbd_atmos[i].is_mod_key = 1;
        kbd_oric1[i].is_mod_key = 1;
        kbd_pravetz[i].is_mod_key = 1;
      }
    }
  }



  for(i=0; i<13; i++)
  {
    kbd_atmos[i].x = i*43+47;
    kbd_atmos[i].y = 10;

    kbd_oric1[i].x = i*43+40;
    kbd_oric1[i].y = 15;

    kbd_pravetz[i].x = i*42+47;
    kbd_pravetz[i].y = 10;
  }
  for(i=13; i<27; i++)
  {
    kbd_atmos[i].x = (i-13)*43+23;
    kbd_atmos[i].y = 53;

    kbd_oric1[i].x = (i-13)*43+16;
    kbd_oric1[i].y = 58;

    kbd_pravetz[i].x = (i-13)*42+25;
    kbd_pravetz[i].y = 51;
  }
  for(i=27; i<40; i++)
  {
    kbd_atmos[i].x = (i-27)*43+38;
    kbd_atmos[i].y = 96;

    kbd_oric1[i].x = (i-27)*43+27;
    kbd_oric1[i].y = 101;

    kbd_pravetz[i].x = (i-27)*43+40;
    kbd_pravetz[i].y = 93;
  }
  kbd_atmos[39].w = 65;
  kbd_oric1[39].w = 87;

  kbd_atmos[40].x = 38;
  kbd_atmos[40].y = 139;
  kbd_atmos[40].w = 65;

  for(i=41; i<52; i++)
  {
    kbd_atmos[i].x = (i-41)*43+103;
    kbd_atmos[i].y = 139;
  }
  kbd_atmos[51].w = 65;

  kbd_atmos[52].x = 60;
  kbd_atmos[52].y = 182;
  kbd_atmos[53].x = 103;
  kbd_atmos[53].y = 182;
  kbd_atmos[54].x = 146;
  kbd_atmos[54].y = 182;
  kbd_atmos[54].w = 344;
  kbd_atmos[55].x = 490;
  kbd_atmos[55].y = 182;
  kbd_atmos[56].x = 533;
  kbd_atmos[56].y = 182;
  kbd_atmos[57].x = 576;
  kbd_atmos[57].y = 182;
  kbd_atmos[58].x = -1;

  for(i=40; i<52; i++)
  {
    kbd_oric1[i].x = (i-40)*43+49;
    kbd_oric1[i].y = 144;
  }

  kbd_oric1[52].x = 135;
  kbd_oric1[52].y = 187;
  kbd_oric1[53].x = 178;
  kbd_oric1[53].y = 187;
  kbd_oric1[54].x = 221;
  kbd_oric1[54].y = 187;
  kbd_oric1[54].w = 215;
  kbd_oric1[55].x = 436;
  kbd_oric1[55].y = 187;
  kbd_oric1[56].x = 479;
  kbd_oric1[56].y = 187;
  kbd_oric1[57].x = -1;

  for(i=41; i<52; i++)
  {
    kbd_pravetz[i].x = (i-41)*43+103;
    kbd_pravetz[i].y = 137;
  }
  // backspace
  kbd_pravetz[26].x = 38;
  kbd_pravetz[26].y = 180;
  // enter
  kbd_pravetz[39].w = 65;
  kbd_pravetz[40].x = 38;
  kbd_pravetz[40].y = 137;
  kbd_pravetz[40].w = 65;
  kbd_pravetz[51].w = 65;

  kbd_pravetz[52].x = 82;
  kbd_pravetz[52].y = 180;
  kbd_pravetz[53].x = 125;
  kbd_pravetz[53].y = 180;
  kbd_pravetz[54].x = 168;
  kbd_pravetz[54].y = 180;
  kbd_pravetz[54].w = 215+88;
  kbd_pravetz[55].x = 436+40;
  kbd_pravetz[55].y = 180;
  kbd_pravetz[56].x = 479+40;
  kbd_pravetz[56].y = 180;
  kbd_pravetz[58].x = (13)*42+25;
  kbd_pravetz[58].y = 51;
  kbd_pravetz[59].x = 479+40 +42;
  kbd_pravetz[59].y = 180;
  kbd_pravetz[60].x = -1;

  return 1;
}

static SDL_bool defining_key_map = SDL_FALSE;
static struct kbdkey * current_key = NULL;
static SDL_bool release_keys = SDL_FALSE;

// A quick click/tap can press and release a virtual key within the same
// emulated frame, before the Oric ROM scans the keyboard matrix: the key is
// then never seen. Keep each clicked key down for a minimum number of frames.
// Modifié le 2026-11-09 by GliouCNR©70
#define MIN_KEY_HOLD_FRAMES 3
static int key_press_frame = 0;
static struct kbdkey * pending_release_key = NULL;
static SDL_bool pending_release_shifted = SDL_FALSE;

static void do_release_sticky_keys(struct machine *oric)
{
  int i, x = 0;
  char tmp[64];

  if(!release_keys)
    return;

  for(i=0; i<modKeyMax; i++)
  {
    if(modKeyPressed[i])
    {
      modKeyPressed[i] = SDL_FALSE;
      ay_keypress(&oric->ay, modKeys[i], SDL_FALSE);
      snprintf(tmp, sizeof(tmp), "%s released.", modKeyNames[i]);
      do_popup(oric, tmp);
      x++;
    }
    else if(modKeyFakePressed[i])
    {
      modKeyFakePressed[i] = SDL_FALSE;
      ay_keypress(&oric->ay, modKeys[i], SDL_FALSE);
    }
  }

  if(x > 1)
    do_popup(oric, "All keys released");

  release_keys = SDL_FALSE;
}

static void release_virtual_key(struct machine *oric, struct kbdkey *key, SDL_bool shifted)
{
  if(azerty_virtual_release(oric)) return;   // clavier AZERTY - Modifié le 2026-12-04 by GliouCNR©70
  switch(oric->type)
  {
    case MACH_PRAVETZ:
      ay_keypress(&oric->ay, KEYSIM_MASK & (shifted ? key->keysimshifted : key->keysim), SDL_FALSE);
      break;
    default:
      ay_keypress(&oric->ay, key->keysim, SDL_FALSE);
      break;
  }
}

static void flush_pending_release(struct machine *oric)
{
  if(pending_release_key == NULL)
    return;
  release_virtual_key(oric, pending_release_key, pending_release_shifted);
  pending_release_key = NULL;
  do_release_sticky_keys(oric);
}

// Called once per emulated frame: releases a clicked key once it has been
// held long enough for the Oric to see it.
void keyboard_frame(struct machine *oric)
{
  if(pending_release_key != NULL &&
     (oric->frames - key_press_frame) >= MIN_KEY_HOLD_FRAMES)
    flush_pending_release(oric);
}


// This is the event handler for when you are in the menus
SDL_bool keyboard_event(SDL_Event *ev, struct machine *oric, SDL_bool *needrender)
{
  SDL_bool done = SDL_FALSE;
  SDL_bool lshifted = modKeyPressed[MOD_LSHIFT];
  SDL_bool rshifted = modKeyPressed[MOD_RSHIFT];

  int i, x, y, current_key_num = -1;
  static char tmp[64];
  struct kbdkey * kbd;

  // Sticky modifiers are released together with the key they modified
  if(current_key == NULL && pending_release_key == NULL)
    do_release_sticky_keys(oric);

  x = -1;
  y = -1;
  switch(ev->type)
  {
    case SDL_MOUSEBUTTONDOWN:
      // a previous quick click may still be held: release it first
      if(pending_release_key != NULL)
      {
        flush_pending_release(oric);
        lshifted = modKeyPressed[MOD_LSHIFT];
        rshifted = modKeyPressed[MOD_RSHIFT];
      }

      x = ev->button.x;
      y = ev->button.y - 480;

      switch(oric->type)
      {
        case MACH_PRAVETZ:
          kbd = kbd_pravetz;
          break;
        case MACH_ORIC1:
        case MACH_ORIC1_16K:
          kbd = kbd_oric1;
          break;
        default:
          kbd = kbd_atmos;
          break;
      }

      // find the visual key under the mouse pointer
      current_key = NULL;
      for(i=0; i<62; i++)
      {
        if((x > kbd[i].x) && (x < kbd[i].x + kbd[i].w) &&
            (y > kbd[i].y) && (y < kbd[i].y + kbd[i].h))
        {
          current_key = &(kbd[i]);
          current_key_num = i;
          //if (ev->type == SDL_MOUSEBUTTONDOWN)
          //   printf("Key %d pressed : keysim %d (%c)\n",
          //          i, current_key->keysim, (char)(current_key->keysim));
          break;
        }
      }

      if(current_key != NULL)
      {
        // check which button was pressed
        if(ev->button.button == SDL_BUTTON_LEFT)
        {
          if(oric->define_mapping)
          {
            do_popup(oric, "Press the key you want to use.");
            defining_key_map = SDL_TRUE;
          }
          else
          {
            // manage mod keys
            if(current_key->is_mod_key && oric->sticky_mod_keys)
            {
              for(i=0; i<modKeyMax; i++)
              {
                if(current_key->keysim == modKeys[i])
                  break;
              }

              if(i < modKeyMax)
              {
                if(modKeyPressed[i])
                {
                  modKeyPressed[i] = SDL_FALSE;
                  snprintf(tmp, sizeof(tmp), "%s released.", modKeyNames[i]);
                }
                else
                {
                  modKeyPressed[i] = SDL_TRUE;
                  snprintf(tmp, sizeof(tmp), "%s pressed.", modKeyNames[i]);
                }
                do_popup(oric, tmp);
                ay_keypress(&oric->ay, current_key->keysim, modKeyPressed[i]);
                current_key = NULL;
                return done;
              }
            }

            // send the key to the Oric
            switch(oric->type)
            {
              case MACH_PRAVETZ:
                if(lshifted)
                {
                  if(current_key_num == 24)
                    queuekeys("\x60");
                  if(KEYSIM_FLAG & current_key->keysimshifted)
                    ay_keypress(&oric->ay, modKeys[MOD_LSHIFT], SDL_FALSE);
                  ay_keypress(&oric->ay, KEYSIM_MASK & current_key->keysimshifted, SDL_TRUE);
                }
                else if(rshifted)
                {
                  if(current_key_num == 24)
                    queuekeys("\x60");
                  if(KEYSIM_FLAG & current_key->keysimshifted)
                    ay_keypress(&oric->ay, modKeys[MOD_RSHIFT], SDL_FALSE);
                  ay_keypress(&oric->ay, KEYSIM_MASK & current_key->keysimshifted, SDL_TRUE);
                }
                else
                {
                  if(current_key_num == 59)
                  {
                    queuekeys("\x14");
                  }
                  else if(KEYSIM_FLAG & current_key->keysim)
                  {
                    ay_keypress(&oric->ay, modKeys[MOD_LSHIFT], SDL_TRUE);
                    ay_keypress(&oric->ay, KEYSIM_MASK & current_key->keysim, SDL_TRUE);
                    modKeyFakePressed[MOD_LSHIFT] = SDL_TRUE;
                  }
                  else
                  {
                    ay_keypress(&oric->ay, KEYSIM_MASK & current_key->keysim, SDL_TRUE);
                  }
                }
                break;
              case MACH_ORIC1:
              case MACH_ORIC1_16K:
              case MACH_ATMOS:
              default:
                // clavier AZERTY : la touche envoie le caractère qu'elle montre
                // Modifié le 2026-12-04 by GliouCNR©70
                if(((kbd == kbd_atmos) || (kbd == kbd_oric1)) && azerty_virtual_press(oric, current_key_num, lshifted || rshifted))
                  break;
                ay_keypress(&oric->ay, current_key->keysim, SDL_TRUE);
                break;
            }

            // start releasing mod keys if need be
            release_keys = SDL_TRUE;
            key_press_frame = oric->frames;
          }
        }
      }
      break;

    case SDL_MOUSEBUTTONUP:
      if((current_key == NULL) || (defining_key_map))
        break;

      // release the key on the Oric, or later if it was clicked too briefly
      if((oric->frames - key_press_frame) < MIN_KEY_HOLD_FRAMES)
      {
        pending_release_key = current_key;
        pending_release_shifted = (lshifted || rshifted);
      }
      else
      {
        release_virtual_key(oric, current_key, lshifted || rshifted);
        do_release_sticky_keys(oric);
      }

      current_key = NULL;
      break;

    case SDL_KEYUP:
      if(defining_key_map)
      {
        SDL_KeyboardEvent *kbd_evt = (SDL_KeyboardEvent *) ev;
        add_to_keyboard_mapping(&(oric->keyboard_mapping), kbd_evt->keysym.sym, current_key->keysim);
        do_popup(oric, "Key mapping done.");
        defining_key_map = SDL_FALSE;
        current_key = NULL;
      }
      break;

  }
  return done;
}

void release_sticky_keys(void)
{
  release_keys = SDL_TRUE;
}

void add_to_keyboard_mapping(struct keyboard_mapping *map, SDL_COMPAT_KEY host_key, SDL_COMPAT_KEY oric_key)
{
  // search for a matching host key
  int index = 0;
  while(index < map->nb_map)
  {
    if(map->host_keys[index] == host_key)
    {
      // found one: update it
      map->oric_keys[index] = oric_key;
      return;
    }
    else
    {
      // move through the list
      index++;
    }
  }
  // add a new mapping
  map->host_keys[map->nb_map] = host_key;
  map->oric_keys[map->nb_map] = oric_key;
  map->nb_map++;
}

void reset_keyboard_mapping(struct keyboard_mapping *map)
{
  map->nb_map = 0;
}

SDL_bool save_keyboard_mapping(struct machine *oric, char* filename)
{
  SDL_bool ok = SDL_TRUE;
  FILE *f = NULL;

  f = fopen(filename, "wt");
  if(!f)
  {
    msgbox(oric, MSGBOX_OK, "Unable to create keyboard mapping file (1)");
    return SDL_FALSE;
  }

  if(fputs("# SDL_key_symbol_for_host : SDL_key_symbol_for_oric\n", f) < 0)
  {
    msgbox(oric, MSGBOX_OK, "Unable to write to keyboard mapping file (2)");
    ok = SDL_FALSE;
  }
  if(ok == SDL_TRUE && fputs("# see http://www.libsdl.org/release/SDL-1.2.15/docs/html/sdlkey.html \n", f)  < 0)
  {
    msgbox(oric, MSGBOX_OK, "Unable to write to keyboard mapping file (2)");
    ok = SDL_FALSE;
  }

  // if we have any definition to save
  if(ok == SDL_TRUE && oric->keyboard_mapping.nb_map != 0)
  {
    int i;
    // loop through them
    for(i=0; i < oric->keyboard_mapping.nb_map && ok == SDL_TRUE; i++)
    {
      // print them in the file
      if(fprintf(f, "%d : %d\n", oric->keyboard_mapping.host_keys[i], oric->keyboard_mapping.oric_keys[i]) < 0)
      {
        msgbox(oric, MSGBOX_OK, "Unable to write to keyboard mapping file (3)");
        ok = SDL_FALSE;
      }
    }
  }

  if(fclose(f) == EOF)
  {
    msgbox(oric, MSGBOX_OK, "Unable to close keyboard mapping file (4)");
    ok = SDL_FALSE;
  }

  return ok;
}

SDL_bool load_keyboard_mapping(struct machine *oric, char* filename)
{
  SDL_bool ok = SDL_TRUE;
  FILE *f = NULL;
  char buf[4096];
  int host_key, oric_key;

  f = fopen(filename, "rt");
  if(!f)
  {
    msgbox(oric, MSGBOX_OK, "Unable to read keyboard mapping file (1)");
    return SDL_FALSE;
  }

  // first reset the mapping
  reset_keyboard_mapping(&(oric->keyboard_mapping));

  // while we are not finished reading the file
  while(!feof(f) && !ferror(f))
  {
    // if we can read something
    if(fgets(buf, 4096, f)>0)
    {
      // if it's not a comment
      if(buf[0] != '#')
      {
        // if we can read a definition
        if(sscanf(buf, "%d : %d", &host_key, &oric_key)==2)
        {
          // add it to the keyboard mapping
          add_to_keyboard_mapping(&(oric->keyboard_mapping), host_key, oric_key);
        }
      }
    }
  }

  if(ferror(f))
  {
    msgbox(oric, MSGBOX_OK, "Problem while reading from keyboard mapping file (2)");
    ok = SDL_FALSE;
  }

  if(ok == SDL_TRUE && sprintf(buf, "Read %d key mappings", oric->keyboard_mapping.nb_map) > 0)
    do_popup(oric, buf);

  if(fclose(f) == EOF)
  {
    msgbox(oric, MSGBOX_OK, "Unable to close keyboard mapping file (3)");
    ok = SDL_FALSE;
  }

  return ok;
}


#ifdef __ANDROID__
extern struct osdmenuitem keopitems[];
void togglekeyboard(struct machine *oric, struct osdmenuitem *mitem, int dummy);
void android_togglekeyboard(struct machine* oric)
{
  togglekeyboard(oric, &keopitems[0], 0);
}
#endif
