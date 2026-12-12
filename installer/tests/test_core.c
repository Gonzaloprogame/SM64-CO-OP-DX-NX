// Host-side tests for the installer core (hash, manifest, ROM handling, install tasks).
// Build and run: make -C installer/tests
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../source/core/crypto.h"
#include "../source/core/forwarder.h"
#include "../source/core/fsutil.h"
#include "../source/core/hash.h"
#include "../source/core/installer.h"
#include "../source/core/manifest.h"
#include "../source/core/nca.h"
#include "../source/core/rom.h"

static int sFailures = 0;
static int sChecks = 0;
#define CHECK(cond) do { sChecks++; if (!(cond)) { sFailures++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { sChecks++; if (strcmp((a), (b)) != 0) { sFailures++; \
    fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static char sRoot[FS_PATH_MAX];

// ---------------------------------------------------------------------------- helpers

static void md5_hex(const void *data, size_t len, char out[33]) {
    Md5 c; uint8_t d[16];
    md5_init(&c); md5_update(&c, data, len); md5_final(&c, d);
    hash_to_hex(d, 16, out);
}

static void sha1_hex(const void *data, size_t len, char out[41]) {
    Sha1 c; uint8_t d[20];
    sha1_init(&c); sha1_update(&c, data, len); sha1_final(&c, d);
    hash_to_hex(d, 20, out);
}

static void write_file(const char *path, const void *data, size_t len) {
    fs_mkdir_parents(path);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(2); }
    fwrite(data, 1, len, f);
    fclose(f);
}

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    if (len) { *len = got; }
    return buf;
}

static void path_in_root(char *out, const char *rel) { fs_join(out, FS_PATH_MAX, sRoot, rel); }

static TaskResult run_task(Task *t) {
    TaskResult r;
    int guard = 0;
    float last = -1.f;
    while ((r = task_step(t, 64 * 1024)) == TASK_RUNNING && guard++ < 1000000) {
        float p = task_progress(t);
        CHECK(p >= last); // progress never goes backwards
        last = p;
    }
    return r;
}

// ---------------------------------------------------------------------------- hash

