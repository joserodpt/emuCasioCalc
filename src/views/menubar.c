/* The menu bar at the top of the main window: drop-down menus, buttons,
 * Ctrl shortcuts and the actions behind them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "casio_font.h"
#include "display.h"
#include "host.h"
#include "view.h"

typedef enum {
    A_NONE, A_SEPARATOR, A_OPEN, A_INFO, A_SCREENSHOT, A_RECORD, A_SAVE_ICON, A_QUIT, A_PAUSE, A_RESET,
    A_SEND, A_RECEIVE, A_AUTO_RELOAD, A_KEYPAD, A_LOAD_OS_DUMP,
    A_FONT_CLASSIC, A_FONT_SPLEEN, A_FONT_UNIFONT, A_FONT_CASIO, /* consecutive, as FONT_STYLE_* */
    A_ZOOM1, A_ZOOM2, A_ZOOM3, A_ZOOM4, A_ZOOM5, A_ZOOM6, /* consecutive */
    A_KEYS, A_ABOUT,
    A_MODEL_AUTO, A_MODEL_CG20, A_MODEL_CG50, A_MODEL_FX9860G2, A_MODEL_FX9750G3, /* consecutive, as ModelChoice */
    A_TIMING_REAL, A_TIMING_FAST, A_SOUND, A_PRODUCT_ID,
    A_FASTER, A_SLOWER, A_NORMAL_SPEED, A_CUSTOM_SPEED,
    A_BATTERY_FULL, A_BATTERY_HALF, A_BATTERY_LOW, A_BATTERY_EMPTY, /* consecutive, as BATTERY_LEVEL_CV */
    A_LANG_EN, A_LANG_ES, A_LANG_DE, A_LANG_FR, A_LANG_PT, A_LANG_ZH, /* consecutive, as LANG_* */
} Action;

typedef struct {
    const char *label, *shortcut;
    Action action;
} Item;

static const Item FILE_ITEMS[] = {
    {"Open add-in...", "Ctrl+O", A_OPEN},
    {"Add-in info...", "Ctrl+I", A_INFO},
    {"", "", A_SEPARATOR},
    {"Save screenshot", "Ctrl+S", A_SCREENSHOT},
    {"Record GIF", "Ctrl+G", A_RECORD},
    {"Save icon", "", A_SAVE_ICON},
    {"", "", A_SEPARATOR},
    {"Copy add-in to calculator...", "", A_SEND},
    {"Show calculator's screen (USB)", "", A_RECEIVE},
    {"Reload when the file changes", "", A_AUTO_RELOAD},
    {"", "", A_SEPARATOR},
    {"Load OS dump (Casio's fonts)...", "", A_LOAD_OS_DUMP},
    {"", "", A_SEPARATOR},
    {"Quit", "Ctrl+Q", A_QUIT},
};
static const Item EMU_ITEMS[] = {
    {"Pause", "Ctrl+P", A_PAUSE},
    {"Reset", "Ctrl+R", A_RESET},
    {"", "", A_SEPARATOR},
    {"Model: automatic", "", A_MODEL_AUTO},
    {"Model: fx-CG10/20", "", A_MODEL_CG20},
    {"Model: fx-CG50", "", A_MODEL_CG50},
    {"Model: fx-9860GII (.g1a)", "", A_MODEL_FX9860G2},
    {"Model: fx-9750GIII / Graph 35+E II (.g1a)", "", A_MODEL_FX9750G3},
    {"", "", A_SEPARATOR},
    {"Timing: realistic", "", A_TIMING_REAL},
    {"Timing: fast", "", A_TIMING_FAST},
    {"", "", A_SEPARATOR},
    {"Sound (from the link port)", "", A_SOUND},
    {"", "", A_SEPARATOR},
    {"Product ID...", "", A_PRODUCT_ID},
    {"", "", A_SEPARATOR},
    {"Speed: normal (100%)", "Ctrl+0", A_NORMAL_SPEED},
    {"Speed: custom...", "", A_CUSTOM_SPEED},
    {"", "", A_SEPARATOR},
    {"Battery: full (5.20 V)", "", A_BATTERY_FULL},
    {"Battery: half (4.80 V)", "", A_BATTERY_HALF},
    {"Battery: low (4.40 V)", "", A_BATTERY_LOW},
    {"Battery: empty (4.00 V)", "", A_BATTERY_EMPTY},
};
static const Item VIEW_ITEMS[] = {
    {"Keyboard", "Ctrl+K", A_KEYPAD},
    {"", "", A_SEPARATOR},
    {"Font: Classic", "", A_FONT_CLASSIC},
    {"Font: Spleen", "", A_FONT_SPLEEN},
    {"Font: Unifont", "", A_FONT_UNIFONT},
    {"Font: Casio (from the OS dump)", "", A_FONT_CASIO},
    {"", "", A_SEPARATOR},
    {"Zoom 1x", "Ctrl+1", A_ZOOM1},
    {"Zoom 2x", "Ctrl+2", A_ZOOM2},
    {"Zoom 3x", "Ctrl+3", A_ZOOM3},
    {"Zoom 4x", "Ctrl+4", A_ZOOM4},
    {"Zoom 5x", "Ctrl+5", A_ZOOM5},
    {"Zoom 6x", "Ctrl+6", A_ZOOM6},
};
/* The calculator's message language (System > Language on the calculator) */
static const Item LANGUAGE_ITEMS[] = {
    {"English", "", A_LANG_EN},
    {"Espanol (Spanish)", "", A_LANG_ES},
    {"Deutsch (German)", "", A_LANG_DE},
    {"Francais (French)", "", A_LANG_FR},
    {"Portugues (Portuguese)", "", A_LANG_PT},
    {"Chinese", "", A_LANG_ZH},
};
static const Item HELP_ITEMS[] = {
    {"Keyboard controls", "", A_KEYS},
    {"About", "", A_ABOUT},
};

