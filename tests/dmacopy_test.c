#include <stdio.h>
#include <string.h>

extern void ss_dma_copy(void *destination, const void *source, size_t bytes);

int main(void)
{
    unsigned char source[96], actual[96], expected[96];
    unsigned from, to, length, i, cases = 0;

    for (i = 0; i < sizeof(source); ++i)
        source[i] = (unsigned char)(i * 37u);

    for (from = 0; from < 8; ++from) {
        for (to = 0; to < 8; ++to) {
            for (length = 0; length <= 68; ++length) {
                memset(actual, 0xa5, sizeof(actual));
                memcpy(expected, actual, sizeof(expected));
                memcpy(expected + to, source + from, length);
                ss_dma_copy(actual + to, source + from, length);
                if (memcmp(actual, expected, sizeof(actual))) {
                    printf("Copy mismatch at source %u, destination %u, length %u\n",
                           from, to, length);
                    return 1;
                }
                ++cases;
            }
        }
    }
    printf("PASS: %u native ARM DMA copy cases with offsets, short copies and byte tails.\n", cases);
    return 0;
}