static void test_hashes(void) {
    char hex[41];
    md5_hex("", 0, hex);    CHECK_STR(hex, "d41d8cd98f00b204e9800998ecf8427e");
    md5_hex("abc", 3, hex); CHECK_STR(hex, "900150983cd24fb0d6963f7d28e17f72");
    const char *fox = "The quick brown fox jumps over the lazy dog";
    md5_hex(fox, strlen(fox), hex); CHECK_STR(hex, "9e107d9d372bb6826bd81d3542a419d6");
    sha1_hex("", 0, hex);    CHECK_STR(hex, "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    sha1_hex("abc", 3, hex); CHECK_STR(hex, "a9993e364706816aba3e25717850c26c9cd0d89d");
    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha1_hex(two, strlen(two), hex); CHECK_STR(hex, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");

    // one million 'a', fed in odd-sized pieces to exercise the block buffering
    char *a = malloc(1000000);
    memset(a, 'a', 1000000);
    Md5 m; Sha1 s; uint8_t d[20];
    md5_init(&m); sha1_init(&s);
    for (size_t off = 0; off < 1000000;) {
        size_t n = 1 + (off % 97);
        if (off + n > 1000000) { n = 1000000 - off; }
        md5_update(&m, a + off, n); sha1_update(&s, a + off, n);
        off += n;
    }
    md5_final(&m, d); hash_to_hex(d, 16, hex); CHECK_STR(hex, "7707d6ae4e027c70eea2a935c2296f21");
    sha1_final(&s, d); hash_to_hex(d, 20, hex); CHECK_STR(hex, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    free(a);
}

// ---------------------------------------------------------------------------- manifest

static void test_manifest(void) {
    CHECK(manifest_path_is_safe("sm64coopdx.nro"));
    CHECK(manifest_path_is_safe("dynos/packs/Coop Cafe Pipe/warp_pipe_geo.bin"));
    CHECK(!manifest_path_is_safe("/switch/x"));
    CHECK(!manifest_path_is_safe("../x"));
    CHECK(!manifest_path_is_safe("a/../../x"));
    CHECK(!manifest_path_is_safe("sdmc:/x"));
    CHECK(!manifest_path_is_safe("a//b"));
    CHECK(!manifest_path_is_safe(""));

    char path[FS_PATH_MAX], err[256];
    path_in_root(path, "manifests/good.txt");
    const char *good = "# game=1.5.1\n# port=0.1.0\n"
                       "da39a3ee5e6b4b0d3255bfef95601890afd80709 0 empty.txt\r\n"
                       "a9993e364706816aba3e25717850c26c9cd0d89d 3 dir with space/abc.txt\n";
    write_file(path, good, strlen(good));
    Manifest m;
    manifest_init(&m);
    CHECK(manifest_load(&m, path, err, sizeof(err)));
    CHECK(m.count == 2);
    CHECK(m.totalSize == 3);
    CHECK_STR(m.gameVersion, "1.5.1");
    CHECK_STR(m.portVersion, "0.1.0");
    CHECK(manifest_find(&m, "dir with space/abc.txt") != NULL);

    // round trip
    char saved[FS_PATH_MAX];
    path_in_root(saved, "manifests/saved.txt");
    CHECK(manifest_save(&m, saved));
    Manifest m2;
    manifest_init(&m2);
    CHECK(manifest_load(&m2, saved, err, sizeof(err)));
    CHECK(m2.count == 2 && m2.totalSize == 3);
    CHECK_STR(m2.gameVersion, "1.5.1");
    manifest_free(&m2);
    manifest_free(&m);

    const char *evil = "a9993e364706816aba3e25717850c26c9cd0d89d 3 ../../outside.txt\n";
    path_in_root(path, "manifests/evil.txt");
    write_file(path, evil, strlen(evil));
    CHECK(!manifest_load(&m, path, err, sizeof(err)));

    const char *bad = "nothex 3 file\n";
    path_in_root(path, "manifests/bad.txt");
    write_file(path, bad, strlen(bad));
    CHECK(!manifest_load(&m, path, err, sizeof(err)));
    CHECK(strstr(err, "line 1") != NULL);

    path_in_root(path, "manifests/missing.txt");
    CHECK(!manifest_load(&m, path, err, sizeof(err)));
}

// ---------------------------------------------------------------------------- ROM

// Synthetic stand-in for the real ROM (which is not and must not be in this repository):
// same size and header layout, deterministic content.
static uint8_t *make_fake_rom(char region) {
    uint8_t *rom = malloc(SM64_ROM_SIZE);
    uint32_t x = 12345;
    for (size_t i = 0; i < SM64_ROM_SIZE; i++) { x = x * 1103515245u + 12345u; rom[i] = (uint8_t)(x >> 16); }
    const uint8_t magic[4] = { 0x80, 0x37, 0x12, 0x40 };
    memcpy(rom, magic, 4);
    memcpy(rom + 0x20, "SUPER MARIO 64      ", 20);
    rom[0x3E] = (uint8_t)region;
    return rom;
}

static void to_v64(uint8_t *d, size_t n) { for (size_t i = 0; i < n; i += 2) { uint8_t t = d[i]; d[i] = d[i + 1]; d[i + 1] = t; } }
static void to_n64(uint8_t *d, size_t n) {
    for (size_t i = 0; i < n; i += 4) { uint8_t a = d[i], b = d[i + 1]; d[i] = d[i + 3]; d[i + 1] = d[i + 2]; d[i + 2] = b; d[i + 3] = a; }
}

static char sFakeRomMd5[33];

static void test_rom(void) {
    uint8_t *rom = make_fake_rom('E');
    md5_hex(rom, SM64_ROM_SIZE, sFakeRomMd5);

    char p[FS_PATH_MAX];
    path_in_root(p, "roms/mario.z64");
    write_file(p, rom, SM64_ROM_SIZE);

    uint8_t *copy = malloc(SM64_ROM_SIZE);
    memcpy(copy, rom, SM64_ROM_SIZE); to_v64(copy, SM64_ROM_SIZE);
    path_in_root(p, "roms/mario.V64");
    write_file(p, copy, SM64_ROM_SIZE);
    memcpy(copy, rom, SM64_ROM_SIZE); to_n64(copy, SM64_ROM_SIZE);
    path_in_root(p, "roms/mario.n64");
    write_file(p, copy, SM64_ROM_SIZE);

    RomInfo info;
    path_in_root(p, "roms/mario.z64");
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_OK);
    CHECK(info.format == ROM_FORMAT_Z64);
    CHECK_STR(info.title, "SUPER MARIO 64");
    CHECK(info.regionCode == 'E');
    path_in_root(p, "roms/mario.V64");
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_OK);
    CHECK(info.format == ROM_FORMAT_V64);
    CHECK_STR(info.md5, sFakeRomMd5);
    path_in_root(p, "roms/mario.n64");
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_OK);
    CHECK(info.format == ROM_FORMAT_N64);
    CHECK_STR(info.title, "SUPER MARIO 64");

    // wrong region: right size, other checksum
    uint8_t *jp = make_fake_rom('J');
    path_in_root(p, "badroms/mario_jp.z64");
    write_file(p, jp, SM64_ROM_SIZE);
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_WRONG_GAME);
    CHECK(strstr(rom_status_message(&info), "Japan") != NULL);

    // modified (one byte changed)
    jp[0x3E] = 'E'; jp[1000] ^= 1;
    path_in_root(p, "badroms/hack.z64");
    write_file(p, jp, SM64_ROM_SIZE);
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_WRONG_GAME);
    CHECK(strstr(rom_status_message(&info), "checksum") != NULL);

    // truncated / not a ROM
    path_in_root(p, "badroms/short.z64");
    write_file(p, rom, 1024 * 1024);
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_WRONG_SIZE);
    path_in_root(p, "badroms/notes.n64");
    write_file(p, "hello world, definitely not a rom image.........................", 64);
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_NOT_N64);
    path_in_root(p, "badroms/missing.z64");
    CHECK(rom_inspect(p, sFakeRomMd5, &info) == ROM_UNREADABLE);

    // scan: valid ones first, non-ROMs skipped, a missing directory ignored
    char d1[FS_PATH_MAX], d2[FS_PATH_MAX], d3[FS_PATH_MAX];
    path_in_root(d1, "badroms");
    path_in_root(d2, "roms");
    path_in_root(d3, "does-not-exist");
    const char *dirs[] = { d1, d2, d3, d2 };
    RomInfo found[16];
    int n = rom_scan(dirs, 4, sFakeRomMd5, found, 16);
    CHECK(n == 6); // 3 valid + jp + hack + short (notes.n64 is not a ROM, d2 twice is deduplicated)
    CHECK(found[0].status == ROM_OK && found[1].status == ROM_OK && found[2].status == ROM_OK);
    CHECK(found[3].status != ROM_OK);

    free(rom); free(copy); free(jp);
}