/* Entries of the bar: drop-down menus, or buttons (no items) that run
 * their action directly. */
#define MENU(t, items) {t, items, (int)(sizeof items / sizeof items[0]), A_NONE}
static const struct {
    const char *title;
    const Item *items;
    int count;
    Action button;
} MENUS[] = {
    MENU("File", FILE_ITEMS),
    MENU("Emulation", EMU_ITEMS),
    MENU("View", VIEW_ITEMS),
    MENU("Language", LANGUAGE_ITEMS),
    MENU("Help", HELP_ITEMS),
    {"Info", NULL, 0, A_INFO},
};
#define MENU_COUNT ((int)(sizeof MENUS / sizeof MENUS[0]))

/* Speed steps of the toolbar slider: emulated time / real time, 0 = as
 * fast as possible. */
static const double SPEEDS[] = {0.1, 0.25, 0.5, 0.75, 1, 1.5, 2, 3, 4, 0};
#define SPEED_COUNT   ((int)(sizeof SPEEDS / sizeof SPEEDS[0]))
#define SPEED_NORMAL  4
#define SPEED_LABEL_X PAD                           /* "Speed" */
#define TRACK_X       (PAD + (int)tw("Speed") + 2 * PAD) /* slider track */
#define TRACK_W       (100 * TEXT_SCALE)
#define VALUE_X       (TRACK_X + TRACK_W + 2 * PAD) /* "100%" */

static bool dragging;        /* the speed slider's knob */

/* Width of menu-size text. */
static float tw(const char *s)
{
    return view_text_w(s, TEXT_SCALE);
}

static int open_menu = -1;   /* index of the dropped-down menu, -1 if none */
static int hover_item = -1;
static float mouse_x, mouse_y;

/* File > Open runs asynchronously; the dialog's callback may come from
 * another thread, so it hands the path over through an atomic flag. */
static char open_path[1024];
static SDL_AtomicInt open_ready;
static char dump_path[1024]; /* File > Load OS dump's choice */
static SDL_AtomicInt dump_ready;

/*---------------------------------------------------------------------------
 * Layout
 *-------------------------------------------------------------------------*/

static int title_x(int m)
{
    int x = 0;
    for (int i = 0; i < m; i++)
        x += (int)tw(MENUS[i].title) + 2 * PAD;
    return x;
}

static int title_w(int m)
{
    return (int)tw(MENUS[m].title) + 2 * PAD;
}

/* The File menu's items are toggles, shown with a check after the label;
 * the other menus' are choices, with a check column before them. */
static bool check_after(int m)
{
    return MENUS[m].items == FILE_ITEMS;
}

static int dropdown_w(int m)
{
    int w = 0;
    for (int i = 0; i < MENUS[m].count; i++) {
        int iw = (int)(tw(MENUS[m].items[i].label) + tw(MENUS[m].items[i].shortcut));
        if (iw > w)
            w = iw;
    }
    return w + 5 * PAD + 2 * CHAR_W; /* check mark (column or after the label) + gap */
}

static int title_at(float x, float y)
{
    if (y < 0 || y >= MENU_H)
        return -1;
    for (int m = 0; m < MENU_COUNT; m++)
        if (x >= title_x(m) && x < title_x(m) + title_w(m))
            return m;
    return -1;
}

static int item_at(float x, float y)
{
    if (open_menu < 0)
        return -1;
    int x0 = title_x(open_menu);
    if (x < x0 || x >= x0 + dropdown_w(open_menu) || y < MENU_H)
        return -1;
    int i = (int)(y - MENU_H - 1) / ITEM_H;
    if (i < 0 || i >= MENUS[open_menu].count || MENUS[open_menu].items[i].action == A_SEPARATOR)
        return -1;
    return i;
}

