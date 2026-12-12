// egltest: checks which window configurations the Switch EGL (Mesa) accepts.
//  1. SDL, the way the game creates its window (gfx_sdl.c), for several MSAA sample
//     counts, including a retry without MSAA after a failed MSAA attempt.
//  2. The game's anti-aliasing path (gfx_opengl.c, Switch): a triangle drawn into a 4x
//     multisample framebuffer object and resolved into the window, compared with the same
//     triangle drawn straight into the window: only the MSAA one has blended edge pixels.
//  3. Raw EGL: lists the configs and tries eglCreateWindowSurface on the default
//     NWindow with single-sample and multisample configs.
// Output: stdout and sdmc:/egltest.txt, last line "RESULT ...", plus the read-back images
// sdmc:/egltest_plain.ppm and sdmc:/egltest_msaa.ppm. (In Ryujinx 1.4.0 the read-back only
// covers the lower-left part of the window, the same for both images; the edge comparison
// still holds there.)
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <switch.h>
#include <SDL2/SDL.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif

static FILE *sLog;
static void out(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    if (sLog) { va_start(ap, fmt); vfprintf(sLog, fmt, ap); va_end(ap); fflush(sLog); }
}

// Returns 1 if a window + context could be created with the given sample count.
static int sdl_try(int msaa) {
    if (msaa > 0) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, msaa);
    } else {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_Window *w = SDL_CreateWindow("egltest", 0, 0, 1280, 720,
                                     SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN);
    if (!w) { out("sdl msaa=%d: window FAILED: %s\n", msaa, SDL_GetError()); SDL_ClearError(); return 0; }
    SDL_GLContext c = SDL_GL_CreateContext(w);
    if (!c) {
        out("sdl msaa=%d: window ok, context FAILED: %s\n", msaa, SDL_GetError()); SDL_ClearError();
        SDL_DestroyWindow(w);
        return 0;
    }
    GLint samples = -1, maxSamples = -1, sampleBuffers = -1;
    glGetIntegerv(GL_SAMPLES, &samples);
    glGetIntegerv(GL_SAMPLE_BUFFERS, &sampleBuffers);
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    glClearColor(0.2f, 0.4f, 0.8f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    SDL_GL_SwapWindow(w);
    out("sdl msaa=%d: window ok, context ok, GL_SAMPLE_BUFFERS=%d GL_SAMPLES=%d GL_MAX_SAMPLES=%d\n",
        msaa, sampleBuffers, samples, maxSamples);
    SDL_GL_DeleteContext(c);
    SDL_DestroyWindow(w);
    return 1;
}

#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#endif
#ifndef GL_DRAW_FRAMEBUFFER
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
typedef void (GL_APIENTRY *BlitFn)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef void (GL_APIENTRY *RbMsFn)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);

static GLuint make_program(void) {
    const char *vs = "attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    const char *fs = "precision mediump float; void main() { gl_FragColor = vec4(1.0, 1.0, 1.0, 1.0); }";
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(v, 1, &vs, NULL); glCompileShader(v);
    glShaderSource(f, 1, &fs, NULL); glCompileShader(f);
    GLuint prg = glCreateProgram();
    glAttachShader(prg, v); glAttachShader(prg, f);
    glBindAttribLocation(prg, 0, "p");
    glLinkProgram(prg);
    GLint ok = 0; glGetProgramiv(prg, GL_LINK_STATUS, &ok);
    return ok ? prg : 0;
}

