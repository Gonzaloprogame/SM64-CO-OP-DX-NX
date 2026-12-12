#include "ui.h"

#define UI_FONT_FILE "romfs:/font/DejaVuSans.ttf"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL_ttf.h>
#include <switch.h>

const UiColor COLOR_BG       = { 0x16, 0x18, 0x24, 0xff };
const UiColor COLOR_PANEL    = { 0x22, 0x26, 0x38, 0xff };
const UiColor COLOR_TEXT     = { 0xee, 0xee, 0xf2, 0xff };
const UiColor COLOR_DIM      = { 0x9a, 0x9f, 0xb4, 0xff };
const UiColor COLOR_ACCENT   = { 0xe5, 0x39, 0x35, 0xff };
const UiColor COLOR_OK       = { 0x5c, 0xd6, 0x7a, 0xff };
const UiColor COLOR_WARN     = { 0xff, 0xc8, 0x3d, 0xff };
const UiColor COLOR_ERROR    = { 0xff, 0x6b, 0x6b, 0xff };
const UiColor COLOR_SELECTED = { 0x34, 0x3b, 0x58, 0xff };

static const int sFontSizes[FONT_COUNT] = { 22, 27, 40 };

static SDL_Window *sWindow;
static SDL_Renderer *sRenderer;
static TTF_Font *sFonts[FONT_COUNT];
static bool sPlUp;

// ------------------------------------------------------------------ text cache
// Rendering text with FreeType every frame is slow: keep the textures of recent strings.

#define CACHE_SIZE 96
#define CACHE_TEXT 256

typedef struct {
    char text[CACHE_TEXT];
    UiFont font;
    UiColor color;
    int wrap;
    SDL_Texture *tex;
    int w, h;
    Uint32 lastUsed;
} CacheEntry;

static CacheEntry sCache[CACHE_SIZE];
static Uint32 sFrame;

static CacheEntry *cache_get(const char *text, UiFont font, UiColor c, int wrap) {
    CacheEntry *victim = &sCache[0];
    for (int i = 0; i < CACHE_SIZE; i++) {
        CacheEntry *e = &sCache[i];
        if (e->tex && e->font == font && e->wrap == wrap && !memcmp(&e->color, &c, sizeof(c)) &&
            !strncmp(e->text, text, CACHE_TEXT - 1)) {
            e->lastUsed = sFrame;
            return e;
        }
        if (!e->tex || e->lastUsed < victim->lastUsed) { victim = e; }
    }

    if (victim->tex) { SDL_DestroyTexture(victim->tex); victim->tex = NULL; }
    SDL_Color sc = { c.r, c.g, c.b, c.a };
    SDL_Surface *s = wrap > 0 ? TTF_RenderUTF8_Blended_Wrapped(sFonts[font], text, sc, (Uint32)wrap)
                              : TTF_RenderUTF8_Blended(sFonts[font], text, sc);
    if (!s) { return NULL; }
    victim->tex = SDL_CreateTextureFromSurface(sRenderer, s);
    victim->w = s->w;
    victim->h = s->h;
    SDL_FreeSurface(s);
    if (!victim->tex) { return NULL; }
    snprintf(victim->text, sizeof(victim->text), "%s", text);
    victim->font = font;
    victim->color = c;
    victim->wrap = wrap;
    victim->lastUsed = sFrame;
    return victim;
}

// ------------------------------------------------------------------ setup