static bool checked(Action a)
{
    if (a >= A_ZOOM1 && a <= A_ZOOM6)
        return view_zoom() == (int)(a - A_ZOOM1) + 1;
    if (a >= A_MODEL_AUTO && a <= A_MODEL_FX9750G3)
        return view_model_choice == (ModelChoice)(a - A_MODEL_AUTO);
    if (a == A_NORMAL_SPEED || a == A_CUSTOM_SPEED)
        return view_show_speed == (a == A_CUSTOM_SPEED);
    if (a == A_TIMING_REAL || a == A_TIMING_FAST)
        return view_realistic == (a == A_TIMING_REAL);
    if (a == A_AUTO_RELOAD)
        return view_auto_reload;
    if (a == A_SOUND)
        return view_sound;
    if (a == A_KEYPAD)
        return view_show_keypad;
    if (a == A_RECORD)
        return recorder_active();
    if (a == A_RECEIVE)
        return receiver_active();
    if (a >= A_FONT_CLASSIC && a <= A_FONT_CASIO)
        return view_font == (int)(a - A_FONT_CLASSIC);
    if (a >= A_LANG_EN && a <= A_LANG_ZH)
        return view_language == (int)(a - A_LANG_EN);
    if (a >= A_BATTERY_FULL && a <= A_BATTERY_EMPTY)
        return view_battery_cv == BATTERY_LEVEL_CV[a - A_BATTERY_FULL];
    return a == A_PAUSE && view_paused;
}

/*---------------------------------------------------------------------------
 * Drawing
 *-------------------------------------------------------------------------*/

static void color(Uint8 r, Uint8 g, Uint8 b)
{
    SDL_SetRenderDrawColor(view_renderer, r, g, b, 255);
}

static void fill(float x, float y, float w, float h)
{
    SDL_FRect rect = {x, y, w, h};
    SDL_RenderFillRect(view_renderer, &rect);
}

static void text(float x, float y, const char *s)
{
    view_text(view_renderer, x, y, s, TEXT_SCALE);
}

/*
 * The status row under the bar, like the calculator's status bar: SHIFT and
 * ALPHA (yellow and red as on the keys, dim when off), the battery
 * (click it for the next level, Emulation > Battery to pick one) and the
 * add-in's status message.
 */
#define GAP (4 * TEXT_SCALE)

static int badge_w(const char *s)
{
    return (int)tw(s) + 10 * TEXT_SCALE;
}

/* text cut at its start ("...end") so it is at most maxw wide */
static const char *fit_end(const char *text, float maxw, int k, char *buf, size_t cap)
{
    if (view_text_w(text, k) <= maxw)
        return text;
    for (const char *s = text; *s; s++) {
        if (strlen(s) + 4 > cap)
            continue;
        buf[0] = buf[1] = buf[2] = '.';
        memcpy(buf + 3, s, strlen(s) + 1);
        if (view_text_w(buf, k) <= maxw)
            return buf;
    }
    return "";
}

static void badge(float x, const char *s, bool on, int r, int g, int b, bool light_text)
{
    float h = GLYPH_H + 6, y = STATUS_Y + (STATUS_H - h) / 2;
    SDL_FRect box = {x, y, (float)badge_w(s), h};
    if (on) {
        color(r, g, b);
        SDL_RenderFillRect(view_renderer, &box);
        color(light_text ? 255 : 0, light_text ? 255 : 0, light_text ? 255 : 0);
    } else {
        color(205, 205, 205);
        SDL_RenderRect(view_renderer, &box);
        color(175, 175, 175);
    }
    text(x + (badge_w(s) - tw(s)) / 2, STATUS_Y + (STATUS_H - GLYPH_H) / 2.0f, s);
}

static const char *const LEVEL_NAMES[BATTERY_LEVELS] = {"full", "half", "low", "empty"};

/* Index of the battery level nearest to the current voltage. */
static int battery_level(void)
{
    int best = 0;
    for (int i = 1; i < BATTERY_LEVELS; i++) {
        int d = BATTERY_LEVEL_CV[i] - view_battery_cv, b = BATTERY_LEVEL_CV[best] - view_battery_cv;
        if (d * d < b * b)
            best = i;
    }
    return best;
}

/* The status row, left to right: battery, SHIFT, ALPHA, message language,
 * the add-in's status message (its title). While the calculator screen
 * shows the OS status area, SHIFT, ALPHA and the message are left out:
 * the screen has them. */
static float battery_x(void)
{
    return (float)PAD;
}

static int battery_w(void)
{
    return 15 * TEXT_SCALE + GAP + (int)tw("5.20V (empty)"); /* icon, voltage and level */
}

static bool on_battery(float x, float y)
{
    return y >= STATUS_Y && y < BAR_H && x >= battery_x() - GAP && x < battery_x() + battery_w();
}

