#include "loader.h"
#include "probe.h"
#include "kernel.h"
#include <stdio.h>
#include <string.h>

static int property(uint32_t *packet,void *context)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = r.r[1] = (int)packet;
    return !_kernel_swi(*(const int *)context,&r,&r);
}

int ss_module_supported(void)
{
    _kernel_swi_regs r = {{0}};
    SsProbe probe;
    r.r[1] = (int)"BCMSupport_SendTempPropertyBuffer";
    if (_kernel_swi(0x39,&r,&r))
        return 0;
    ss_probe(&probe,property,&r.r[0]);
    return ss_supported_board(probe.board);
}

static const char *chunk_conflict(unsigned chunk)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    static char conflict[100];
    r.r[0] = 12; /* OS_Module: enumerate active modules. */
    while ((error = _kernel_swi(0x1e,&r,&r)) == NULL) {
        const uint32_t *header = (const uint32_t *)r.r[3];
        const char *title = (const char *)header + header[4];
        if (!strcmp(title,"SecondScreen"))
            return "SecondScreen is already loaded";
        if ((header[7] & ~63u) == chunk && header[8]) {
            sprintf(conflict,"SWI chunk &%05x is already used by %.60s",chunk,title);
            return conflict;
        }
    }
    return error->errnum == 0x108 ? NULL : error->errmess;
}

const char *ss_module_load(const char *path,unsigned chunk,int confirmed_hdmi0)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    char tail[512];
    static const char parameter[] = " hdmi0-confirmed";
    const char *conflict;
    if (!path || !*path || strlen(path) + sizeof(parameter) > sizeof(tail) ||
        strpbrk(path," \t\r\n\"") != NULL)
        return "Invalid SecondScreen module path";
    conflict = chunk_conflict(chunk);
    if (conflict)
        return conflict;
    strcpy(tail,path);
    if (confirmed_hdmi0)
        strcat(tail,parameter);
    r.r[0] = 1; /* OS_Module: load with optional module initialisation parameters. */
    r.r[1] = (int)tail;
    error = _kernel_swi(0x1e,&r,&r);
    return error ? error->errmess : NULL;
}
