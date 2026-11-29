
#ifndef GLORIOUS_EDITOR_H
#define GLORIOUS_EDITOR_H

#include "../../../../kernel/programs.h"

bool editor_init(ProgramArgs args);
void editor_update(void);
void editor_input(KeyEvent event);

#endif
