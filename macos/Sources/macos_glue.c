/*
**  macos_glue.c — pont entre les commandes macOS (menu natif, glisser-déposer,
**  « Ouvrir avec » du Finder) et les fonctions d'Oricutron.
**  Créé le 2026-11-04 by GliouCNR©70
**
**  Principe : on « présélectionne » le fichier, puis on appelle les fonctions
**  d'origine inserttape()/insertdisk(). Leur appel à filerequester() (Swift)
**  récupère ce fichier sans afficher de dialogue : toute la logique d'origine
**  (détection du type d'image, changement de machine…) est ainsi conservée.
**
**  Modifié le 2026-12-07 by GliouCNR©70 : une cassette ouverte par le Finder
**  (double-clic, « Ouvrir avec ») ou glissée sur la fenêtre est aussi lancée,
**  comme avec l'option -t : l'Oric est remis à zéro puis CLOAD"" est tapé.
**  Avant, la cassette était seulement mise dans le lecteur.
*/

#include <string.h>
#include <strings.h>

#include "system.h"
#include "6502.h"
#include "via.h"
#include "8912.h"
#include "gui.h"
#include "disk.h"
#include "monitor.h"
#include "6551.h"
#include "machine.h"
#include "snapshot.h"
#include "msgbox.h"
#include "keyboard.h"     /* clavier à l'écran en AZERTY - Modifié le 2026-12-04 by GliouCNR©70 */

extern SDL_bool refreshkeyboard;   /* gui.c */

extern SDL_bool microdiscrom_valid, jasminrom_valid;

void inserttape(struct machine *oric, struct osdmenuitem *mitem, int dummy);
void insertdisk(struct machine *oric, struct osdmenuitem *mitem, int drive);
void resetoric(struct machine *oric, struct osdmenuitem *mitem, int dummy);

/* Codes des commandes du menu natif (doivent correspondre à PlatformCocoa.swift) */
enum { MACOS_CMD_TAPE = 1, MACOS_CMD_DISK0 = 2, MACOS_CMD_DISK1 = 3,
       MACOS_CMD_RESET = 4, MACOS_CMD_CLOAD = 5,
       MACOS_CMD_MENU = 6 /* menu d'Oricutron (équivalent de F1) */,
       MACOS_CMD_MACHINE = 0x100 /* + numéro de machine (MACH_ATMOS…) */ };

void resetoric(struct machine *oric, struct osdmenuitem *mitem, int dummy);

static char preset_file[4096 + 512];

/* Appelée par filerequester() (Swift) : renvoie 1 et remplit path/fname si un fichier est présélectionné. */
int macos_take_preset(char *path, char *fname)
{
  char *slash;
  if (!preset_file[0]) return 0;

  slash = strrchr(preset_file, '/');
  if (slash)
  {
    size_t dirlen = (size_t)(slash - preset_file);
    if (dirlen > 4095) dirlen = 4095;
    memcpy(path, preset_file, dirlen);
    path[dirlen] = 0;
    strncpy(fname, slash + 1, 511);
  }
  else
  {
    strcpy(path, ".");
    strncpy(fname, preset_file, 511);
  }
  fname[511] = 0;
  preset_file[0] = 0;
  return 1;
}

/* Les disquettes ont besoin de la ROM du contrôleur (Microdisc ou Jasmin) :
   sans elle, l'insertion échoue silencieusement. On prévient clairement. */
static int disk_roms_ok(struct machine *oric)
{
  if (microdiscrom_valid || jasminrom_valid) return 1;
  msgbox(oric, MSGBOX_OK,
         "Impossible de lire les disquettes : la ROM du contrôleur de disque est absente.\n\n"
         "Copie microdis.rom (Microdisc, la plupart des .dsk) et/ou jasmin.rom dans le "
         "dossier roms (menu Fichier > Ouvrir le dossier de données), puis relance Oricutron.");
  return 0;
}