static void draw_status_row(int width)
{
    color(246, 246, 246);
    fill(0, STATUS_Y, (float)width, STATUS_H);
    color(200, 200, 200);
    fill(0, BAR_H - 1, (float)width, 1);
    float ty = STATUS_Y + (STATUS_H - GLYPH_H) / 2.0f;

    /* Battery: body, terminal, 3 bars as on the status bar, then the
     * voltage and level (click: the next level) */
    int k = TEXT_SCALE;
    float x = battery_x();
    float bh = 8.0f * k, by = STATUS_Y + (STATUS_H - bh) / 2;
    bool hot = open_menu < 0 && on_battery(mouse_x, mouse_y);
    color(hot ? 0 : 60, hot ? 90 : 60, hot ? 180 : 60);
    SDL_FRect body = {x, by, 13.0f * k, bh};
    SDL_RenderRect(view_renderer, &body);
    fill(x + 13.0f * k, by + 2.0f * k, 2.0f * k, bh - 4.0f * k);
    int bars = battery_bars(view_battery_cv);
    if (bars <= 1)
        color(200, 30, 30);
    else
        color(40, 160, 40);
    for (int i = 0; i < bars; i++)
        fill(x + (1.0f + 4.0f * i) * k, by + 1.0f * k, 3.0f * k, bh - 2.0f * k);
    char volts[32];
    snprintf(volts, sizeof volts, "%d.%02dV (%s)", view_battery_cv / 100, view_battery_cv % 100,
             LEVEL_NAMES[battery_level()]);
    color(0, 0, 0);
    text(x + 15 * k + GAP, ty, volts);

    /* SHIFT and ALPHA */
    x = battery_x() + battery_w() + 3 * GAP;
    if (!view_status_area_shown) {
        badge(x, "SHIFT", view_key_shift, 240, 190, 0, false);
        x += badge_w("SHIFT") + GAP;
        const char *alpha = view_key_alpha == 2 ? "ALPHA LOCK" : "ALPHA";
        badge(x, alpha, view_key_alpha != 0, 200, 30, 30, true);
        x += badge_w("ALPHA LOCK") + 3 * GAP; /* room for the longer one */
    }

    /* The message language */
    char lang[8];
    snprintf(lang, sizeof lang, "%s", LANG_CODES[view_language]);
    lang[0] = (char)(lang[0] - 'a' + 'A');
    lang[1] = (char)(lang[1] - 'a' + 'A');
    color(60, 60, 60);
    text(x, ty, lang);
    x += tw(lang) + 3 * GAP;

    /* The add-in's status message without the spaces add-ins pad it with,
     * cut at its end to the room left */
    const char *os = view_os_status;
    while (*os == ' ')
        os++;
    size_t len = strlen(os);
    while (len > 0 && os[len - 1] == ' ')
        len--;
    if (len && !view_status_area_shown) {
        char msg[80];
        size_t n = len;
        do
            snprintf(msg, sizeof msg, "%.*s%s", (int)n, os, n < len ? "..." : "");
        while (n > 0 && tw(msg) > (float)width - PAD - x && n--);
        color(70, 70, 70);
        if (n > 0)
            text(x, ty, msg);
    }
}

/* Status on the right: in the speed row next to the slider when it is
 * shown, else in the menu row after the titles. Smaller text, then cut, if
 * it doesn't fit. */
static void draw_status(int width, const char *right)
{
    int right_edge = width;
    int room = view_show_speed ? width - VALUE_X - 5 * CHAR_W - 2 * PAD
                               : right_edge - title_x(MENU_COUNT - 1) - title_w(MENU_COUNT - 1) - 2 * PAD;
    float row = view_show_speed ? MENU_H : 0, row_h = view_show_speed ? TOOL_H : MENU_H;
    int k = tw(right) <= room ? TEXT_SCALE : 1;
    char cut[400];
    const char *shown = fit_end(right, (float)room, k, cut, sizeof cut);
    if (!shown[0])
        return;
    bool alert = view_paused || recorder_active() || receiver_active();
    color(alert ? 170 : 60, alert ? 0 : 60, 0);
    view_text(view_renderer, (float)right_edge - PAD - view_text_w(shown, k), row + (row_h - 8.0f * k) / 2,
              shown, k);
}