// ---------------------------------------------------------------------------- install

static void add_payload_file(Manifest *m, const char *payloadDir, const char *rel, const char *content) {
    char path[FS_PATH_MAX], files[FS_PATH_MAX], sha[41];
    fs_join(files, sizeof(files), payloadDir, "files");
    fs_join(path, sizeof(path), files, rel);
    write_file(path, content, strlen(content));
    sha1_hex(content, strlen(content), sha);
    manifest_add(m, sha, (int64_t)strlen(content), rel);
}

static void build_payload(const char *dir, int version, Manifest *m) {
    fs_remove_tree(dir);
    manifest_init(m);
    snprintf(m->gameVersion, sizeof(m->gameVersion), "1.5.%d", version);
    snprintf(m->portVersion, sizeof(m->portVersion), "0.%d.0", version);
    add_payload_file(m, dir, "sm64coopdx.nro", version == 1 ? "NRO version one" : "NRO version two!");
    add_payload_file(m, dir, "lang/English.ini", "[x]\nhello=Hello\n");
    add_payload_file(m, dir, "dynos/packs/Coop Cafe Pipe/geo.bin", "geo");
    if (version == 1) { add_payload_file(m, dir, "mods/old-mod.lua", "-- removed in v2"); }
    else { add_payload_file(m, dir, "mods/new-mod.lua", "-- added in v2"); }
    // big enough to need several steps
    char *big = malloc(300000);
    for (int i = 0; i < 299999; i++) { big[i] = (char)('a' + (i * version) % 26); }
    big[299999] = '\0';
    add_payload_file(m, dir, "mods/big/data.bin", big);
    free(big);
    char mpath[FS_PATH_MAX];
    fs_join(mpath, sizeof(mpath), dir, "manifest.txt");
    CHECK(manifest_save(m, mpath));
}