static const char *extension_of(const char *file)
{
  const char *dot = strrchr(file, '.');
  const char *slash = strrchr(file, '/');
  if (!dot || (slash && dot < slash)) return "";
  return dot + 1;
}

void macos_open_file(struct machine *oric, const char *file)
{
  const char *ext;
  if (!file || !file[0]) return;
  ext = extension_of(file);

  if (!strcasecmp(ext, "sna"))
  {
    load_snapshot(oric, (char *)file);
    return;
  }

  strncpy(preset_file, file, sizeof(preset_file) - 1);
  preset_file[sizeof(preset_file) - 1] = 0;

  if (!strcasecmp(ext, "dsk"))
  {
    if (disk_roms_ok(oric)) insertdisk(oric, NULL, 0);
  }
  else
  {
    inserttape(oric, NULL, 0);   /* .tap, .ort, .wav… (inserttape détecte aussi les disquettes) */
    /* une vraie cassette : on la lance, comme l'option -t */
    if (detect_image_type((char *)file) == IMG_TAPE)
    {
      resetoric(oric, NULL, 0);
      queuekeys("CLOAD\"\"\x0d");
    }
  }

  preset_file[0] = 0;
}

void macos_menu_command(struct machine *oric, int code)
{
  preset_file[0] = 0;
  switch (code)
  {
    case MACOS_CMD_TAPE:     inserttape(oric, NULL, 0); break;
    case MACOS_CMD_DISK0:    if (disk_roms_ok(oric)) insertdisk(oric, NULL, 0); break;
    case MACOS_CMD_DISK1:    if (disk_roms_ok(oric)) insertdisk(oric, NULL, 1); break;
    case MACOS_CMD_RESET:    resetoric(oric, NULL, 0); break;
    case MACOS_CMD_CLOAD:    queuekeys("CLOAD\"\"\x0d"); break;
    case MACOS_CMD_MENU:
      if (oric->emu_mode == EM_RUNNING)
        setemumode(oric, NULL, EM_MENU);
      break;
    default:
      if (code >= MACOS_CMD_MACHINE && code < MACOS_CMD_MACHINE + MACH_LAST)
      {
        /* 0xffff dans les 16 bits hauts = garder le lecteur de disquettes actuel */
        swapmach(oric, NULL, (int)(0xffff0000u | (unsigned)(code - MACOS_CMD_MACHINE)));
        setemumode(oric, NULL, EM_RUNNING);
      }
      break;
  }
}

/* oricutron.cfg placé à côté d'Oricutron.app (comportement d'origine d'Oricutron).
   Vide = celui du dossier de données (~/Library/Application Support/Oricutron). */
static char config_override[4096];

void macos_set_config_path(const char *path)
{
  if (!path) { config_override[0] = 0; return; }
  strncpy(config_override, path, sizeof(config_override) - 1);
  config_override[sizeof(config_override) - 1] = 0;
}

const char *macos_config_path(void) { return config_override; }

/* Appelée depuis Swift (Fichier > Ouvrir…) : poste le fichier comme un glisser-déposer. */
void macos_push_open_file(const char *path)
{
  SDL_Event ev;
  if (!path || !path[0]) return;
  memset(&ev, 0, sizeof(ev));
  ev.type = SDL_DROPFILE;
  ev.drop.file = SDL_strdup(path);   /* libéré par la boucle principale (SDL_free) */
  if (SDL_PushEvent(&ev) <= 0) SDL_free(ev.drop.file);
}

/* Appelée depuis Swift (actions du menu) : poste une commande dans la file d'événements SDL. */
void macos_push_command(int code)
{
  SDL_Event ev;
  memset(&ev, 0, sizeof(ev));
  ev.type = SDL_USEREVENT;
  ev.user.code = code;
  SDL_PushEvent(&ev);
}

