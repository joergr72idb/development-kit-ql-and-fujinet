/* hello.c - C68 (xtc68) sample: text output plus a QDOS call written in assembler (qdosver.s) */
#include <stdio.h>

long qdos_version(void);

int main(void)
{
    long v = qdos_version();

    printf("Hello from C68 on the QL\n");
    printf("QDOS version: %c%c%c%c\n",
           (int)(v >> 24) & 0xff, (int)(v >> 16) & 0xff, (int)(v >> 8) & 0xff, (int)v & 0xff);
    return 0;
}
