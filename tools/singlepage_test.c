#include <stdio.h>

extern unsigned test_virtual_height(unsigned bpp, unsigned width, unsigned height,
                                    unsigned extra_bytes, unsigned original_height);
extern unsigned test_software_pointer(unsigned virtual_width, unsigned physical_width,
                                      unsigned height, unsigned pitch);
extern int test_primary_pointer_x(unsigned virtual_width, unsigned physical_width,
                                 unsigned height, unsigned pitch,
                                 unsigned screen_offset, int pointer_x);

int main(void)
{
    static const unsigned cases[][6] = {
        /* depth, physical width, physical height, additional stride, old height, result */
        {32, 1920, 1080, 7680, 2160, 1080},
        {32, 1920, 1080, 7680, 1080, 1080},
        {32, 1920, 1200, 7680, 2400, 1200},
        {32, 2048, 1152, 8192, 2304, 1152},
        {32, 2048, 1200, 8192, 2400, 2400},
        {32, 1440, 900, 5760, 1800, 900},
        {32, 1280, 1024, 5120, 2048, 1024},
        {32, 1280, 720, 5120, 1440, 720},
        {32, 1024, 768, 4096, 1536, 768},
        {32, 1920, 1080, 0,    2160, 2160},
        {32, 1920, 1080, 2048, 2160, 2160},
        {16, 1920, 1080, 7680, 2160, 2160},
        {32, 1280, 1080, 7680, 2160, 2160},
        {32, 1920,  720, 7680, 1440, 1440}
    };
    const unsigned count = sizeof(cases) / sizeof(cases[0]);
    unsigned i;
    for (i = 0; i < count; ++i) {
        const unsigned *row = cases[i];
        unsigned result = test_virtual_height(row[0], row[1], row[2], row[3], row[4]);
        printf("%u bpp, %u x %u, +%u bytes, %u rows -> %u rows\n",
               row[0], row[1], row[2], row[3], row[4], result);
        if (result != row[5])
            return 1;
    }
    puts("PASS: native BCMVideo height policy");
    if (!test_software_pointer(3840, 1920, 1080, 15360) ||
        !test_software_pointer(3840, 1920, 1200, 15360) ||
        !test_software_pointer(4096, 2048, 1152, 16384) ||
        test_software_pointer(4096, 2048, 1200, 16384) ||
        !test_software_pointer(2880, 1440, 900, 11520) ||
        !test_software_pointer(2560, 1280, 1024, 10240) ||
        !test_software_pointer(2560, 1280, 720, 10240) ||
        !test_software_pointer(2048, 1024, 768, 8192) ||
        test_software_pointer(1920, 1920, 1080, 7680) ||
        test_software_pointer(2432, 1920, 1080, 9728) ||
        test_software_pointer(3840, 1280, 1080, 15360) ||
        test_software_pointer(3840, 1920, 720, 15360) ||
        test_software_pointer(3840, 1920, 1080, 7680)) {
        puts("FAIL: native BCMVideo pointer policy");
        return 1;
    }
    puts("PASS: native BCMVideo pointer policy");
    if (test_primary_pointer_x(3840, 1920, 1080, 15360, 0, 950) != 950 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 0, 1888) != 1888 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 0, 1889) != -1 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 0, 1920) != -1 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 1920, 1919) != -1 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 1920, 1920) != 0 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 1920, 3050) != 1130 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 1920, 3839) != 1919 ||
        test_primary_pointer_x(3840, 1920, 1080, 15360, 1920, 3840) != -1 ||
        test_primary_pointer_x(1920, 1920, 1080, 7680, 0, 1919) != 1919 ||
        test_primary_pointer_x(4096, 2048, 1152, 16384, 2048, 3000) != 952) {
        puts("FAIL: native BCMVideo primary pointer routing");
        return 1;
    }
    puts("PASS: native BCMVideo primary pointer routing");
    return 0;
}
