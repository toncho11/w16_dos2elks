/* Future ELKS kernel backend stub. Requires extensions to the ELKS kernel ABI.
 *
 * A kernel-assisted trampoline intercepts guest software interrupts,
 * saves the CPU registers, switches to the DOS compatibility handler,
 * and restores the guest execution context after servicing the request.
 *
 * Proposed contract (not implemented):
 * - register a process-owned real-mode DOS interrupt personality;
 * - route guest INTs through the trampoline across all owned SS values;
 * - automatically unregister on task exit, signal, exec, and kernel teardown;
 * - manage guest far-memory ownership and BIOS/driver integration;
 * - expose entry/exit register frames compatible with dos_interrupt().
 */

#include "dos.h"
#include <errno.h>

static int unavailable(void){return 0;}
static int open_kernel(const struct dos_image *im){(void)im;errno=ENOSYS;return -1;}
static int run_kernel(const struct dos_image *im){(void)im;errno=ENOSYS;return 125;}
static void close_kernel(void){}

const struct dos_backend backend_kernel={"kernel",unavailable,open_kernel,run_kernel,close_kernel};