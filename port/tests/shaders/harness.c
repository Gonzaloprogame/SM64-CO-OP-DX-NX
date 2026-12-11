// Shader regression test for the GLES 2 (Switch) renderer.
//
// Compiles the game's real gfx_cc.c and gfx_opengl.c (from the patched build tree) on the host
// against Mesa in a GLES 2 context and asks gfx_opengl to build a shader program for:
//   1. the combiners the game precompiles (gfx_cc_precomp), each with and without the
//      world_geometry flag (which adds the shader-effects block),
//   2. random N64 combiner settings, decoded by the game's own color_comb_rgb/alpha, under
//      every combination of the 7 combine-mode flags.
// Mesa runs the same GLSL front end as the Switch driver (Mesa/nouveau), so a shader that
// fails here fails on the console. Every unique shader source of a program that compiled is
// written to OUT_DIR and listed in OUT_DIR/list.txt, so it can be checked with glslangValidator
// against the GLSL ES 1.00 specification. Failed combinations are listed in
// OUT_DIR/failures.txt.
//
// Built with -DHARNESS_DESKTOP (and without USE_GLES) the same generator produces the desktop
// "#version 120" shaders of the PC version and compiles them in a desktop GL context: a
// combination that fails there too is a generator limitation shared with the PC version (the
// game never produces it), not a GLES problem.
//
// usage: harness <random samples> [out dir]
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#ifdef HARNESS_DESKTOP
#include <GL/gl.h>
#include <GL/glext.h>
#else
#include <GLES2/gl2.h>
#endif
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "PR/gbi.h"
#include "pc/gfx/gfx_cc.h"
#include "pc/gfx/gfx_rendering_api.h"
#include "pc/gfx/gfx_pc.h"

extern struct GfxRenderingAPI gfx_opengl_api;

// ---- what gfx_opengl.c / gfx_cc.c need from the rest of the game ------------------------
unsigned int configFiltering = 2;
Color gVertexColor = { 255, 255, 255 };
int gShaderFlags[SHADER_FLAG_MAX];
f32 gShaderFlagValues[SHADER_FLAG_MAX];
static jmp_buf sFatalJmp;
static char sFatalMsg[2048];
void sys_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(sFatalMsg, sizeof sFatalMsg, fmt, ap);
    va_end(ap);
    longjmp(sFatalJmp, 1);
}
void gfx_pc_precomp_shader(uint32_t rgb1, uint32_t alpha1, uint32_t rgb2, uint32_t alpha2, uint32_t flags);

// ---- capture every shader source (linked with --wrap=glShaderSource) ---------------------
static const char *sOutDir;
static FILE *sList, *sFailList;
static unsigned sUnique, sFailures, sPrograms;
static uint64_t sSeen[1 << 16], sListed[1 << 16];
static uint64_t sLastHash[2];
static char sLastPath[2][512];

// Open-addressing set of 64-bit hashes; returns true when h was already present.
static bool set_insert(uint64_t *set, uint64_t h) {
    size_t slot = h & 0xffff;
    while (set[slot] && set[slot] != h) { slot = (slot + 1) & 0xffff; }
    if (set[slot]) { return true; }
    set[slot] = h;
    return false;
}

void __real_glShaderSource(GLuint, GLsizei, const GLchar *const *, const GLint *);
void __wrap_glShaderSource(GLuint sh, GLsizei n, const GLchar *const *src, const GLint *len) {
    GLint type = 0;
    glGetShaderiv(sh, GL_SHADER_TYPE, &type);
    size_t l = len ? (size_t)len[0] : strlen(src[0]);
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < l; i++) { h = (h ^ (unsigned char)src[0][i]) * 1099511628211ULL; }
    h ^= (uint64_t)type;
    if (h == 0) { h = 1; }
    int t = (type == GL_VERTEX_SHADER) ? 0 : 1;
    sLastHash[t] = h;
    snprintf(sLastPath[t], sizeof sLastPath[t], "%s/%016llx.%s", sOutDir ? sOutDir : ".",
             (unsigned long long)h, t == 0 ? "vert" : "frag");
    if (!set_insert(sSeen, h)) {
        sUnique++;
        if (sOutDir) {
            FILE *f = fopen(sLastPath[t], "wb");
            if (f) { fwrite(src[0], 1, l, f); fclose(f); }
        }
    }
    __real_glShaderSource(sh, n, src, len);
}

// ---- track the GL objects of each program so the test can free them (the game keeps a pool) --
static GLuint sObjects[8];
static int sObjectCount;
GLuint __real_glCreateShader(GLenum);
GLuint __wrap_glCreateShader(GLenum type) {
    GLuint id = __real_glCreateShader(type);
    if (sObjectCount < 8) { sObjects[sObjectCount++] = id; }
    return id;
}
GLuint __real_glCreateProgram(void);
GLuint __wrap_glCreateProgram(void) {
    GLuint id = __real_glCreateProgram();
    if (sObjectCount < 8) { sObjects[sObjectCount++] = id | 0x80000000u; }
    return id;
}
static void free_objects(void) {
    for (int i = 0; i < sObjectCount; i++) {
        if (sObjects[i] & 0x80000000u) { glDeleteProgram(sObjects[i] & 0x7fffffffu); }
        else { glDeleteShader(sObjects[i]); }
    }
    sObjectCount = 0;
}

