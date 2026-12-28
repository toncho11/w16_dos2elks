/* Future CP/M-86 compatibility layer for ELKS.
 *
 * Targets native x86 execution of CP/M-86 applications,
 * using a CMD executable loader and BDOS/BIOS service
 * translation to ELKS system calls.
 *
 * Intended to reuse dos2elks interrupt routing,
 * far-memory management and execution infrastructure.
 * Again no CPU emulation is required.
 */

#include <stdio.h>

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    fputs("cpm2elks: CP/M-86 support is not implemented yet\n", stderr);
    return 2;
}