/* ------------------------------------------------------------------------
**  Clavier « par position »
**
**  Le cœur d'Oricutron lit le *caractère* de la touche (keysym.sym), pensé pour
**  un clavier QWERTY anglais : sur un AZERTY/QWERTZ macOS, la ponctuation
**  (" : ; , . = - ' / etc.) arrive sur les mauvaises touches de l'Oric.
**
**  En mode position, on se base sur le *scancode* (emplacement physique de la
**  touche) : chaque touche du Mac actionne la touche située au même endroit sur
**  le clavier de l'Oric. Seules les touches de caractères sont converties ;
**  Entrée, flèches, Ctrl, Maj, Alt (FUNCT), Esc, F1… ne changent pas.
** ------------------------------------------------------------------------ */

/* Modes du menu Clavier (doivent correspondre à PlatformCocoa.swift).
   Mode AZERTY ajouté le 2026-12-04 by GliouCNR©70. */
enum { KBD_CHARACTER = 0, KBD_POSITION = 1, KBD_AZERTY = 2 };

static int keyboard_mode = KBD_POSITION;
static void azerty_release_all(struct machine *oric);
static struct machine *last_oric = NULL;

void macos_set_keyboard_mode(int mode)
{
  if (mode < KBD_CHARACTER || mode > KBD_AZERTY) mode = KBD_POSITION;
  if (last_oric) azerty_release_all(last_oric);   /* pas de touche bloquée en changeant de mode */
  keyboard_mode = mode;
  if (mode == KBD_AZERTY && !SDL_IsTextInputActive()) SDL_StartTextInput();
  kbd_set_azerty_layout(mode == KBD_AZERTY ? SDL_TRUE : SDL_FALSE);   /* clavier à l'écran */
  refreshkeyboard = SDL_TRUE;
}
int  macos_keyboard_mode(void) { return keyboard_mode; }

/* Anciennes fonctions (mode position oui/non), gardées pour compatibilité */
void macos_set_keyboard_positional(int on) { macos_set_keyboard_mode(on ? KBD_POSITION : KBD_CHARACTER); }
int  macos_keyboard_positional(void)       { return keyboard_mode == KBD_POSITION; }

/* Nom de touche attendu par la table de l'émulateur, qui dépend de l'option
   « keymap » (QWERTY par défaut). */
static SDL_Keycode to_table(struct machine *oric, SDL_Keycode k)
{
  if (oric->keymap == KMAP_AZERTY)
  {
    if      (k == 'q') k = 'a'; else if (k == 'a') k = 'q';
    else if (k == 'w') k = 'z'; else if (k == 'z') k = 'w';
  }
  else if (oric->keymap == KMAP_QWERTZ)
  {
    if      (k == 'y') k = 'z'; else if (k == 'z') k = 'y';
  }
  return k;
}

SDL_Keycode macos_map_key(struct machine *oric, SDL_Scancode sc, SDL_Keycode sym)
{
  SDL_Keycode k = 0;

  if (keyboard_mode != KBD_POSITION) return sym;

  if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
    k = 'a' + (sc - SDL_SCANCODE_A);
  else if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9)
    k = '1' + (sc - SDL_SCANCODE_1);
  else switch (sc)
  {
    case SDL_SCANCODE_0:            k = '0';  break;
    case SDL_SCANCODE_MINUS:        k = '-';  break;
    case SDL_SCANCODE_EQUALS:       k = '=';  break;
    case SDL_SCANCODE_LEFTBRACKET:  k = '[';  break;
    case SDL_SCANCODE_RIGHTBRACKET: k = ']';  break;
    case SDL_SCANCODE_BACKSLASH:
    case SDL_SCANCODE_NONUSHASH:
    case SDL_SCANCODE_NONUSBACKSLASH: k = '\\'; break;
    case SDL_SCANCODE_SEMICOLON:    k = ';';  break;
    case SDL_SCANCODE_APOSTROPHE:   k = '\''; break;
    case SDL_SCANCODE_COMMA:        k = ',';  break;
    case SDL_SCANCODE_PERIOD:       k = '.';  break;
    case SDL_SCANCODE_SLASH:        k = '/';  break;
    default:                        return sym;   /* touches spéciales : inchangées */
  }

  return to_table(oric, k);
}