static void draw_dropdown(void)
{
    int x0 = title_x(open_menu), dw = dropdown_w(open_menu);
    int dh = MENUS[open_menu].count * ITEM_H + 2;
    color(160, 160, 160);
    fill((float)x0, MENU_H, (float)dw, (float)dh);
    color(250, 250, 250);
    fill((float)x0 + 1, MENU_H + 1, (float)dw - 2, (float)dh - 2);
    for (int i = 0; i < MENUS[open_menu].count; i++) {
        const Item *it = &MENUS[open_menu].items[i];
        float y = (float)(MENU_H + 1 + i * ITEM_H);
        if (it->action == A_SEPARATOR) {
            color(210, 210, 210);
            fill((float)x0 + PAD, y + ITEM_H / 2.0f, (float)dw - 2 * PAD, 1);
            continue;
        }
        if (i == hover_item) {
            color(0, 120, 215);
            fill((float)x0 + 1, y, (float)dw - 2, ITEM_H);
            color(255, 255, 255);
        } else {
            color(0, 0, 0);
        }
        float ty = y + (ITEM_H - GLYPH_H) / 2.0f;
        bool after = check_after(open_menu);
        float lx = (float)(x0 + PAD + (after ? 0 : 2 * CHAR_W));
        if (checked(it->action)) { /* a check mark */
            float cx = after ? lx + tw(it->label) + CHAR_W : (float)x0 + PAD, cy = y + ITEM_H / 2.0f,
                  u = 2.0f * TEXT_SCALE;
            for (int t = 0; t < TEXT_SCALE + 1; t++) {
                SDL_RenderLine(view_renderer, cx + t * 0.5f, cy + t, cx + 2 * u, cy + 2 * u + t);
                SDL_RenderLine(view_renderer, cx + 2 * u, cy + 2 * u + t, cx + 5 * u, cy - 2.5f * u + t);
            }
        }
        text(lx, ty, it->label);
        if (i != hover_item)
            color(110, 110, 110);
        text((float)(x0 + dw - PAD) - tw(it->shortcut), ty, it->shortcut);
    }
}

double menubar_speed(void)
{
    return SPEEDS[view_speed];
}

void menubar_set_speed(double speed)
{
    int best = SPEED_NORMAL;
    for (int i = 0; i < SPEED_COUNT; i++) {
        double d = SPEEDS[i] - speed, b = SPEEDS[best] - speed;
        if (d * d < b * b)
            best = i;
    }
    view_speed = best;
    view_show_speed = best != SPEED_NORMAL; /* before the window exists: it is created with the row */
}

static void speed_label(char *out, size_t cap)
{
    if (SPEEDS[view_speed] == 0)
        snprintf(out, cap, "Max");
    else
        snprintf(out, cap, "%d%%", (int)(SPEEDS[view_speed] * 100 + 0.5));
}

static int knob_x(int index)
{
    return TRACK_X + index * TRACK_W / (SPEED_COUNT - 1);
}

/* Slider step nearest to window x. */
static int speed_at(float x)
{
    int i = (int)((x - TRACK_X) * (SPEED_COUNT - 1) / TRACK_W + 0.5f);
    return i < 0 ? 0 : i >= SPEED_COUNT ? SPEED_COUNT - 1 : i;
}

static bool on_slider(float x, float y)
{
    return view_show_speed && y >= MENU_H && y < MENU_H + TOOL_H && x >= TRACK_X - 2 * PAD &&
           x <= TRACK_X + TRACK_W + 2 * PAD;
}

/* The speed row under the menus (Emulation > Speed: custom): slider on
 * the left; the status goes on its right. */
static void draw_toolbar(int width)
{
    float mid = MENU_H + TOOL_H / 2.0f;
    color(232, 232, 232);
    fill(0, MENU_H, (float)width, TOOL_H);
    color(200, 200, 200);
    fill(0, MENU_H + TOOL_H - 1, (float)width, 1);

    color(0, 0, 0);
    text(SPEED_LABEL_X, mid - GLYPH_H / 2.0f, "Speed");
    /* track with a tick per step, longer at 100% */
    color(150, 150, 150);
    fill(TRACK_X, mid - 1, TRACK_W, 3);
    for (int i = 0; i < SPEED_COUNT; i++) {
        int h = i == SPEED_NORMAL ? 6 * TEXT_SCALE : 3 * TEXT_SCALE;
        fill((float)knob_x(i), mid - h, 1, (float)(2 * h));
    }
    float kw = 5.0f * TEXT_SCALE, kh = TOOL_H - 8.0f;
    if (dragging)
        color(0, 90, 180);
    else
        color(60, 110, 200);
    fill(knob_x(view_speed) - kw / 2, mid - kh / 2, kw, kh);
    char value[16];
    speed_label(value, sizeof value);
    color(0, 0, 0);
    text(VALUE_X, mid - GLYPH_H / 2.0f, value);

}

