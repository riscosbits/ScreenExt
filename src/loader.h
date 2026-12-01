#ifndef SECOND_SCREEN_LOADER_H
#define SECOND_SCREEN_LOADER_H

#define SS_LAB_CHUNK 0x5FF80u

int ss_module_supported(void);
const char *ss_module_load(const char *path,unsigned chunk,int confirmed_hdmi0);

#endif
