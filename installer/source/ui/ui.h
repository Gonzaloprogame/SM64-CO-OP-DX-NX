#ifndef INSTALLER_UI_H
#define INSTALLER_UI_H

// Minimal immediate-mode drawing on top of SDL2 + SDL2_ttf, using the console's own
// system font (no font file is shipped). Fixed 1280x720 layout: SDL scales it to the
// screen in docked mode.

#include <stdbool.h>
#include <SDL2/SDL.h>

#define UI_W 1280
#define UI_H 720

typedef enum { FONT_SMALL, FONT_NORMAL, FONT_LARGE, FONT_COUNT } UiFont;
typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } UiAlign;

typedef struct { Uint8 r, g, b, a; } UiColor;

extern const UiColor COLOR_BG, COLOR_PANEL, COLOR_TEXT, COLOR_DIM, COLOR_ACCENT,
                     COLOR_OK, COLOR_WARN, COLOR_ERROR, COLOR_SELECTED;

bool ui_init(char *error, int errorSize);
void ui_shutdown(void);
void ui_begin_frame(void);
void ui_end_frame(void);

void ui_rect(int x, int y, int w, int h, UiColor c);
// Returns the text width in pixels.
int ui_text(int x, int y, UiFont font, UiColor c, UiAlign align, const char *text);
int ui_textf(int x, int y, UiFont font, UiColor c, UiAlign align, const char *fmt, ...)
    __attribute__((format(printf, 6, 7)));
// Word-wrapped text; returns the height used.
int ui_text_wrapped(int x, int y, int width, UiFont font, UiColor c, const char *text);
void ui_progress(int x, int y, int w, int h, float value);
// A round "button" glyph followed by a label, e.g. (A) Select. Returns the width used.
int ui_button_hint(int x, int y, const char *button, const char *label);

#endif