void menubar_draw(int width, const char *status)
{
    color(240, 240, 240);
    fill(0, 0, (float)width, MENU_H);
    color(200, 200, 200);
    fill(0, MENU_H - 1, (float)width, 1);
    for (int m = 0; m < MENU_COUNT; m++) {
        bool hot = m == open_menu || (open_menu < 0 && title_at(mouse_x, mouse_y) == m);
        if (MENUS[m].button) {
            SDL_FRect box = {(float)title_x(m) + 4, 3, (float)title_w(m) - 8, MENU_H - 7};
            color(hot ? 204 : 225, hot ? 228 : 225, hot ? 247 : 225);
            SDL_RenderFillRect(view_renderer, &box);
            color(170, 170, 170);
            SDL_RenderRect(view_renderer, &box);
        } else if (hot) {
            color(204, 228, 247);
            fill((float)title_x(m), 0, (float)title_w(m), MENU_H - 1);
        }
        color(0, 0, 0);
        text((float)(title_x(m) + PAD), (MENU_H - GLYPH_H) / 2.0f, MENUS[m].title);
    }
    if (view_show_speed)
        draw_toolbar(width);
    draw_status_row(width);
    char right[400], rec[32] = "";
    if (recorder_active()) {
        uint64_t s = recorder_elapsed_ms() / 1000;
        snprintf(rec, sizeof rec, "REC %d:%02d  ", (int)(s / 60), (int)(s % 60));
    }
    const char *mode = receiver_active() ? "CALCULATOR" : view_paused ? "PAUSED" : "";
    snprintf(right, sizeof right, "%s%s%s%s", rec, mode, mode[0] && status[0] ? "  " : "", status);
    if (right[0])
        draw_status(width, right);
    if (open_menu >= 0)
        draw_dropdown();
}

/*---------------------------------------------------------------------------
 * Actions
 *-------------------------------------------------------------------------*/

/* A file name with the time: <stem>-YYYYMMDD-HHMMSS.<ext> */
static void timestamped(char *out, size_t cap, const char *stem, const char *ext)
{
    time_t t = time(NULL);
    struct tm tm;
    host_localtime(t, &tm);
    char stamp[32];
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    snprintf(out, cap, "%s-%s.%s", stem, stamp, ext);
}

static void SDLCALL open_done(void *user, const char *const *files, int filter)
{
    (void)user; (void)filter;
    /* NULL: no dialog available; no entry or an empty one (some dialog
     * backends): cancelled */
    if (!files || !files[0] || !files[0][0])
        return;
    snprintf(open_path, sizeof open_path, "%s", files[0]);
    SDL_SetAtomicInt(&open_ready, 1);
}

static void SDLCALL dump_done(void *user, const char *const *files, int filter)
{
    (void)user; (void)filter;
    if (!files || !files[0] || !files[0][0])
        return;
    snprintf(dump_path, sizeof dump_path, "%s", files[0]);
    SDL_SetAtomicInt(&dump_ready, 1);
}

/* Reads Casio's fonts from the dump, switches to them and keeps the dump
 * for the next runs. */
static void load_os_dump(const char *path)
{
    char err[256], msg[1400];
    if (!casio_fonts_load_file(path, err, sizeof err)) {
        snprintf(msg, sizeof msg, "%s:\n%s", path, err);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Load OS dump", msg, view_window);
        return;
    }
    view_font = FONT_STYLE_CASIO;
    snprintf(msg, sizeof msg, "Casio's fonts from OS %s%s", casio_fonts_os_version(),
             view_keep_os_dump(path) ? "" : " (couldn't keep the dump for next time)");
    view_flash_status(msg);
}

void menubar_poll(void)
{
    send_addin_poll();
    if (SDL_GetAtomicInt(&dump_ready)) {
        SDL_SetAtomicInt(&dump_ready, 0);
        load_os_dump(dump_path);
    }
    if (SDL_GetAtomicInt(&open_ready)) {
        SDL_SetAtomicInt(&open_ready, 0);
        view_pending = CMD_OPEN;
    }
}

const char *menubar_open_path(void)
{
    return open_path;
}

static void message(const char *title, const char *body)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, body, view_window);
}

static void saved(bool ok, const char *path)
{
    if (ok) {
        char msg[300];
        snprintf(msg, sizeof msg, "Saved %s", path);
        view_flash_status(msg);
    }
}

/* Restarts the add-in; a reset also ends a pause. */
static void request_reset(void)
{
    view_pending = CMD_RESET;
    view_paused = false;
}

/* File > Record GIF: starts, or stops and saves. */
static void toggle_recording(void)
{
    char path[1024], msg[1100];
    uint64_t ms;
    if (recorder_active()) {
        bool ok = recorder_stop(path, sizeof path, &ms);
        if (ok)
            snprintf(msg, sizeof msg, "Saved %s (%.1f s)", path, (double)ms / 1000);
        else
            snprintf(msg, sizeof msg, "Could not write %s", path);
        printf("%s\n", msg);
        view_flash_status(msg);
        return;
    }
    timestamped(path, sizeof path, "recording", "gif");
    int w, h;
    const uint16_t *fb = view_last_frame(&w, &h);
    if (!recorder_start(path, fb, w, h)) {
        snprintf(msg, sizeof msg, "Could not create %s", path);
        view_flash_status(msg);
    }
}

/* The folder File > Open starts in: the running add-in's, else the last
 * one's. */