/* ------------------------------------------------------------------------
**  Clavier « AZERTY » (ajouté le 2026-12-04 by GliouCNR©70)
**
**  L'Oric reçoit le caractère que l'on tape, tel qu'il est écrit sur le clavier
**  du Mac (disposition Français ou autre) : A donne A, Maj+& donne 1, ! donne !…
**  On se sert du texte fourni par macOS (événement SDL_TEXTINPUT, qui tient
**  compte de la disposition, de Maj et d'Alt), puis on appuie sur la touche de
**  l'Oric qui produit ce caractère, en appuyant ou relâchant SHIFT au besoin
**  (ex. « ! » = SHIFT + 1 sur l'Oric) et en relâchant FUNCT (Alt sert sur le Mac
**  à taper [ ] { } | \ ~). La touche de l'Oric reste enfoncée tant que la touche
**  du Mac l'est. Les accents donnent la lettre simple (é -> E). Entrée, Espace,
**  flèches, Ctrl, Esc, Effacement, F1… passent sans changement. Avec Ctrl ou
**  Cmd, une lettre est prise telle qu'elle est écrite (Ctrl+C = CTRL C).
** ------------------------------------------------------------------------ */

static SDL_Keycode azerty_held[SDL_NUM_SCANCODES];   /* touche Oric tenue par chaque touche du Mac */
static int azerty_lastdown = -1;                       /* dernière touche « caractère » enfoncée */
static SDL_Keycode azerty_tap = 0;                     /* caractère sans touche tenue (touche morte) */
static unsigned int azerty_tap_frame = 0;
static unsigned int azerty_press_frame[SDL_NUM_SCANCODES]; /* image où la touche Oric a été enfoncée */
static unsigned char azerty_late[SDL_NUM_SCANCODES];       /* relâchée trop tôt : à relâcher plus tard */

/* Comme pour le clavier virtuel : un appui trop bref (moins de 3 images) n'est
   pas vu par la ROM, qui ne lit le clavier qu'à intervalles réguliers. */
#define AZERTY_MIN_FRAMES 3

/* Touches qui produisent un caractère (leur texte arrive par SDL_TEXTINPUT). */
static int azerty_is_char_key(SDL_Scancode sc)
{
  if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_0) return 1;          /* lettres et chiffres */
  if (sc >= SDL_SCANCODE_MINUS && sc <= SDL_SCANCODE_SLASH) return 1;  /* - = [ ] \ # ; ' ` , . / */
  if (sc == SDL_SCANCODE_NONUSBACKSLASH) return 1;                     /* < > à gauche du W */
  return 0;
}

/* Caractère -> touche de l'Oric (nom QWERTY) et SHIFT voulu : 0 non, 1 oui,
   -1 = comme la touche Maj du Mac (lettres). Renvoie 0 si l'Oric n'a pas ce caractère. */
static SDL_Keycode azerty_char_to_oric(Uint32 c, int *shift)
{
  static const char plain[]   = "0123456789-=\\;',./[]";
  static const char shifted[] = ")!@#$%^&*(\0+|:\"<>?{}";   /* même rang que plain */
  int i;

  *shift = -1;
  if (c >= 'a' && c <= 'z') return c;
  if (c >= 'A' && c <= 'Z') return c - 'A' + 'a';
  switch (c)                                           /* lettres accentuées -> lettre simple */
  {
    case 0xE0: case 0xE2: case 0xE4: case 0xC0: case 0xC2: case 0xC4: return 'a';
    case 0xE9: case 0xE8: case 0xEA: case 0xEB: case 0xC9: case 0xC8: case 0xCA: case 0xCB: return 'e';
    case 0xEE: case 0xEF: case 0xCE: case 0xCF: return 'i';
    case 0xF4: case 0xF6: case 0xD4: case 0xD6: return 'o';
    case 0xF9: case 0xFB: case 0xFC: case 0xD9: case 0xDB: case 0xDC: return 'u';
    case 0xE7: case 0xC7: return 'c';
    case 0xA3: *shift = 1; return '-';                 /* £ = SHIFT + - sur l'Oric */
  }
  for (i = 0; plain[i]; i++)
  {
    if (c == (Uint32)(unsigned char)plain[i])   { *shift = 0; return plain[i]; }
    if (shifted[i] && c == (Uint32)(unsigned char)shifted[i]) { *shift = 1; return plain[i]; }
  }
  return 0;
}

