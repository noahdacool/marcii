/*
 * Unit test for tools/embed (SPEC.md § Implementation, "Built-in data"):
 * the generated standard_flf array holds data/standard.flf byte for byte,
 * standard_flf_len counts those bytes, and one NUL byte follows them.
 *
 * Usage: test_embed data/standard.flf
 */
#include <stdio.h>

#include "gen/standard_flf.h"

int main(int argc, char **argv)
{
    FILE *f;
    size_t i = 0;
    int c;

    if (argc != 2) {
        fprintf(stderr, "usage: test_embed FILE\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL) {
        perror(argv[1]);
        return 1;
    }
    while ((c = getc(f)) != EOF) {
        if (i >= standard_flf_len || standard_flf[i] != (unsigned char)c) {
            printf("not ok - embed: byte %zu of %s differs\n", i, argv[1]);
            fclose(f);
            return 1;
        }
        i++;
    }
    fclose(f);
    if (i != standard_flf_len) {
        printf("not ok - embed: %s has %zu bytes, the array %zu\n", argv[1],
               i, standard_flf_len);
        return 1;
    }
    if (standard_flf[standard_flf_len] != 0) {
        printf("not ok - embed: no NUL byte after the data\n");
        return 1;
    }
    printf("ok - embed: the built-in Standard font matches %s (%zu bytes)\n",
           argv[1], standard_flf_len);
    return 0;
}