bool ui_init(char *error, int errorSize) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        snprintf(error, (size_t)errorSize, "SDL_Init: %s", SDL_GetError());
        return false;
    }
    sWindow = SDL_CreateWindow("sm64coopdx installer", 0, 0, UI_W, UI_H, SDL_WINDOW_FULLSCREEN);
    if (!sWindow) {
        snprintf(error, (size_t)errorSize, "SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }
    sRenderer = SDL_CreateRenderer(sWindow, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!sRenderer) {
        snprintf(error, (size_t)errorSize, "SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_RenderSetLogicalSize(sRenderer, UI_W, UI_H);
    SDL_SetRenderDrawBlendMode(sRenderer, SDL_BLENDMODE_BLEND);

    if (TTF_Init() != 0) {
        snprintf(error, (size_t)errorSize, "TTF_Init: %s", TTF_GetError());
        return false;
    }

    // Bundled font first (RomFS, DejaVu Sans): it does not depend on the pl service, which
    // emulators without the system firmware cannot provide. The system font is the fallback.
    bool bundled = true;
    for (int i = 0; i < FONT_COUNT && bundled; i++) {
        sFonts[i] = TTF_OpenFont(UI_FONT_FILE, sFontSizes[i]);
        if (!sFonts[i]) { bundled = false; }
    }
    if (bundled) { return true; }
    for (int i = 0; i < FONT_COUNT; i++) {
        if (sFonts[i]) { TTF_CloseFont(sFonts[i]); sFonts[i] = NULL; }
    }

    // The system font is shared memory owned by the OS: no font file needed.
    PlFontData font;
    if (R_FAILED(plInitialize(PlServiceType_User)) ||
        R_FAILED(plGetSharedFontByType(&font, PlSharedFontType_Standard))) {
        snprintf(error, (size_t)errorSize, "Could not load the installer font.");
        return false;
    }
    sPlUp = true;
    for (int i = 0; i < FONT_COUNT; i++) {
        SDL_RWops *rw = SDL_RWFromConstMem(font.address, (int)font.size);
        sFonts[i] = rw ? TTF_OpenFontRW(rw, 1, sFontSizes[i]) : NULL;
        if (!sFonts[i]) {
            snprintf(error, (size_t)errorSize, "TTF_OpenFont: %s", TTF_GetError());
            return false;
        }
    }
    return true;
}

void ui_shutdown(void) {
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (sCache[i].tex) { SDL_DestroyTexture(sCache[i].tex); sCache[i].tex = NULL; }
    }
    for (int i = 0; i < FONT_COUNT; i++) {
        if (sFonts[i]) { TTF_CloseFont(sFonts[i]); sFonts[i] = NULL; }
    }
    if (TTF_WasInit()) { TTF_Quit(); }
    if (sPlUp) { plExit(); sPlUp = false; }
    if (sRenderer) { SDL_DestroyRenderer(sRenderer); sRenderer = NULL; }
    if (sWindow) { SDL_DestroyWindow(sWindow); sWindow = NULL; }
    SDL_Quit();
}

void ui_begin_frame(void) {
    sFrame++;
    SDL_SetRenderDrawColor(sRenderer, COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, 0xff);
    SDL_RenderClear(sRenderer);
}

void ui_end_frame(void) {
    SDL_RenderPresent(sRenderer);
}

// ------------------------------------------------------------------ drawing

void ui_rect(int x, int y, int w, int h, UiColor c) {
    SDL_SetRenderDrawColor(sRenderer, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(sRenderer, &r);
}

int ui_text(int x, int y, UiFont font, UiColor c, UiAlign align, const char *text) {
    if (!text || !text[0]) { return 0; }
    CacheEntry *e = cache_get(text, font, c, 0);
    if (!e) { return 0; }
    SDL_Rect dst = { x, y, e->w, e->h };
    if (align == ALIGN_CENTER) { dst.x -= e->w / 2; }
    if (align == ALIGN_RIGHT) { dst.x -= e->w; }
    SDL_RenderCopy(sRenderer, e->tex, NULL, &dst);
    return e->w;
}

int ui_textf(int x, int y, UiFont font, UiColor c, UiAlign align, const char *fmt, ...) {
    char buf[CACHE_TEXT];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return ui_text(x, y, font, c, align, buf);
}

int ui_text_wrapped(int x, int y, int width, UiFont font, UiColor c, const char *text) {
    if (!text || !text[0]) { return 0; }
    CacheEntry *e = cache_get(text, font, c, width);
    if (!e) { return 0; }
    SDL_Rect dst = { x, y, e->w, e->h };
    SDL_RenderCopy(sRenderer, e->tex, NULL, &dst);
    return e->h;
}

void ui_progress(int x, int y, int w, int h, float value) {
    if (value < 0.f) { value = 0.f; }
    if (value > 1.f) { value = 1.f; }
    ui_rect(x, y, w, h, COLOR_PANEL);
    ui_rect(x, y, (int)((float)w * value), h, COLOR_ACCENT);
}

int ui_button_hint(int x, int y, const char *button, const char *label) {
    const int size = 34;
    ui_rect(x, y, size, size, COLOR_TEXT);
    ui_text(x + size / 2, y + 2, FONT_SMALL, COLOR_BG, ALIGN_CENTER, button);
    int w = ui_text(x + size + 10, y + 2, FONT_SMALL, COLOR_TEXT, ALIGN_LEFT, label);
    return size + 10 + w + 32;
}