static bool file_equals(const char *path, const char *content) {
    char *data = read_file(path, NULL);
    bool eq = data && !strcmp(data, content);
    free(data);
    return eq;
}

static void test_install_cycle(void) {
    char payload[FS_PATH_MAX], game[FS_PATH_MAX], p[FS_PATH_MAX], err[256];
    path_in_root(payload, "payload");
    path_in_root(game, "sd/switch/sm64coopdx");
    InstallPaths paths;
    install_paths_init(&paths, payload, game);

    // --- fresh install with a byte-swapped ROM
    Manifest v1;
    build_payload(payload, 1, &v1);
    RomInfo rom;
    path_in_root(p, "roms/mario.V64");
    CHECK(rom_inspect(p, sFakeRomMd5, &rom) == ROM_OK);
    CHECK(!installer_rom_installed(&paths, sFakeRomMd5));

    Task t;
    CHECK(task_start_install(&t, &paths, &v1, NULL, &rom, sFakeRomMd5));
    CHECK(run_task(&t) == TASK_DONE);
    CHECK(task_progress(&t) == 1.0f);
    task_free(&t);

    fs_join(p, sizeof(p), game, "sm64coopdx.nro");                       CHECK(file_equals(p, "NRO version one"));
    fs_join(p, sizeof(p), game, "dynos/packs/Coop Cafe Pipe/geo.bin");   CHECK(file_equals(p, "geo"));
    fs_join(p, sizeof(p), game, "mods/old-mod.lua");                     CHECK(fs_exists(p));
    fs_join(p, sizeof(p), game, "sm64coopdx.nro.tmp");                   CHECK(!fs_exists(p));
    CHECK(installer_rom_installed(&paths, sFakeRomMd5)); // converted to .z64 and verified

    Manifest installed;
    manifest_init(&installed);
    install_paths_installed_manifest(&paths, p, sizeof(p));
    CHECK(manifest_load(&installed, p, err, sizeof(err)));
    CHECK_STR(installed.gameVersion, "1.5.1");

    // the game writes settings, saves and a user mod
    char cfg[FS_PATH_MAX], usermod[FS_PATH_MAX];
    fs_join(cfg, sizeof(cfg), paths.userDir, "sm64config.txt");
    write_file(cfg, "my settings", 11);
    fs_join(usermod, sizeof(usermod), paths.userDir, "mods/my-mod.lua");
    write_file(usermod, "-- mine", 7);

    // --- update to v2 without a new ROM: obsolete files go, user data stays
    Manifest v2;
    build_payload(payload, 2, &v2);
    CHECK(task_start_install(&t, &paths, &v2, &installed, NULL, sFakeRomMd5));
    CHECK(run_task(&t) == TASK_DONE);
    task_free(&t);
    fs_join(p, sizeof(p), game, "sm64coopdx.nro");     CHECK(file_equals(p, "NRO version two!"));
    fs_join(p, sizeof(p), game, "mods/old-mod.lua");   CHECK(!fs_exists(p));
    fs_join(p, sizeof(p), game, "mods/new-mod.lua");   CHECK(fs_exists(p));
    CHECK(file_equals(cfg, "my settings"));
    CHECK(fs_exists(usermod));
    CHECK(installer_rom_installed(&paths, sFakeRomMd5));
    manifest_free(&installed);
    install_paths_installed_manifest(&paths, p, sizeof(p));
    CHECK(manifest_load(&installed, p, err, sizeof(err)));
    CHECK_STR(installed.portVersion, "0.2.0");

    // --- a corrupt payload file is detected and the installed copy is left intact
    char files[FS_PATH_MAX];
    fs_join(files, sizeof(files), payload, "files");
    fs_join(p, sizeof(p), files, "lang/English.ini");
    write_file(p, "[x]\nhello=Tampered\n", 19);
    CHECK(task_start_install(&t, &paths, &v2, &installed, NULL, sFakeRomMd5));
    CHECK(run_task(&t) == TASK_FAILED);
    CHECK(strstr(t.error, "Integrity check failed") != NULL);
    CHECK(strstr(t.error, "lang/English.ini") != NULL);
    task_free(&t);
    fs_join(p, sizeof(p), game, "lang/English.ini");     CHECK(file_equals(p, "[x]\nhello=Hello\n"));
    fs_join(p, sizeof(p), game, "lang/English.ini.tmp"); CHECK(!fs_exists(p));

    // --- a missing payload file gives a clear error
    fs_join(p, sizeof(p), files, "lang/English.ini");
    unlink(p);
    CHECK(task_start_install(&t, &paths, &v2, &installed, NULL, sFakeRomMd5));
    CHECK(run_task(&t) == TASK_FAILED);
    CHECK(strstr(t.error, "missing") != NULL);
    task_free(&t);

    // --- uninstall keeping user data
    CHECK(task_start_uninstall(&t, &paths, &installed, false));
    CHECK(run_task(&t) == TASK_DONE);
    task_free(&t);
    fs_join(p, sizeof(p), game, "sm64coopdx.nro"); CHECK(!fs_exists(p));
    fs_join(p, sizeof(p), game, "dynos");          CHECK(!fs_exists(p)); // empty dirs pruned
    fs_join(p, sizeof(p), game, "mods");           CHECK(!fs_exists(p));
    CHECK(file_equals(cfg, "my settings"));
    CHECK(installer_rom_installed(&paths, sFakeRomMd5));
    install_paths_installed_manifest(&paths, p, sizeof(p));
    CHECK(!fs_exists(p));

    // --- uninstall without a manifest (manual install), removing everything
    manifest_free(&v1);
    build_payload(payload, 1, &v1);
    CHECK(task_start_install(&t, &paths, &v1, NULL, NULL, sFakeRomMd5));
    CHECK(run_task(&t) == TASK_DONE);
    task_free(&t);
    install_paths_installed_manifest(&paths, p, sizeof(p));
    unlink(p);
    CHECK(task_start_uninstall(&t, &paths, NULL, true));
    CHECK(run_task(&t) == TASK_DONE);
    task_free(&t);
    CHECK(!fs_exists(game));
    char sd[FS_PATH_MAX];
    path_in_root(sd, "sd/switch");
    CHECK(fs_is_dir(sd)); // only the game folder is removed

    manifest_free(&installed);
    manifest_free(&v1);
    manifest_free(&v2);
}