static const char *open_folder(char buf[HOST_PATH_MAX])
{
    if (view_app_path[0] && host_realpath(view_app_path, buf, HOST_PATH_MAX)) {
        buf[host_basename(buf) - buf] = '\0';
        return buf;
    }
    return settings_folder()[0] ? host_dialog_folder(settings_folder(), buf, HOST_PATH_MAX) : NULL;
}

static void run_action(Action a)
{
    static const SDL_DialogFileFilter FILTERS[] = {{"Casio add-ins (fx-CG, fx-9860G)", "g3a;g1a"},
                                                   {"All files", "*"}};
    static const SDL_DialogFileFilter DUMPS[] = {{"OS dumps", "bin"}, {"All files", "*"}};
    char path[256], folder[HOST_PATH_MAX];
    switch (a) {
    case A_OPEN:
        SDL_ShowOpenFileDialog(open_done, NULL, view_window, FILTERS, 2, open_folder(folder), false);
        break;
    case A_INFO:
        info_window_open();
        break;
    case A_SEND:
        send_addin_start();
        break;
    case A_RECEIVE:
        if (receiver_active())
            receiver_stop();
        else
            receiver_start();
        break;
    case A_AUTO_RELOAD:
        view_auto_reload = !view_auto_reload;
        break;
    case A_KEYPAD:
        view_show_keypad_panel(!view_show_keypad);
        break;
    case A_LOAD_OS_DUMP:
        SDL_ShowOpenFileDialog(dump_done, NULL, view_window, DUMPS, 2, NULL, false);
        break;
    case A_FONT_CASIO:
        if (!casio_fonts_loaded()) {
            message("Font: Casio",
                    "Casio's fonts are read from a dump of your calculator's OS, made with the "
                    "FirmDump add-in: load it with File > Load OS dump.");
            break;
        }
        /* fall through */
    case A_FONT_CLASSIC: case A_FONT_SPLEEN: case A_FONT_UNIFONT:
        view_font = (int)(a - A_FONT_CLASSIC);
        view_flash_status("Font changed: the add-in's next text uses it");
        break;
    case A_SCREENSHOT:
        timestamped(path, sizeof path, "screenshot", "bmp");
        saved(platform_save_screenshot(path), path);
        break;
    case A_RECORD:
        toggle_recording();
        break;
    case A_SAVE_ICON:
        if (!view_have_app || !view_app.has_icon) {
            view_flash_status("This add-in has no icon");
            break;
        }
        snprintf(path, sizeof path, "%s-icon.bmp", view_app.name[0] ? view_app.name : "addin");
        for (char *p = path; *p; p++)
            if (*p == '/' || *p == '\\' || *p == ' ')
                *p = '_';
#ifdef _WIN32 /* characters Windows file names can't have */
        for (char *p = path; *p; p++)
            if ((unsigned char)*p < 0x20 || strchr("<>:\"|?*", *p))
                *p = '_';
#endif
        saved(platform_save_bmp(path, view_app.icon, G3A_ICON_W, G3A_ICON_H), path);
        break;
    case A_QUIT: view_pending = CMD_QUIT; break;
    case A_PAUSE: view_paused = !view_paused; break;
    case A_RESET: request_reset(); break;
    case A_ZOOM1: case A_ZOOM2: case A_ZOOM3: case A_ZOOM4: case A_ZOOM5: case A_ZOOM6:
        view_set_scale((int)(a - A_ZOOM1) + 1);
        break;
    case A_KEYS:
        message("Keyboard controls",
                "Arrows: arrows\nEnter: EXE\nEsc: EXIT\nHome: MENU\nTab: SHIFT\nLeft Alt: ALPHA\n"
                "O: OPTN\nV: VARS\nBackspace: DEL\nDelete: AC/ON\nF1-F6: F1-F6\n"
                "0-9 . + - * / ( ) ,: the same keys\nE: x10^x\nU: (-)\n"
                "X: X,theta,T\nL: log\nN: ln\nS C T: sin cos tan\n"
                "F: a b/c\nD: F<>D\nA: ->\nQ: x^2\nP: ^\n\n"
                "In OS add-ins, SHIFT and ALPHA work as on the calculator\n"
                "(SHIFT then ALPHA locks ALPHA; the menu bar shows the mode).\n"
                "With ALPHA on, PC letters and space type those characters.");
        break;
    case A_ABOUT:
        about_window_open();
        break;
    case A_PRODUCT_ID:
        id_window_open();
        break;
    case A_MODEL_AUTO: case A_MODEL_CG20: case A_MODEL_CG50: case A_MODEL_FX9860G2: case A_MODEL_FX9750G3: {
        ModelChoice c = (ModelChoice)(a - A_MODEL_AUTO);
        if (c != view_model_choice) {
            view_model_choice = c;
            if (view_have_app)
                request_reset(); /* run it again on the new model */
        }
        break;
    }
    case A_FASTER: /* the shortcuts show the slider, so the change is visible */
        view_show_speed_row(true);
        if (view_speed < SPEED_COUNT - 1)
            view_speed++;
        break;
    case A_SLOWER:
        view_show_speed_row(true);
        if (view_speed > 0)
            view_speed--;
        break;
    case A_NORMAL_SPEED:
        view_speed = SPEED_NORMAL;
        view_show_speed_row(false);
        break;
    case A_CUSTOM_SPEED: view_show_speed_row(true); break;
    case A_TIMING_REAL: view_realistic = true; break;
    case A_TIMING_FAST: view_realistic = false; break;
    case A_SOUND: view_sound = !view_sound; break;
    case A_LANG_EN: case A_LANG_ES: case A_LANG_DE: case A_LANG_FR: case A_LANG_PT: case A_LANG_ZH:
        view_language = (int)(a - A_LANG_EN);
        info_window_refresh(); /* the icon shows the name in that language */
        break;
    case A_BATTERY_FULL: case A_BATTERY_HALF: case A_BATTERY_LOW: case A_BATTERY_EMPTY:
        view_battery_cv = BATTERY_LEVEL_CV[a - A_BATTERY_FULL];
        break;
    case A_NONE: case A_SEPARATOR: break;
    }
}

