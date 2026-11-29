#ifndef GP5_SCREEN_H
#define GP5_SCREEN_H

#include <stdbool.h>
int gp5_screen_init(void);
int gp5_screen_render(const char *status, const char *name);
bool gp5_screen_available(void);

#endif
