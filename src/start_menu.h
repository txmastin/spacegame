#ifndef START_MENU_H
#define START_MENU_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"
#include "appearance.h"

/* The first thing you see: your characters' saves, a new character, or quit.
   A new character starts with naming them; a random name is filled in, so a
   controller can just accept it (X rolls another). Then you pick how they
   look from five people made up at random (X makes five more). */

typedef enum {
    START_NOTHING,
    START_CONTINUE,    // load the slot from start_menu_slot()
    START_NEW,         // a new game in start_menu_slot(), named start_menu_name()
    START_VERSUS,      // two players, split screen, ship against ship
    START_HOST,        // load start_menu_slot() and open it to guests on start_menu_host_port()
    START_JOIN,        // join start_menu_join_address() with start_menu_join_code() (its password), bringing start_menu_slot()
    START_QUIT
} StartChoice;

void        start_menu_open(void);
void        start_menu_handle_event(const SDL_Event* e);   // typing, delete, reroll
StartChoice start_menu_update(const InputState* input);
void        start_menu_draw(SDL_Renderer* r, TTF_Font* font);

int         start_menu_slot(void);
const char* start_menu_name(void);
Appearance  start_menu_look(void);
int         start_menu_host_port(void);
const char* start_menu_host_password(void);   // "" for none: anyone may join
const char* start_menu_join_address(void);   // host, host:port, or [v6]:port
const char* start_menu_join_code(void);

#endif // START_MENU_H