/* Remet SHIFT et FUNCT de l'Oric comme les touches Maj / Alt du Mac. */
static void azerty_restore_mods(struct machine *oric)
{
  SDL_Keymod m = SDL_GetModState();
  ay_keypress(&oric->ay, SDLK_LSHIFT, (m & KMOD_LSHIFT) ? SDL_TRUE : SDL_FALSE);
  ay_keypress(&oric->ay, SDLK_RSHIFT, (m & KMOD_RSHIFT) ? SDL_TRUE : SDL_FALSE);
  ay_keypress(&oric->ay, SDLK_LALT,   (m & KMOD_LALT)   ? SDL_TRUE : SDL_FALSE);
  ay_keypress(&oric->ay, SDLK_RALT,   (m & KMOD_RALT)   ? SDL_TRUE : SDL_FALSE);
}

static void azerty_press(struct machine *oric, SDL_Keycode k, int shift)
{
  if (shift >= 0)
  {
    ay_keypress(&oric->ay, SDLK_LSHIFT, shift ? SDL_TRUE : SDL_FALSE);
    ay_keypress(&oric->ay, SDLK_RSHIFT, SDL_FALSE);
  }
  ay_keypress(&oric->ay, SDLK_LALT, SDL_FALSE);
  ay_keypress(&oric->ay, SDLK_RALT, SDL_FALSE);
  ay_keypress(&oric->ay, to_table(oric, k), SDL_TRUE);
}

static void azerty_release_all(struct machine *oric)
{
  int i, any = 0;
  for (i = 0; i < SDL_NUM_SCANCODES; i++)
  {
    azerty_late[i] = 0;
    if (azerty_held[i]) { ay_keypress(&oric->ay, to_table(oric, azerty_held[i]), SDL_FALSE); azerty_held[i] = 0; any = 1; }
  }
  if (azerty_tap) { ay_keypress(&oric->ay, to_table(oric, azerty_tap), SDL_FALSE); azerty_tap = 0; any = 1; }
  azerty_lastdown = -1;
  if (any) azerty_restore_mods(oric);
}

/* Appelée pour chaque événement clavier (main.c), avant le traitement normal.
   Peut modifier l'événement : keysym.sym = 0 veut dire « rien à transmettre ». */
