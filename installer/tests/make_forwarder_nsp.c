// Test tool (PC): builds the HOME menu entry exactly as the installer does, with a header key
// given on the command line, and writes it as an NSP (plus the three NCAs) so it can be
// checked with hactool and loaded in an emulator. Use only random test keys here: the
// installer reads the real one on the console and never stores it.
//
//   make_forwarder_nsp <forwarder.nso> <forwarder.npdm> <icon.jpg> <header_key hex> <out.nsp> [nca dir]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../source/core/forwarder.h"

static void *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *p = malloc(n > 0 ? (size_t)n : 1);
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) { perror(path); exit(1); }
    fclose(f);
    *size = (size_t)n;
    return p;
}

static void write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size) { perror(path); exit(1); }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: %s <nso> <npdm> <icon.jpg> <header_key hex> <out.nsp> [nca dir]\n", argv[0]);
        return 2;
    }
    uint8_t key[32];
    if (strlen(argv[4]) != 64) { fprintf(stderr, "header key must be 64 hex digits\n"); return 2; }
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(argv[4] + 2 * i, "%2x", &v) != 1) { fprintf(stderr, "bad key\n"); return 2; }
        key[i] = (uint8_t)v;
    }
    ForwarderInput in = { 0 };
    in.nso = read_file(argv[1], &in.nsoSize);
    in.npdm = read_file(argv[2], &in.npdmSize);
    in.icon = read_file(argv[3], &in.iconSize);
    in.title = "SM64 Co-op DX";
    in.author = "sm64coopdx Switch port";
    in.displayVersion = "1.5.1";
    in.programId = FORWARDER_PROGRAM_ID;

    ForwarderPackage pkg;
    if (!forwarder_build(&pkg, &in, key)) { fprintf(stderr, "build failed\n"); return 1; }
    ByteBuf nsp = { 0 };
    if (!forwarder_build_nsp(&pkg, &nsp)) { fprintf(stderr, "nsp failed\n"); return 1; }
    write_file(argv[5], nsp.data, nsp.size);
    printf("%s: %zu bytes\n", argv[5], nsp.size);
    for (int i = 0; i < FWD_NCA_COUNT; i++) {
        char name[48];
        forwarder_nca_name(&pkg, i, name);
        printf("  %s  %zu bytes (content type %d)\n", name, pkg.nca[i].size, pkg.contentType[i]);
        if (argc > 6) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", argv[6], name);
            write_file(path, pkg.nca[i].data, pkg.nca[i].size);
        }
    }
    if (argc > 6) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/contentmeta.bin", argv[6]);
        write_file(path, pkg.contentMeta, pkg.contentMetaSize);
    }
    bytebuf_free(&nsp);
    forwarder_free(&pkg);
    free((void *)in.nso);
    free((void *)in.npdm);
    free((void *)in.icon);
    return 0;
}
