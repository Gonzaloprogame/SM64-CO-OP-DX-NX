// Forwarder test (emulator): stands in for the game at the installer's path, writes a marker
// file and exits asking the loader to open the game from another folder next. Seeing the
// game start, with that path as its executable, shows that the forwarder gets control back
// when a program quits and opens the requested next program with its argv.
#include <stdio.h>
#include <switch.h>

#define NEXT "sdmc:/switch/sm64coopdx/chain/sm64coopdx.nro"

int main(int argc, char **argv) {
    FILE *f = fopen("sdmc:/chaintest.txt", "w");
    if (f) {
        fprintf(f, "chaintest ran: argc=%d argv[0]=%s applet_type=%d\n", argc, argc > 0 ? argv[0] : "(none)",
                (int)appletGetAppletType());
        fprintf(f, "next load set: %s\n", R_SUCCEEDED(envSetNextLoad(NEXT, NEXT)) ? "yes" : "NO");
        fclose(f);
    }
    return 0;
}
