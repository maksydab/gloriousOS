
#ifndef GLORIOUS_DIRECTOR_H
#define GLORIOUS_DIRECTOR_H
#include "../../../kernel/programs.h"

bool director_init(ProgramArgs);
void director_update();
void director_input(KeyEvent ch);

#endif
