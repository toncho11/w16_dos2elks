/* Future ELKS kernel backend stub. Requires extensions to the ELKS kernel ABI.
 *
 * Proposed contract (not implemented):
 * - register a process-owned real-mode DOS interrupt personality;
 * - route only guest INTs, across all owned SS values;
 * - atomically unregister on task exit, signal, exec, and kernel teardown;
 * - protect guest far-memory ownership and handle BIOS/driver integration;
 * - expose entry/exit register frames compatible with dos_interrupt(). 
 */
 
#include "dos.h"
#include <errno.h>
static int unavailable(void){return 0;}
static int open_kernel(const struct dos_image *im){(void)im;errno=ENOSYS;return -1;}
static int run_kernel(const struct dos_image *im){(void)im;errno=ENOSYS;return 125;}
static void close_kernel(void){}
const struct dos_backend backend_kernel={"kernel",unavailable,open_kernel,run_kernel,close_kernel};