void macos_key_event(struct machine *oric, SDL_Event *ev)
{
  last_oric = oric;

  if (keyboard_mode != KBD_AZERTY)
  {
    if ((ev->type == SDL_KEYDOWN || ev->type == SDL_KEYUP) && oric->emu_mode == EM_RUNNING)
      ev->key.keysym.sym = macos_map_key(oric, ev->key.keysym.scancode, ev->key.keysym.sym);
    return;
  }

  if (ev->type == SDL_KEYUP)
  {
    SDL_Scancode sc = ev->key.keysym.scancode;
    if (azerty_held[sc])
    {
      if ((oric->frames - azerty_press_frame[sc]) < AZERTY_MIN_FRAMES)
        azerty_late[sc] = 1;                              /* relâchée par macos_keyboard_frame() */
      else
      {
        ay_keypress(&oric->ay, to_table(oric, azerty_held[sc]), SDL_FALSE);
        azerty_held[sc] = 0;
        azerty_restore_mods(oric);
      }
      ev->key.keysym.sym = 0;
    }
    else if (oric->emu_mode == EM_RUNNING && azerty_is_char_key(sc)
             && !(SDL_GetModState() & (KMOD_CTRL | KMOD_GUI)))
      ev->key.keysym.sym = 0;
    if ((int)sc == azerty_lastdown) azerty_lastdown = -1;
    return;
  }

  if (oric->emu_mode != EM_RUNNING) return;

  if (ev->type == SDL_KEYDOWN)
  {
    SDL_Scancode sc = ev->key.keysym.scancode;
    switch (sc)
    {
      /* Touches de l'Oric qui ne sont pas des caractères : transmises telles
         quelles, mais tenues au moins 3 images (un appui très bref serait perdu). */
      case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RETURN: case SDL_SCANCODE_BACKSPACE:
      case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_UP: case SDL_SCANCODE_DOWN:
      case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT:
        if (!azerty_held[sc])
        {
          azerty_held[sc] = ev->key.keysym.sym;
          azerty_press_frame[sc] = oric->frames;
          azerty_late[sc] = 0;
          ay_keypress(&oric->ay, ev->key.keysym.sym, SDL_TRUE);
        }
        ev->key.keysym.sym = 0;
        return;
      default:
        break;
    }
    if (!azerty_is_char_key(sc)) return;                 /* Ctrl, Maj, Alt, F1… : inchangées */
    if (SDL_GetModState() & (KMOD_CTRL | KMOD_GUI))       /* Ctrl+lettre : la lettre écrite */
    {
      SDL_Keycode s = ev->key.keysym.sym;
      if (s >= 'a' && s <= 'z') ev->key.keysym.sym = to_table(oric, s);
      return;
    }
    if (!SDL_IsTextInputActive()) SDL_StartTextInput();
    ev->key.keysym.sym = 0;                               /* le caractère arrive par SDL_TEXTINPUT */
    azerty_lastdown = sc;
    return;
  }

  if (ev->type == SDL_TEXTINPUT)
  {
    const unsigned char *t = (const unsigned char *)ev->text.text;
    Uint32 c = t[0];
    SDL_Keycode k;
    int shift;

    if      ((c & 0xE0) == 0xC0 && t[1]) c = ((c & 0x1F) << 6) | (t[1] & 0x3F);   /* UTF-8 sur 2 octets */
    else if (c >= 0x80) return;                                                     /* autres : ignorés */

    k = azerty_char_to_oric(c, &shift);
    if (!k) return;

    if (azerty_lastdown >= 0)
    {
      if (azerty_held[azerty_lastdown] == k) return;      /* répétition automatique */
      if (azerty_held[azerty_lastdown])
        ay_keypress(&oric->ay, to_table(oric, azerty_held[azerty_lastdown]), SDL_FALSE);
      azerty_held[azerty_lastdown] = k;
      azerty_press_frame[azerty_lastdown] = oric->frames;
      azerty_late[azerty_lastdown] = 0;
      azerty_press(oric, k, shift);
    }
    else
    {
      /* Texte arrivé après le relâchement (touche morte : ^ puis espace) :
         appui bref, relâché quelques images plus tard par macos_keyboard_frame(). */
      if (azerty_tap) ay_keypress(&oric->ay, to_table(oric, azerty_tap), SDL_FALSE);
      azerty_tap = k;
      azerty_tap_frame = oric->frames;
      azerty_press(oric, k, shift);
    }
  }
}

/* Appelée à chaque image (main.c) : relâche les appuis brefs des touches mortes. */
void macos_keyboard_frame(struct machine *oric)
{
  int i, released = 0;
  for (i = 0; i < SDL_NUM_SCANCODES; i++)
    if (azerty_late[i] && (oric->frames - azerty_press_frame[i]) >= AZERTY_MIN_FRAMES)
    {
      if (azerty_held[i]) ay_keypress(&oric->ay, to_table(oric, azerty_held[i]), SDL_FALSE);
      azerty_held[i] = 0;
      azerty_late[i] = 0;
      released = 1;
    }
  if (released) azerty_restore_mods(oric);

  if (azerty_tap && (oric->frames - azerty_tap_frame) >= 3)
  {
    ay_keypress(&oric->ay, to_table(oric, azerty_tap), SDL_FALSE);
    azerty_tap = 0;
    azerty_restore_mods(oric);
  }
}