// Draws a slanted white triangle on black into the bound framebuffer.
static void draw_triangle(GLuint prg, int w, int h) {
    static const float tri[] = { -0.9f, -0.8f, 0.85f, -0.6f, -0.2f, 0.9f };
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(prg);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// Reads the window back; returns the number of "edge" pixels (neither black nor white),
// or -1 if the triangle is missing.
static int count_edges(int w, int h, const char *ppmPath) {
    static unsigned char px[1920 * 1080 * 4];
    if (w * h * 4 > (int)sizeof(px)) { return -1; }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE *ppm = fopen(ppmPath, "wb"); // the read-back image, to look at
    if (ppm) {
        fprintf(ppm, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) {
            for (int x = 0; x < w; x++) { fwrite(&px[(y * w + x) * 4], 1, 3, ppm); }
        }
        fclose(ppm);
    }
    int edges = 0, white = 0;
    for (int i = 0; i < w * h; i++) {
        unsigned char r = px[i * 4];
        if (r == 255) { white++; } else if (r != 0) { edges++; }
    }
    out("    white %d, edge %d\n", white, edges);
    return white > 1000 ? edges : -1;
}

// Returns 1 if the MSAA framebuffer path produces anti-aliased edges and the plain path does not.
static int msaa_fbo_test(void) {
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_Window *win = SDL_CreateWindow("egltest", 0, 0, 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN);
    if (!win) { out("msaa-fbo: window failed: %s\n", SDL_GetError()); return 0; }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) { out("msaa-fbo: context failed: %s\n", SDL_GetError()); SDL_DestroyWindow(win); return 0; }
    int w = 0, h = 0;
    SDL_GetWindowSize(win, &w, &h);
    out("msaa-fbo: %s | %s | window %dx%d\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER), w, h);
    BlitFn blit = (BlitFn)SDL_GL_GetProcAddress("glBlitFramebuffer");
    RbMsFn rbms = (RbMsFn)SDL_GL_GetProcAddress("glRenderbufferStorageMultisample");
    GLuint prg = make_program();
    int result = 0;
    if (!blit || !rbms || !prg) {
        out("msaa-fbo: missing glBlitFramebuffer %p / glRenderbufferStorageMultisample %p / program %u\n", (void *)blit, (void *)rbms, prg);
        goto done;
    }

    out("  plain (straight into the window):\n");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    draw_triangle(prg, w, h);
    int plainEdges = count_edges(w, h, "sdmc:/egltest_plain.ppm");
    SDL_GL_SwapWindow(win);

    out("  4x MSAA framebuffer + resolve (game path):\n");
    GLuint color, depth, fbo;
    glGenRenderbuffers(1, &color); glBindRenderbuffer(GL_RENDERBUFFER, color);
    rbms(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);
    glGenRenderbuffers(1, &depth); glBindRenderbuffer(GL_RENDERBUFFER, depth);
    rbms(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, w, h);
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    GLint samples = 0; glGetIntegerv(GL_SAMPLES, &samples);
    out("    framebuffer status 0x%x, GL_SAMPLES %d, error 0x%x\n", status, samples, glGetError());
    if (status != GL_FRAMEBUFFER_COMPLETE) { goto done; }
    draw_triangle(prg, w, h);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    blit(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    out("    blit error 0x%x\n", glGetError());
    int msaaEdges = count_edges(w, h, "sdmc:/egltest_msaa.ppm");
    SDL_GL_SwapWindow(win);
    glDeleteFramebuffers(1, &fbo); glDeleteRenderbuffers(1, &color); glDeleteRenderbuffers(1, &depth);

    result = (plainEdges == 0 && msaaEdges > 0);
    out("msaa-fbo: plain edges %d, msaa edges %d -> %s\n", plainEdges, msaaEdges, result ? "anti-aliased" : "NOT anti-aliased");
done:
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    return result;
}

static void egl_raw(int *msaaSurfaceOk, int *plainSurfaceOk) {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d, NULL, NULL)) { out("egl: eglInitialize failed 0x%x\n", eglGetError()); return; }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint n = 0;
    eglGetConfigs(d, NULL, 0, &n);
    EGLConfig cfgs[512];
    if (n > 512) { n = 512; }
    eglGetConfigs(d, cfgs, n, &n);
    out("egl: %d configs\n", n);
    int withSamples = 0;
    for (int i = 0; i < n; i++) {
        EGLint id, r, g, b, a, dep, st, sb, s, surf, rend;
        eglGetConfigAttrib(d, cfgs[i], EGL_CONFIG_ID, &id);
        eglGetConfigAttrib(d, cfgs[i], EGL_RED_SIZE, &r);
        eglGetConfigAttrib(d, cfgs[i], EGL_GREEN_SIZE, &g);
        eglGetConfigAttrib(d, cfgs[i], EGL_BLUE_SIZE, &b);
        eglGetConfigAttrib(d, cfgs[i], EGL_ALPHA_SIZE, &a);
        eglGetConfigAttrib(d, cfgs[i], EGL_DEPTH_SIZE, &dep);
        eglGetConfigAttrib(d, cfgs[i], EGL_STENCIL_SIZE, &st);
        eglGetConfigAttrib(d, cfgs[i], EGL_SAMPLE_BUFFERS, &sb);
        eglGetConfigAttrib(d, cfgs[i], EGL_SAMPLES, &s);
        eglGetConfigAttrib(d, cfgs[i], EGL_SURFACE_TYPE, &surf);
        eglGetConfigAttrib(d, cfgs[i], EGL_RENDERABLE_TYPE, &rend);
        if (s > 0) { withSamples++; }
        out("  cfg %3d: rgba %d%d%d%d depth %2d stencil %d sb %d samples %2d surf 0x%x rend 0x%x\n",
            id, r, g, b, a, dep, st, sb, s, surf, rend);
    }
    out("egl: %d configs with samples > 0\n", withSamples);

    const int counts[] = { 0, 2, 4, 8, 16 };
    for (unsigned k = 0; k < sizeof(counts) / sizeof(counts[0]); k++) {
        EGLint attr[] = {
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
            EGL_SAMPLE_BUFFERS, counts[k] ? 1 : 0, EGL_SAMPLES, counts[k], EGL_NONE
        };
        EGLConfig cfg; EGLint got = 0;
        if (!eglChooseConfig(d, attr, &cfg, 1, &got) || got == 0) {
            out("egl samples=%d: no matching config (0x%x)\n", counts[k], eglGetError());
            continue;
        }
        EGLint id, s; eglGetConfigAttrib(d, cfg, EGL_CONFIG_ID, &id); eglGetConfigAttrib(d, cfg, EGL_SAMPLES, &s);
        EGLSurface surf = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)nwindowGetDefault(), NULL);
        if (surf == EGL_NO_SURFACE) {
            out("egl samples=%d: config %d (samples %d), eglCreateWindowSurface FAILED 0x%x\n", counts[k], id, s, eglGetError());
            continue;
        }
        out("egl samples=%d: config %d (samples %d), window surface ok\n", counts[k], id, s);
        if (counts[k] == 0) { *plainSurfaceOk = 1; } else { *msaaSurfaceOk = 1; }
        eglDestroySurface(d, surf);
    }
    eglTerminate(d);
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    sLog = fopen("sdmc:/egltest.txt", "w");
    out("egltest\n");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { out("SDL_Init failed: %s\n", SDL_GetError()); }

    // Same order as the game's fallback: a failing MSAA request, then without MSAA.
    int sdlMsaa4 = sdl_try(4);
    int sdlPlainAfterFail = sdl_try(0);
    int sdl2 = sdl_try(2), sdl8 = sdl_try(8), sdl16 = sdl_try(16);
    int sdlPlainEnd = sdl_try(0);
    int msaaFbo = msaa_fbo_test();
    SDL_Quit();

    int msaaSurfaceOk = 0, plainSurfaceOk = 0;
    egl_raw(&msaaSurfaceOk, &plainSurfaceOk);

    out("summary: sdl msaa2=%d msaa4=%d msaa8=%d msaa16=%d plain-after-failure=%d plain-end=%d msaa-fbo=%d egl-msaa-surface=%d egl-plain-surface=%d\n",
        sdl2, sdlMsaa4, sdl8, sdl16, sdlPlainAfterFail, sdlPlainEnd, msaaFbo, msaaSurfaceOk, plainSurfaceOk);
    out("RESULT %s\n", (sdlPlainAfterFail && sdlPlainEnd && plainSurfaceOk && msaaFbo)
        ? "PASS (no-MSAA window works, also after an MSAA failure; MSAA framebuffer path anti-aliases)" : "FAIL");
    if (sLog) { fclose(sLog); }
    return 0;
}