/* Ctrl+key shortcuts. */
static bool shortcut(SDL_Keycode k)
{
    static const struct { SDL_Keycode key; Action a; } SHORTCUTS[] = {
        {SDLK_O, A_OPEN}, {SDLK_I, A_INFO}, {SDLK_S, A_SCREENSHOT}, {SDLK_Q, A_QUIT}, {SDLK_P, A_PAUSE},
        {SDLK_R, A_RESET}, {SDLK_EQUALS, A_FASTER}, {SDLK_PLUS, A_FASTER}, {SDLK_MINUS, A_SLOWER},
        {SDLK_0, A_NORMAL_SPEED}, {SDLK_1, A_ZOOM1}, {SDLK_2, A_ZOOM2}, {SDLK_3, A_ZOOM3}, {SDLK_4, A_ZOOM4},
        {SDLK_5, A_ZOOM5}, {SDLK_6, A_ZOOM6}, {SDLK_K, A_KEYPAD}, {SDLK_G, A_RECORD},
    };
    for (size_t i = 0; i < sizeof SHORTCUTS / sizeof SHORTCUTS[0]; i++) {
        if (SHORTCUTS[i].key == k) {
            run_action(SHORTCUTS[i].a);
            return true;
        }
    }
    return false;
}

/*---------------------------------------------------------------------------
 * Events
 *-------------------------------------------------------------------------*/

static void click(float x, float y)
{
    if (open_menu < 0 && on_battery(x, y)) {
        view_battery_cv = BATTERY_LEVEL_CV[(battery_level() + 1) % BATTERY_LEVELS];
        view_redraw();
        return;
    }
    if (open_menu < 0 && on_slider(x, y)) {
        dragging = true;
        view_speed = speed_at(x);
        view_redraw();
        return;
    }
    int m = title_at(x, y);
    int i = item_at(x, y);
    Action a = A_NONE;
    if (m >= 0 && MENUS[m].button) {
        open_menu = -1;
        a = MENUS[m].button;
    } else if (m >= 0) {
        open_menu = open_menu == m ? -1 : m;
    } else if (i >= 0) {
        a = MENUS[open_menu].items[i].action;
        open_menu = -1;
    } else {
        open_menu = -1;
    }
    hover_item = -1;
    view_redraw();
    run_action(a);
    view_redraw();
}

bool menubar_event(const SDL_Event *e)
{
    switch (e->type) {
    case SDL_EVENT_MOUSE_MOTION:
        mouse_x = e->motion.x;
        mouse_y = e->motion.y;
        if (dragging)
            view_speed = speed_at(mouse_x);
        if (open_menu >= 0) {
            int m = title_at(mouse_x, mouse_y);
            if (m >= 0 && !MENUS[m].button)
                open_menu = m;
            hover_item = item_at(mouse_x, mouse_y);
        }
        view_redraw();
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        /* below the bars, with no menu open, clicks go on to the keypad */
        if (open_menu < 0 && e->button.y >= BAR_H)
            return false;
        if (e->button.button == SDL_BUTTON_LEFT)
            click(e->button.x, e->button.y);
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (!dragging)
            return false;
        dragging = false;
        view_redraw();
        return true;
    case SDL_EVENT_KEY_DOWN:
        if (e->key.repeat)
            return false;
        if (open_menu >= 0) { /* keys close the menu instead of reaching the calculator */
            open_menu = hover_item = -1;
            view_redraw();
            return true;
        }
        if ((e->key.mod & SDL_KMOD_CTRL) && shortcut(e->key.key)) {
            view_redraw();
            return true;
        }
        return false;
    }
    return false;
}
