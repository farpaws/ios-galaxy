#define HOST 1
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32_t;
unsigned int *host_fb;
#include "probe.c"
int main(void)
{
	host_fb = calloc(1080UL * 2220, 4);
	probe_main(0x80000000UL, 0, 0, 0);
	FILE *f = fopen("/tmp/probe_host.raw", "wb");
	fwrite(host_fb, 4, 1080UL * 2220, f);
	fclose(f);
	return 0;
}
