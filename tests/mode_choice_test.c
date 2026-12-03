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
    else if (mode[1] == 1920 && mode[2] == 1200)
        supported = mode[4] == 60;
    else if (mode[1] == 2048 && mode[2] == 1152)
        supported = mode[4] == -1;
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
    unsigned i;

    assert(menu_choice_index(RESOLUTION, 0) == 6);
    assert(menu_choice_index(RESOLUTION, 1) == 5);
    assert(menu_choice_index(RESOLUTION, 2) == 0);
    assert(menu_choice_index(DIRECTION, 1) == 1);
    for (i = 1; i < MAX_CHOICES; ++i) {
        const unsigned *before = choice_modes[menu_choice_index(RESOLUTION, i - 1)];
        const unsigned *after = choice_modes[menu_choice_index(RESOLUTION, i)];
        assert(before[0] > after[0] || (before[0] == after[0] && before[1] > after[1]));
    }

    assert(choose_resolution_mode(0, current, mode));
    assert(!memcmp(mode, current, sizeof(current)));
    assert(choose_resolution_mode(0, other, mode) && mode[4] == -1);
    assert(choose_resolution_mode(3, current, mode) && mode[4] == 60);
    assert(!choose_resolution_mode(1, current, mode));
    assert(!choose_resolution_mode(4, current, mode));
    assert(choose_resolution_mode(5, current, mode) && mode[1] == 1920 && mode[2] == 1200 && mode[4] == 60);
    assert(choose_resolution_mode(6, current, mode) && mode[1] == 2048 && mode[2] == 1152 && mode[4] == -1);
    puts("PASS: MDF rate fallback, current mode, preferred 60 Hz and unavailable layouts.");
    puts("PASS: resolution menu order preserves saved choice indices.");
    return 0;
}
