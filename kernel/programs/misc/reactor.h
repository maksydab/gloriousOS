#ifndef LEMION_INDUSTRIES_REACTOR_H
#define LEMION_INDUSTRIES_REACTOR_H
#include "../../../kernel/programs.h"

bool reactor_init(ProgramArgs);
void reactor_update();
void reactor_input(KeyEvent ch);

#endif