// ---------------------------------------------------------------------------- HOME menu entry

static void hex32(const uint8_t *d, size_t n, char *out) { hash_to_hex(d, n, out); }

static void test_crypto(void) {
    char hex[65];
    uint8_t d[32];
    sha256("", 0, d);    hex32(d, 32, hex); CHECK_STR(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha256("abc", 3, d); hex32(d, 32, hex); CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Sha256 c;
    sha256_init(&c);
    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    for (size_t i = 0; i < strlen(two); i++) { sha256_update(&c, two + i, 1); } // byte by byte
    sha256_final(&c, d); hex32(d, 32, hex); CHECK_STR(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // FIPS-197 appendix C.1
    uint8_t key[16], pt[16], ct[16], back[16];
    for (int i = 0; i < 16; i++) { key[i] = (uint8_t)i; pt[i] = (uint8_t)(i * 0x11); }
    Aes128 aes;
    aes128_init(&aes, key);
    aes128_encrypt_block(&aes, pt, ct); hex32(ct, 16, hex); CHECK_STR(hex, "69c4e0d86a7b0430d8cdb78070b4c55a");
    aes128_decrypt_block(&aes, ct, back); CHECK(memcmp(back, pt, 16) == 0);

    // XTS with big-endian sector tweak; expected values from an independent implementation
    // (Python cryptography, AES-XTS with tweak = sector.to_bytes(16, "big")).
    uint8_t xkey[32], data[0x400], orig[0x400];
    for (int i = 0; i < 32; i++) { xkey[i] = (uint8_t)i; }
    for (int i = 0; i < 0x400; i++) { data[i] = orig[i] = (uint8_t)i; }
    aes128_xts_nintendo(xkey, data, sizeof(data), 3, 0x200, 1);
    hex32(data, 16, hex); CHECK_STR(hex, "5598c960cc84915818d75f0d10fc5c52");
    sha256(data, sizeof(data), d); hex32(d, 32, hex);
    CHECK_STR(hex, "ece69a422ecc3956bfb0e8c04608dd66bdda877226e83b7509aba8f21a7b1d08");
    aes128_xts_nintendo(xkey, data, sizeof(data), 3, 0x200, 0);
    CHECK(memcmp(data, orig, sizeof(data)) == 0);
}

// Finds a file in a PFS0 image; returns its data or NULL.
static const uint8_t *pfs0_find(const uint8_t *img, size_t imgSize, const char *name, size_t *size) {
    if (imgSize < 16 || memcmp(img, "PFS0", 4) != 0) { return NULL; }
    uint32_t count = get_le32(img + 4), strSize = get_le32(img + 8);
    const uint8_t *strings = img + 16 + 24 * count;
    const uint8_t *data = strings + strSize;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = img + 16 + 24 * i;
        if (strcmp((const char *)strings + get_le32(e + 16), name) == 0) {
            *size = (size_t)get_le64(e + 8);
            return data + get_le64(e);
        }
    }
    return NULL;
}

static void test_pfs0_romfs(void) {
    NcaFile files[] = { { "main", "abcdef", 6 }, { "main.npdm", "META", 4 } };
    ByteBuf b = { 0 };
    CHECK(pfs0_build(&b, files, 2) && !b.failed);
    size_t n = 0;
    const uint8_t *p = pfs0_find(b.data, b.size, "main.npdm", &n);
    CHECK(p && n == 4 && memcmp(p, "META", 4) == 0);
    p = pfs0_find(b.data, b.size, "main", &n);
    CHECK(p && n == 6 && memcmp(p, "abcdef", 6) == 0);
    CHECK((16 + 24 * 2 + get_le32(b.data + 8)) % 0x20 == 0); // header padded to 0x20
    bytebuf_free(&b);

    NcaFile rf[] = { { "b.dat", "BB", 2 }, { "a.txt", "hello", 5 } };
    CHECK(romfs_build(&b, rf, 2) && !b.failed);
    CHECK(b.size > 0x200 && get_le64(b.data) == 0x50); // header size
    CHECK(get_le64(b.data + 0x48) == 0x200);           // file data offset
    // files sorted by name, data 0x10-aligned: "a.txt" first, then "b.dat" at +0x10
    CHECK(memcmp(b.data + 0x200, "hello", 5) == 0 && memcmp(b.data + 0x210, "BB", 2) == 0);
    bytebuf_free(&b);
}

static void test_nca(void) {
    uint8_t key[32];
    for (int i = 0; i < 32; i++) { key[i] = (uint8_t)(0xA0 + i); }
    NcaFile files[] = { { "main", "x", 1 } };
    ByteBuf pfs = { 0 }, nca = { 0 };
    CHECK(pfs0_build(&pfs, files, 1));
    NcaSection sec = { NCA_SECTION_PFS0, pfs.data, pfs.size };
    CHECK(nca_build(&nca, NCA_CONTENT_PROGRAM, 0x0500000000001000ull, &sec, 1, key) && !nca.failed);
    CHECK(nca.size >= NCA_HEADER_SIZE + 0x200 && nca.size % NCA_MEDIA_SIZE == 0);
    uint8_t hdr[NCA_HEADER_SIZE];
    memcpy(hdr, nca.data, sizeof(hdr));
    CHECK(memcmp(hdr + 0x200, "NCA3", 4) != 0); // stored encrypted
    uint8_t wrong[32];
    memcpy(wrong, key, 32); wrong[0] ^= 1;
    CHECK(!nca_decrypt_header(hdr, wrong));
    memcpy(hdr, nca.data, sizeof(hdr));
    CHECK(nca_decrypt_header(hdr, key));
    CHECK(hdr[0x205] == NCA_CONTENT_PROGRAM);
    CHECK(get_le64(hdr + 0x208) == nca.size);
    CHECK(get_le64(hdr + 0x210) == 0x0500000000001000ull);
    uint32_t start = get_le32(hdr + 0x240), end = get_le32(hdr + 0x244);
    CHECK(start * NCA_MEDIA_SIZE == NCA_HEADER_SIZE && end * NCA_MEDIA_SIZE == nca.size);
    uint8_t fsHash[32];
    sha256(hdr + 0x400, 0x200, fsHash);
    CHECK(memcmp(fsHash, hdr + 0x280, 32) == 0); // FS header hash
    CHECK(hdr[0x400 + 3] == 2 && hdr[0x400 + 4] == 1); // HierarchicalSha256, not encrypted
    bytebuf_free(&pfs);
    bytebuf_free(&nca);
}

static void test_forwarder(void) {
    uint8_t key[32];
    for (int i = 0; i < 32; i++) { key[i] = (uint8_t)(i * 7 + 1); }
    static uint8_t nso[5000], npdm[600], icon[3000];
    memset(nso, 0x11, sizeof(nso)); memset(npdm, 0x22, sizeof(npdm)); memset(icon, 0x33, sizeof(icon));
    // minimal NPDM: META header pointing to an ACI0 with the program ID
    memcpy(npdm, "META", 4);
    put_le32(npdm + 0x70, 0x100); put_le32(npdm + 0x74, 0x40);
    memcpy(npdm + 0x100, "ACI0", 4);
    put_le64(npdm + 0x110, FORWARDER_PROGRAM_ID);
    CHECK(forwarder_npdm_program_id(npdm, sizeof(npdm)) == FORWARDER_PROGRAM_ID);
    CHECK(forwarder_npdm_program_id(npdm, 0x120) == 0); // ACI0 runs past the end
    CHECK(forwarder_npdm_program_id(nso, sizeof(nso)) == 0);
    ForwarderInput in = { nso, sizeof(nso), npdm, sizeof(npdm), icon, sizeof(icon),
                          "SM64 Co-op DX", "sm64coopdx Switch port", "1.5.1", FORWARDER_PROGRAM_ID };
    ForwarderPackage pkg;
    in.programId = FORWARDER_PROGRAM_ID + 0x1000; // NPDM says otherwise: refused
    CHECK(!forwarder_build(&pkg, &in, key));
    forwarder_free(&pkg);
    in.programId = FORWARDER_PROGRAM_ID;
    CHECK(forwarder_build(&pkg, &in, key));
    static const uint8_t types[FWD_NCA_COUNT] = { 1, 3, 0 };
    static const uint8_t ncaTypes[FWD_NCA_COUNT] = { NCA_CONTENT_PROGRAM, NCA_CONTENT_CONTROL, NCA_CONTENT_META };
    for (int i = 0; i < FWD_NCA_COUNT; i++) {
        uint8_t h[32], hdr[NCA_HEADER_SIZE];
        sha256(pkg.nca[i].data, pkg.nca[i].size, h);
        CHECK(memcmp(h, pkg.hash[i], 32) == 0 && memcmp(h, pkg.contentId[i], 16) == 0);
        CHECK(pkg.contentType[i] == types[i]);
        memcpy(hdr, pkg.nca[i].data, sizeof(hdr));
        CHECK(nca_decrypt_header(hdr, key) && hdr[0x205] == ncaTypes[i]);
        CHECK(get_le64(hdr + 0x210) == FORWARDER_PROGRAM_ID);
    }
    // content meta for the database: header, application header, Meta/Program/Control
    CHECK(pkg.contentMetaSize == 0x60);
    CHECK(pkg.contentMeta[0] == 0x10 && pkg.contentMeta[2] == 3);
    CHECK(get_le64(pkg.contentMeta + 8) == FORWARDER_PROGRAM_ID + 0x800);
    static const int order[3] = { FWD_NCA_META, FWD_NCA_PROGRAM, FWD_NCA_CONTROL };
    for (int i = 0; i < 3; i++) {
        const uint8_t *e = pkg.contentMeta + 0x18 + 0x18 * i;
        CHECK(memcmp(e, pkg.contentId[order[i]], 16) == 0);
        CHECK(get_le32(e + 16) == pkg.nca[order[i]].size && e[20] == 0);
        CHECK(e[22] == types[order[i]]);
    }
    // the exefs of the program NCA holds the inputs unchanged
    const uint8_t *sec = pkg.nca[FWD_NCA_PROGRAM].data + NCA_HEADER_SIZE;
    uint8_t hdr[NCA_HEADER_SIZE];
    memcpy(hdr, pkg.nca[FWD_NCA_PROGRAM].data, sizeof(hdr));
    CHECK(nca_decrypt_header(hdr, key));
    const uint8_t *sb = hdr + 0x400 + 8;
    uint64_t pfsOff = get_le64(sb + 0x38), pfsSize = get_le64(sb + 0x40);
    size_t n = 0;
    const uint8_t *f = pfs0_find(sec + pfsOff, (size_t)pfsSize, "main", &n);
    CHECK(f && n == sizeof(nso) && memcmp(f, nso, n) == 0);
    f = pfs0_find(sec + pfsOff, (size_t)pfsSize, "main.npdm", &n);
    CHECK(f && n == sizeof(npdm) && memcmp(f, npdm, n) == 0);

    // NACP
    static uint8_t nacp[NACP_SIZE];
    forwarder_build_nacp(nacp, "Title", "Author", "9.9", FORWARDER_PROGRAM_ID);
    CHECK_STR((const char *)nacp, "Title");
    CHECK_STR((const char *)nacp + 15 * 0x300 + 0x200, "Author");
    CHECK_STR((const char *)nacp + 0x3060, "9.9");
    CHECK(nacp[0x3025] == 0);                                     // no account picker
    CHECK(get_le64(nacp + 0x3078) == FORWARDER_PROGRAM_ID);        // save data owner
    CHECK(get_le64(nacp + 0x3080) == 0 && get_le64(nacp + 0x3090) == 0); // no save data

    // NSP: PFS0 of the three NCAs under their content names
    ByteBuf nsp = { 0 };
    CHECK(forwarder_build_nsp(&pkg, &nsp));
    for (int i = 0; i < FWD_NCA_COUNT; i++) {
        char name[48];
        forwarder_nca_name(&pkg, i, name);
        CHECK(strlen(name) == (i == FWD_NCA_META ? 41u : 36u));
        f = pfs0_find(nsp.data, nsp.size, name, &n);
        CHECK(f && n == pkg.nca[i].size && memcmp(f, pkg.nca[i].data, n) == 0);
    }
    bytebuf_free(&nsp);
    forwarder_free(&pkg);
}

static void test_keys_file(void) {
    uint8_t k[32];
    const char *good =
        "aes_kek_generation_source = 4d870986c45d20722fba1053da92e8a9\r\n"
        "header_key = 000102030405060708090a0b0c0d0e0f101112131415161718191A1B1C1D1E1F\r\n"
        "key_area_key_application_00 = 00000000000000000000000000000000\n";
    CHECK(forwarder_parse_header_key(good, k));
    for (int i = 0; i < 32; i++) { CHECK(k[i] == i); }
    CHECK(forwarder_parse_header_key("header_key=ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", k) && k[31] == 0xFF);
    CHECK(!forwarder_parse_header_key("", k));
    CHECK(!forwarder_parse_header_key("header_key_source = 000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n", k));
    CHECK(!forwarder_parse_header_key("header_key = 0001020304\n", k));                 // too short
    CHECK(!forwarder_parse_header_key("header_key = 000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f00\n", k)); // too long
    CHECK(!forwarder_parse_header_key("header_key = 0g0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n", k));   // not hex
}

int main(void) {
    snprintf(sRoot, sizeof(sRoot), "/tmp/sm64coopdx-installer-test-%d", (int)getpid());
    fs_remove_tree(sRoot);
    CHECK(fs_mkdir_p(sRoot));

    test_hashes();
    test_manifest();
    test_rom();
    test_install_cycle();
    test_crypto();
    test_pfs0_romfs();
    test_nca();
    test_forwarder();
    test_keys_file();

    fs_remove_tree(sRoot);
    printf("%d checks, %d failures\n", sChecks, sFailures);
    return sFailures ? 1 : 0;
}