// ---- mirror of gfx_pc.c: gfx_generate_cc (CombineMode -> shader commands) ----------------
static void generate_cc(struct ColorCombiner *cc) {
    uint8_t next = 0, input_number[CC_ENUM_MAX] = { 0 };
    for (int i = 0; i < SHADER_CMD_LENGTH; i++) {
        uint8_t c = cc->cm.all_values[i], s = SHADER_0;
        switch (c) {
            case CC_0: s = SHADER_0; break;
            case CC_1: s = SHADER_1; break;
            case CC_TEXEL0: s = SHADER_TEXEL0; break;
            case CC_TEXEL1: s = SHADER_TEXEL1; break;
            case CC_TEXEL0A: s = SHADER_TEXEL0A; break;
            case CC_TEXEL1A: s = SHADER_TEXEL1A; break;
            case CC_COMBINED: s = cc->cm.use_2cycle ? SHADER_COMBINED : SHADER_0; break;
            case CC_COMBINEDA: s = cc->cm.use_2cycle ? SHADER_COMBINEDA : SHADER_0; break;
            case CC_NOISE: s = SHADER_NOISE; break;
            case CC_PRIM: case CC_PRIMA: case CC_SHADE: case CC_SHADEA:
            case CC_ENV: case CC_ENVA: case CC_LOD:
                if (input_number[c] == 0) {
                    cc->shader_input_mapping[next] = c;
                    input_number[c] = SHADER_INPUT_1 + next;
                    next++;
                }
                s = input_number[c];
                break;
            default: s = SHADER_0; break;
        }
        cc->shader_commands[i] = s;
    }
}

static uint64_t sNextHash = 1;
static void try_mode(uint32_t rgb1, uint32_t alpha1, uint32_t rgb2, uint32_t alpha2, uint32_t flags) {
    struct ColorCombiner cc;
    memset(&cc, 0, sizeof cc);
    cc.cm.rgb1 = rgb1;
    cc.cm.alpha1 = alpha1;
    cc.cm.rgb2 = rgb2;
    cc.cm.alpha2 = alpha2;
    cc.cm.flags = flags;
    if (cc.cm.texture_edge) { cc.cm.use_alpha = 1; } // as gfx_sp_tri1 does
    generate_cc(&cc);
    cc.hash = sNextHash++;
    sPrograms++;
    free_objects();
    if (setjmp(sFatalJmp) == 0) {
        gfx_opengl_api.create_and_load_new_shader(&cc);
        for (int t = 0; t < 2; t++) {
            if (sList && !set_insert(sListed, sLastHash[t])) { fprintf(sList, "%s\n", sLastPath[t]); }
        }
    } else {
        sFailures++;
        if (sFailList) { fprintf(sFailList, "%u\n", sPrograms); }
        if (sFailures <= 3) {
            fprintf(stderr, "FAIL: %s (modes %08x %08x %08x %08x flags %02x)\n",
                    sFatalMsg, rgb1, alpha1, rgb2, alpha2, flags);
        }
    }
}

void gfx_pc_precomp_shader(uint32_t rgb1, uint32_t alpha1, uint32_t rgb2, uint32_t alpha2, uint32_t flags) {
    try_mode(rgb1, alpha1, rgb2, alpha2, flags);
    try_mode(rgb1, alpha1, rgb2, alpha2, flags | 0x40); // world_geometry
}

static uint32_t rng(void) {
    static uint32_t s = 0x12345678;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

int main(int argc, char **argv) {
    int samples = argc > 1 ? atoi(argv[1]) : 4000;
    sOutDir = argc > 2 ? argv[2] : NULL;
    if (sOutDir) {
        char path[512];
        snprintf(path, sizeof path, "%s/list.txt", sOutDir);
        sList = fopen(path, "w");
        snprintf(path, sizeof path, "%s/failures.txt", sOutDir);
        sFailList = fopen(path, "w");
    }

    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d, NULL, NULL)) { fprintf(stderr, "eglInitialize failed\n"); return 2; }
#ifdef HARNESS_DESKTOP
    EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
#else
    EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
#endif
    EGLConfig c;
    EGLint n;
    if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) { fprintf(stderr, "no EGL config\n"); return 2; }
    EGLint pa[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    EGLSurface s = eglCreatePbufferSurface(d, c, pa);
#ifdef HARNESS_DESKTOP
    eglBindAPI(EGL_OPENGL_API);
    EGLint xa[] = { EGL_NONE };
#else
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint xa[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
#endif
    EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
    if (!eglMakeCurrent(d, s, s, x)) { fprintf(stderr, "eglMakeCurrent failed\n"); return 2; }
    printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_SHADING_LANGUAGE_VERSION));

    gfx_cc_precomp();
    unsigned precomp = sPrograms, precompFail = sFailures;

    for (int i = 0; i < samples; i++) {
        uint32_t m[4];
        for (int cyc = 0; cyc < 2; cyc++) {
            m[cyc * 2 + 0] = color_comb_rgb(rng() % 16, rng() % 16, rng() % 32, rng() % 8, cyc);
            m[cyc * 2 + 1] = color_comb_alpha(rng() % 8, rng() % 8, rng() % 8, rng() % 8, cyc);
        }
        try_mode(m[0], m[1], m[2], m[3], (uint32_t)(i % 128));
    }

    free_objects();
    if (sList) { fclose(sList); }
    if (sFailList) { fclose(sFailList); }
    printf("precompiled combiners: %u programs, %u failed\n", precomp, precompFail);
    printf("random combiners:      %u programs, %u failed\n", sPrograms - precomp, sFailures - precompFail);
    printf("unique shader sources: %u\n", sUnique);
    // Exit status covers the combiners the game really uses; random combinations are judged
    // by comparing with the desktop variant (see the Makefile).
    return precompFail ? 1 : 0;
}
