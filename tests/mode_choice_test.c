/* The staging recipe appends this to screenext.c with _kernel_swi_c renamed. */
#include <assert.h>

_kernel_oserror *mode_test_swi_c(int swi, _kernel_swi_regs *in, _kernel_swi_regs *out, int *carry)
{
    const int *mode = (const int *)in->r[0];
    int supported = 0, wide = 0;
    unsigned i;
    (void)swi;
    (void)out;

    for (i = 5; i + 1 < MODE_WORDS && mode[i] != -1; i += 2)
        wide |= mode[i] == 1;
    if (mode[1] == 1920 && mode[2] == 1080)
        supported = mode[4] == 30 || mode[4] == -1;
    else if (mode[1] == 1280 && mode[2] == 720)
        supported = mode[4] == 60;
    else if (mode[1] == 1024 && mode[2] == 768)
        supported = !wide;
    *carry = !supported;
    return NULL;
}

int main(void)
{
    const int current[MODE_WORDS] = {1, 1920, 1080, 5, 30, 4, 2, 5, 2, -1};
    const int other[MODE_WORDS] = {1, 1280, 720, 5, 60, 4, 1, 5, 1, -1};
    int mode[MODE_WORDS];

    assert(choose_resolution_mode(0, current, mode));
    assert(!memcmp(mode, current, sizeof(current)));
    assert(choose_resolution_mode(0, other, mode) && mode[4] == -1);
    assert(choose_resolution_mode(3, current, mode) && mode[4] == 60);
    assert(!choose_resolution_mode(1, current, mode));
    assert(!choose_resolution_mode(4, current, mode));
    puts("PASS: MDF rate fallback, current mode, preferred 60 Hz and unavailable layouts.");
    return 0;
}
