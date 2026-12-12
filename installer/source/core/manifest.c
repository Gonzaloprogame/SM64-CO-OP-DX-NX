#include "manifest.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void manifest_init(Manifest *m) {
    memset(m, 0, sizeof(*m));
}

void manifest_free(Manifest *m) {
    free(m->entries);
    manifest_init(m);
}

bool manifest_path_is_safe(const char *path) {
    if (!path[0] || path[0] == '/' || strchr(path, ':') || strchr(path, '\\')) { return false; }
    const char *p = path;
    while (*p) {
        const char *end = strchr(p, '/');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len == 0) { return false; }
        if (len == 2 && p[0] == '.' && p[1] == '.') { return false; }
        if (len == 1 && p[0] == '.') { return false; }
        if (!end) { break; }
        p = end + 1;
    }
    return true;
}

bool manifest_add(Manifest *m, const char *sha1, int64_t size, const char *path) {
    if (m->count == m->capacity) {
        int cap = m->capacity ? m->capacity * 2 : 256;
        ManifestEntry *e = realloc(m->entries, (size_t)cap * sizeof(ManifestEntry));
        if (!e) { return false; }
        m->entries = e;
        m->capacity = cap;
    }
    ManifestEntry *e = &m->entries[m->count++];
    snprintf(e->sha1, sizeof(e->sha1), "%s", sha1);
    e->size = size;
    snprintf(e->path, sizeof(e->path), "%s", path);
    m->totalSize += size;
    return true;
}

static void set_error(char *error, int errorSize, const char *fmt, const char *arg, int line) {
    if (error && errorSize > 0) { snprintf(error, (size_t)errorSize, fmt, arg, line); }
}

static void strip_eol(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) { s[--n] = '\0'; }
}

bool manifest_load(Manifest *m, const char *path, char *error, int errorSize) {
    manifest_free(m);
    FILE *f = fopen(path, "r");
    if (!f) {
        set_error(error, errorSize, "Cannot open %s", path, 0);
        return false;
    }

    char line[MANIFEST_PATH_MAX + 128];
    int lineNo = 0;
    bool ok = true;
    while (fgets(line, sizeof(line), f)) {
        lineNo++;
        strip_eol(line);
        if (!line[0]) { continue; }
        if (line[0] == '#') {
            const char *kv = line + 1;
            while (*kv == ' ') { kv++; }
            if (!strncmp(kv, "game=", 5)) { snprintf(m->gameVersion, sizeof(m->gameVersion), "%s", kv + 5); }
            if (!strncmp(kv, "port=", 5)) { snprintf(m->portVersion, sizeof(m->portVersion), "%s", kv + 5); }
            continue;
        }

        // <40 hex> ' ' <size> ' ' <path>
        char *sp1 = strchr(line, ' ');
        char *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
        if (!sp1 || !sp2 || sp1 - line != 40) { ok = false; break; }
        *sp1 = '\0';
        *sp2 = '\0';
        bool hexOk = true;
        for (int i = 0; i < 40; i++) { if (!isxdigit((unsigned char)line[i])) { hexOk = false; } }
        char *endSize = NULL;
        long long size = strtoll(sp1 + 1, &endSize, 10);
        const char *relPath = sp2 + 1;
        if (!hexOk || !endSize || *endSize || size < 0 || !manifest_path_is_safe(relPath)) { ok = false; break; }
        if (!manifest_add(m, line, size, relPath)) { ok = false; break; }
    }
    fclose(f);

    if (!ok) {
        set_error(error, errorSize, "%s is corrupt (line %d)", path, lineNo);
        manifest_free(m);
        return false;
    }
    if (m->count == 0) {
        set_error(error, errorSize, "%s lists no files", path, 0);
        return false;
    }
    return true;
}

bool manifest_save(const Manifest *m, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) { return false; }
    fprintf(f, "# sm64coopdx Switch port install manifest\n");
    if (m->gameVersion[0]) { fprintf(f, "# game=%s\n", m->gameVersion); }
    if (m->portVersion[0]) { fprintf(f, "# port=%s\n", m->portVersion); }
    for (int i = 0; i < m->count; i++) {
        const ManifestEntry *e = &m->entries[i];
        fprintf(f, "%s %lld %s\n", e->sha1, (long long)e->size, e->path);
    }
    bool ok = !ferror(f);
    return (fclose(f) == 0) && ok;
}

const ManifestEntry *manifest_find(const Manifest *m, const char *path) {
    for (int i = 0; i < m->count; i++) {
        if (!strcmp(m->entries[i].path, path)) { return &m->entries[i]; }
    }
    return NULL;
}
