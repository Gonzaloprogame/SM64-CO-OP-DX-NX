// libnx calls for nettest.c, kept apart: <switch.h> and the game's headers both define
// integer typedefs (vs64...) with different underlying types.
#include <switch.h>

unsigned long long nx_now_ms(void) { return armTicksToNs(armGetSystemTick()) / 1000000ULL; }
void nx_sleep_ms(unsigned ms) { svcSleepThread((u64)ms * 1000000ULL); }
bool nx_main_loop(void) { return appletMainLoop(); }
int nx_socket_init(void) { return (int)socketInitializeDefault(); }
void nx_socket_exit(void) { socketExit(); }
