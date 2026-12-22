#ifndef ZERO_LAUNCHER_APP_H
#define ZERO_LAUNCHER_APP_H

#include <stdint.h>

void app_init(void);
int  app_key(int code, int press, int shift, int ctrl, int alt, int caps);
int  app_tick(long long now);
void app_render(long long now);
int  app_poll_ms(long long now);
int  app_text_mode(void);
void app_set_lang(int lang);
int  app_sim_screen(const char *name);

#endif
