#include <kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "client.h"
#include "loader.h"

enum {
    X_SWI = 0x20000,
    OS_MODULE = 0x1e,
    OS_CLI = 5,
    OS_SWI_NUMBER = 0x39,
    OS_SCREEN_MODE = 0x65,
    OS_READ_VDU = 0x31,
    OS_MONOTONIC = 0x42,
    WIMP_INITIALISE = 0x400c0,
    WIMP_CREATE_WINDOW = 0x400c1,
    WIMP_CREATE_ICON = 0x400c2,
    WIMP_DELETE_WINDOW = 0x400c3,
    WIMP_OPEN_WINDOW = 0x400c5,
    WIMP_CLOSE_WINDOW = 0x400c6,
    WIMP_POLL = 0x400c7,
    WIMP_GET_WINDOW_STATE = 0x400cb,
    WIMP_SET_ICON_STATE = 0x400cd,
    WIMP_GET_ICON_STATE = 0x400ce,
    WIMP_GET_POINTER = 0x400cf,
    WIMP_SET_CARET = 0x400d2,
    WIMP_PROCESS_KEY = 0x400dc,
    WIMP_START_TASK = 0x400de,
    WIMP_CLOSE_DOWN = 0x400dd,
    WIMP_REPORT_ERROR = 0x400df,
    WIMP_POLL_IDLE = 0x400e1,
    WIMP_SET_MODE = 0x400e3,
    WIMP_SEND_MESSAGE = 0x400e7,
    WIMP_CREATE_MENU = 0x400d4,
    MESSAGE_MENUS_DELETED = 0x400c9,
    MESSAGE_HELP_REQUEST = 0x502,
    MESSAGE_HELP_REPLY = 0x503,
    DESKTOP_TASK = 0x4b534154,
    MODE_WORDS = 32,
    EXTRA_COLUMNS = 512,
    FULL_COLUMNS = 1920,
    FULL_ROWS = 1080,
    CAPTURE_ROWS_PER_POLL = 48,
    SNAPSHOT_IDLE_INTERVAL = 5, /* Centiseconds between idle capture starts. */
    SNAPSHOT_MOTION_HOLD = 25,
    SNAPSHOT_QUIET_AFTER = 100,
    SNAPSHOT_QUIET_INTERVAL = 8,
    MODE_WORD_XRGB = 1 << 14
};

typedef struct {
    unsigned width, height, depth, pitch, bytes, total_bytes, flags, xeig, yeig;
    uintptr_t draw, display;
} Screen;

static FILE *log_file;

enum { COLOUR, RESOLUTION, DIRECTION, ICONBAR, CHOICE_FIELDS, MAX_CHOICES = 7, ROOT_MENU = -1, NO_MENU = -2 };
enum { MENU_INFO, MENU_HELP, MENU_CHOICES, MENU_QUIT, MENU_ITEMS };
enum { CHOICE_DEFAULT, CHOICE_CANCEL, CHOICE_SAVE, CHOICE_SET, CHOICE_ACTIONS };
static const unsigned default_choices[CHOICE_FIELDS] = {0};
static const char *const choice_labels[] = {"HDMI1 colour order", "Desktop resolution", "Extend", "Iconbar"};
static const char *const choice_values[][MAX_CHOICES] = {
    {"RGB", "BRG"}, {"1920 x 1080", "1440 x 900", "1280 x 1024", "1280 x 720", "1024 x 768",
                     "1920 x 1200", "2048 x 1152"},
    {"Right", "Left"}, {"Primary screen", "Both screens"}
};
static const unsigned choice_modes[][2] = {
    {1920, 1080}, {1440, 900}, {1280, 1024}, {1280, 720}, {1024, 768},
    {1920, 1200}, {2048, 1152}
};

static unsigned menu_choice_index(unsigned field, unsigned row)
{
    /* Keep the original resolution indices for Choices files. */
    static const unsigned resolution_order[] = {6, 5, 0, 1, 2, 3, 4};

    return field == RESOLUTION ? resolution_order[row] : row;
}

static int needs_large_viewport(unsigned width, unsigned height)
{
    return width > FULL_COLUMNS || height > FULL_ROWS;
}

typedef struct {
    int icon, quit, menu, menu_handle, menu_x, menu_y, restore_failed, apply, trial_choices, save_settings;
    int info, choices, primary_right, actions[CHOICE_ACTIONS], values[CHOICE_FIELDS], arrows[CHOICE_FIELDS];
    unsigned selected[CHOICE_FIELDS], pending[CHOICE_FIELDS];
    char value_text[CHOICE_FIELDS][16];
    const char *directory;
    const char *failure;
} ScreenExt;

static void log_error(const char *operation, const _kernel_oserror *error)
{
    if (error && log_file)
        fprintf(log_file, "%s failed: %s\n", operation, error->errmess);
}

static int resolve_swi(const char *name)
{
    _kernel_swi_regs r = {{0}};
    r.r[1] = (int)name;
    if (_kernel_swi(OS_SWI_NUMBER | X_SWI, &r, &r))
        return 0;
    return r.r[0] | X_SWI;
}

static unsigned now(void)
{
    _kernel_swi_regs r = {{0}};
    _kernel_swi(OS_MONOTONIC | X_SWI, &r, &r);
    return (unsigned)r.r[0];
}

static int read_screen(Screen *screen)
{
    static const int vars[] = {11, 12, 9, 6, 7, 0, 148, 149, 4, 5, 150, -1};
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    unsigned result[11];

    r.r[0] = (int)vars;
    r.r[1] = (int)result;
    error = _kernel_swi(OS_READ_VDU | X_SWI, &r, &r);
    if (error) {
        log_error("Read VDU geometry", error);
        return 0;
    }
    screen->width = result[0] + 1u;
    screen->height = result[1] + 1u;
    screen->depth = result[2];
    screen->pitch = result[3];
    screen->bytes = result[4];
    screen->flags = result[5];
    screen->draw = result[6];
    screen->display = result[7];
    screen->xeig = result[8];
    screen->yeig = result[9];
    screen->total_bytes = result[10];
    return screen->depth == 5 && screen->width >= 640 && screen->width <= 4096 &&
           screen->height >= 480 && screen->height <= 1440 &&
           screen->pitch >= screen->width * 4u && screen->pitch <= 16384 &&
           screen->bytes >= (size_t)screen->pitch * screen->height &&
           screen->draw && screen->draw == screen->display &&
           screen->xeig <= 3 && screen->yeig <= 3;
}

static int has_lab_module(const char *name, const char *identity)
{
    _kernel_swi_regs r = {{0}};
    const uint32_t *header;
    r.r[0] = 18; /* OS_Module: look up a loaded module. */
    r.r[1] = (int)name;
    if (_kernel_swi(OS_MODULE | X_SWI, &r, &r) || !r.r[3])
        return 0;
    header = (const uint32_t *)r.r[3];
    if (header[5] < 24 || header[5] > 4096)
        return 0;
    return strstr((const char *)header + header[5], identity) != NULL;
}

static int read_selector(int mode[MODE_WORDS])
{
    _kernel_swi_regs r = {{0}};
    const int *live;
    size_t i;

    r.r[0] = 1;
    if (_kernel_swi(OS_SCREEN_MODE | X_SWI, &r, &r) ||
        (unsigned)r.r[1] < 256 || (r.r[1] & 3))
        return 0;
    live = (const int *)r.r[1];
    if ((live[0] & 255) != 1)
        return 0;
    memcpy(mode, live, 5 * sizeof(*mode));
    for (i = 5; i + 1 < MODE_WORDS; i += 2) {
        mode[i] = live[i];
        if (mode[i] == -1)
            return 1;
        mode[i + 1] = live[i + 1];
    }
    return 0;
}

static int extended_selector(const Screen *screen, unsigned columns, const int old_mode[MODE_WORDS],
                             int candidate[MODE_WORDS])
{
    unsigned wide = screen->width + columns;
    size_t i, next = 5;

    if (wide > 4096 || old_mode[1] != (int)screen->width ||
        old_mode[2] != (int)screen->height || old_mode[3] != (int)screen->depth)
        return 0;
    memcpy(candidate, old_mode, 5 * sizeof(*candidate));
    for (i = 5; i + 1 < MODE_WORDS && old_mode[i] != -1; i += 2) {
        int variable = old_mode[i];
        if (variable == 1 || variable == 6 || variable == 11)
            continue;
        if (next + 8 >= MODE_WORDS)
            return 0;
        candidate[next++] = variable;
        candidate[next++] = old_mode[i + 1];
    }
    candidate[next++] = 1;
    candidate[next++] = (int)(wide / 8u - 1u);
    candidate[next++] = 6;
    candidate[next++] = (int)(wide * 4u);
    candidate[next++] = 11;
    candidate[next++] = (int)(wide - 1u);
    candidate[next] = -1;
    return 1;
}

static int check_mode(int candidate[MODE_WORDS])
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int carry = -1;
    int swi = resolve_swi("OS_CheckModeValid");

    if (!swi)
        return 0;
    r.r[0] = (int)candidate;
    error = _kernel_swi_c(swi, &r, &r, &carry);
    log_error("Check VDU mode", error);
    return !error && !carry;
}

static int check_choice_mode(const Screen *screen, int mode[MODE_WORDS])
{
    int wide[MODE_WORDS];

    return check_mode(mode) && extended_selector(screen, screen->width, mode, wide) && check_mode(wide);
}

static int choose_resolution_mode(unsigned resolution, const int *current, int mode[MODE_WORDS])
{
    unsigned width = choice_modes[resolution][0], height = choice_modes[resolution][1];
    Screen screen = {width, height, 5, 0};
    const int preferred[MODE_WORDS] = {1, (int)width, (int)height, 5, 60, 4, 1, 5, 1, -1};

    if (current && current[1] == (int)width && current[2] == (int)height && current[3] == 5) {
        memcpy(mode, current, sizeof(preferred));
        return check_choice_mode(&screen, mode);
    }
    memcpy(mode, preferred, sizeof(preferred));
    if (check_choice_mode(&screen, mode))
        return 1;
    mode[4] = -1; /* Ask RISC OS for the highest rate offered by the active monitor settings. */
    return check_choice_mode(&screen, mode);
}

static void load_choices(ScreenExt *app)
{
    char path[512];
    unsigned colour, resolution, direction, iconbar = 0;
    FILE *file;

    memcpy(app->selected, default_choices, sizeof(app->selected));
    file = fopen("Choices:ScreenExt", "r");
    if (!file)
        file = fopen("Choices:ScreenExtOld", "r");
    /* Read the application-local file written by ScreenExt 0.2 if needed. */
    if (!file && snprintf(path, sizeof(path), "%s.Choices", app->directory) < (int)sizeof(path))
        file = fopen(path, "r");
    if (!file)
        return;
    if (fscanf(file, "ScreenExt1 %u %u %u %u", &colour, &resolution, &direction, &iconbar) >= 3 &&
        colour < 2 && resolution < MAX_CHOICES && direction < 2) {
        app->selected[COLOUR] = colour;
        app->selected[RESOLUTION] = resolution;
        app->selected[DIRECTION] = direction;
        app->selected[ICONBAR] = iconbar == 1;
    }
    fclose(file);
}

static int save_choices(const ScreenExt *app)
{
    static const char path[] = "<Choices$Write>.ScreenExt";
    static const char next[] = "<Choices$Write>.ScreenExtNew";
    static const char backup[] = "<Choices$Write>.ScreenExtOld";
    FILE *file;
    int written, saved;

    file = fopen(next, "w");
    if (!file)
        return 0;
    written = fprintf(file, "ScreenExt1 %u %u %u %u\n", app->selected[COLOUR],
                      app->selected[RESOLUTION], app->selected[DIRECTION], app->selected[ICONBAR]) > 0;
    if (fclose(file) || !written) {
        remove(next);
        return 0;
    }
    remove(backup);
    saved = rename(path, backup) == 0;
    if (rename(next, path)) {
        if (saved)
            rename(backup, path);
        remove(next);
        return 0;
    }
    if (saved)
        remove(backup);
    return 1;
}

static int select_mode(int mode[MODE_WORDS])
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;

    r.r[0] = (int)mode;
    error = _kernel_swi(WIMP_SET_MODE | X_SWI, &r, &r);
    log_error("Select desktop VDU mode", error);
    return !error;
}

typedef enum { POLL_FAILED, POLL_QUIT, POLL_READY, POLL_TOGGLE, POLL_APPLY } PollResult;

enum { CHOICES_WIDTH = 592, CHOICES_HEIGHT = 344, MENU_ROW_HEIGHT = 44, MENU_INDIRECT_TITLE = 1 << 8 };

static void ext_error(const char *message);

static int wimp_block(int swi, void *block)
{
    _kernel_swi_regs r = {{0}};

    r.r[1] = (int)block;
    if (_kernel_swi(swi | X_SWI, &r, &r))
        return -1;
    return swi == WIMP_CREATE_WINDOW || swi == WIMP_CREATE_ICON ? r.r[0] : 0;
}

static int ext_window(const char *title, int width, int height, unsigned flags)
{
    /* Keep the native grey title even while Choices owns the caret. */
    static const unsigned char colours[] = {7, 2, 7, 1, 3, 1, 2, 0};
    int def[22] = {0};

    def[2] = width; def[3] = height; def[6] = -1;
    def[7] = (int)flags;
    memcpy(def + 8, colours, sizeof(colours));
    def[11] = -height; def[12] = width; def[14] = 0x10d;
    def[16] = 1; def[18] = (int)title; def[19] = -1; def[20] = (int)strlen(title) + 1;
    return wimp_block(WIMP_CREATE_WINDOW, def);
}

static int ext_icon(int window, int x, int y, int width, int height, unsigned flags,
                    const char *text, const char *validation, int capacity)
{
    int block[9] = {window, x, y, x + width, y + height, (int)flags,
                    (int)text, validation ? (int)validation : -1,
                    capacity ? capacity : (int)strlen(text) + 1};

    return wimp_block(WIMP_CREATE_ICON, block);
}

static int ext_info(void)
{
    static const char title[] = "About this program";
    static const char *const labels[] = {"Name", "Purpose", "Author", "Version"};
    static const char *const values[] = {
        "ScreenExt", "Extend the desktop to HDMI1", "ScreenExt project", "0.5.12 (01-Jan-2027)"
    };
    int def[22] = {0};
    int window;

    /* Use the same Wimp window and row geometry as the OvConvert Info box. */
    def[0] = 100; def[1] = 180; def[2] = 740; def[3] = 428;
    def[6] = -1; def[7] = (int)0x84000012u;
    memcpy(def + 8, "\007\002\007\001\003\001\014\000", 8);
    def[11] = -248; def[12] = 640;
    def[14] = 0x119; def[15] = 3 << 12; def[16] = 1;
    def[17] = (160 << 16) | 320;
    def[18] = (int)title; def[19] = -1; def[20] = sizeof(title);

    window = wimp_block(WIMP_CREATE_WINDOW, def);
    if (window < 0)
        return -1;
    for (unsigned i = 0; i < sizeof(labels) / sizeof(*labels); ++i) {
        int y = -60 - (int)i * 56;

        if (ext_icon(window, 16, y, 128, 48, 0x17000311u, labels[i], NULL, 0) < 0 ||
            ext_icon(window, 152, y, 472, 48, 0x1700013du, values[i], "R2", 0) < 0) {
            wimp_block(WIMP_DELETE_WINDOW, &window);
            return -1;
        }
    }
    return window;
}

static void ext_choice_focus(const ScreenExt *app)
{
    _kernel_swi_regs r = {{0}};

    r.r[0] = app->choices;
    r.r[1] = -1;
    r.r[4] = 1 << 25; /* Invisible caret for Return and Escape. */
    r.r[5] = -1;
    _kernel_swi(WIMP_SET_CARET | X_SWI, &r, &r);
}

static void ext_choice_update(ScreenExt *app, unsigned field)
{
    int icon[4] = {app->choices, app->values[field], 0, 0};

    strcpy(app->value_text[field], choice_values[field][app->pending[field]]);
    wimp_block(WIMP_SET_ICON_STATE, icon);
}

static void ext_choice_reset(ScreenExt *app, const unsigned values[CHOICE_FIELDS])
{
    memcpy(app->pending, values, sizeof(app->pending));
    for (unsigned i = 0; i < CHOICE_FIELDS; ++i)
        ext_choice_update(app, i);
}

static int ext_choice_position(const ScreenExt *app, int state[9])
{
    int bar[9] = {-2};

    if (wimp_block(WIMP_GET_WINDOW_STATE, bar) < 0)
        return 0;
    state[3] = (app->primary_right ? app->primary_right : bar[3]) - 8;
    state[1] = state[3] - CHOICES_WIDTH;
    state[2] = bar[4] + 8;
    state[4] = state[2] + CHOICES_HEIGHT;
    return 1;
}

static void ext_reanchor_choices(const ScreenExt *app)
{
    int state[9] = {app->choices};

    if (app->choices >= 0 && wimp_block(WIMP_GET_WINDOW_STATE, state) >= 0 &&
        (state[8] & (1 << 16)) && ext_choice_position(app, state))
        wimp_block(WIMP_OPEN_WINDOW, state);
}

static int ext_choices(ScreenExt *app)
{
    static const char *const labels[CHOICE_ACTIONS] = {"Default", "Cancel", "Save", "Set"};
    int state[9] = {0};

    if (app->choices < 0) {
        int window = ext_window("ScreenExt choices", CHOICES_WIDTH, CHOICES_HEIGHT, 0x84002012u);

        if (window < 0)
            return 0;
        app->choices = window;
        for (unsigned i = 0; i < CHOICE_FIELDS; ++i) {
            int y = -64 - (int)i * 60;

            if (ext_icon(window, 16, y + 8, 248, 36, 0x07000311, choice_labels[i], NULL, 0) < 0)
                goto failed;
            app->values[i] = ext_icon(window, 280, y, 240, 52, 0x1700013d,
                                      app->value_text[i], "R2", sizeof(app->value_text[i]));
            app->arrows[i] = ext_icon(window, 528, y + 4, 44, 44, 0x0700311b, "", "R5;Sgright,pgright", 0);
            if (app->values[i] < 0 || app->arrows[i] < 0)
                goto failed;
        }
        for (unsigned i = 0; i < CHOICE_ACTIONS; ++i) {
            int is_default = i == CHOICE_SET;

            app->actions[i] = ext_icon(window, 16 + (int)i * 144, -CHOICES_HEIGHT + (is_default ? 16 : 24),
                                       128, is_default ? 68 : 52, 0x1700313d, labels[i],
                                       is_default ? "R6,3" : "R5,3", 0);
            if (app->actions[i] < 0)
                goto failed;
        }
    }
    state[0] = app->choices;
    if (wimp_block(WIMP_GET_WINDOW_STATE, state) < 0)
        return 0;
    if (!(state[8] & (1 << 16))) {
        ext_choice_reset(app, app->selected);
        if (!ext_choice_position(app, state))
            return 0;
    }
    state[7] = -1;
    if (wimp_block(WIMP_OPEN_WINDOW, state) < 0)
        return 0;
    ext_choice_focus(app);
    return 1;

failed:
    wimp_block(WIMP_DELETE_WINDOW, &app->choices);
    app->choices = -1;
    return 0;
}

static void ext_menu(ScreenExt *app, int kind, int x, int y)
{
    typedef struct {
        int flags, submenu, icon_flags;
        char text[12];
    } Item;
    static struct {
        char title[12];
        unsigned char colours[4];
        int width, height, gap;
        Item items[MAX_CHOICES];
    } root = {"ScreenExt", {7, 2, 7, 0}, 208, MENU_ROW_HEIGHT, 0,
              {{0, -1, 0x07000021, "Info"}, {0, -1, 0x07000021, "Help..."},
               {2, -1, 0x07000021, "Choices..."}, {0x80, -1, 0x07000021, "Quit"}}},
      choices = {"", {7, 2, 7, 0}, 208, MENU_ROW_HEIGHT, 0, {{0}}};
    _kernel_swi_regs r = {{0}};

    if (kind == ROOT_MENU) {
        if (app->info < 0)
            app->info = ext_info();
        root.items[MENU_INFO].submenu = app->info;
        r.r[1] = (int)&root;
    } else {
        int check_resolutions = kind == RESOLUTION && has_lab_module("BCMVideo", "snapshot direct choices");
        int large_viewports = check_resolutions && has_lab_module("BCMVideo", "larger viewports");
        const char *title = choice_labels[kind];
        int title_data[3] = {(int)title, -1, (int)strlen(title) + 1};
        int current_mode[MODE_WORDS] = {0}, choice[MODE_WORDS];
        const int *current = check_resolutions && read_selector(current_mode) ? current_mode : NULL;

        memcpy(choices.title, title_data, sizeof(title_data));
        for (unsigned i = 0; i < MAX_CHOICES; ++i) {
            unsigned index = menu_choice_index((unsigned)kind, i);
            const char *label = choice_values[kind][index];
            unsigned last = i + 1 == MAX_CHOICES ||
                            !choice_values[kind][menu_choice_index((unsigned)kind, i + 1)];
            size_t label_bytes;

            if (!label)
                break;
            label_bytes = strlen(label) + 1;
            choices.items[i].flags = (last ? 0x80 : 0) | (index == app->pending[kind]);
            if (i == 0)
                choices.items[i].flags |= MENU_INDIRECT_TITLE;
            choices.items[i].submenu = -1;
            choices.items[i].icon_flags = 0x07000021;
            if (kind == RESOLUTION &&
                ((!large_viewports && needs_large_viewport(choice_modes[index][0], choice_modes[index][1])) ||
                 (check_resolutions && !choose_resolution_mode(index, current, choice))))
                choices.items[i].icon_flags |= 1 << 22; /* Faded. */
            if (label_bytes > sizeof(choices.items[i].text)) {
                int indirect[3] = {(int)label, -1, (int)label_bytes};

                choices.items[i].icon_flags |= 1 << 8;
                memcpy(choices.items[i].text, indirect, sizeof(indirect));
            } else {
                memcpy(choices.items[i].text, label, label_bytes);
            }
        }
        r.r[1] = (int)&choices;
    }
    r.r[2] = x;
    r.r[3] = y;
    app->menu_handle = r.r[1];
    app->menu = _kernel_swi(WIMP_CREATE_MENU | X_SWI, &r, &r) ? NO_MENU : kind;
    app->menu_x = x;
    app->menu_y = y;
}

static void ext_help(const ScreenExt *app)
{
    _kernel_swi_regs r = {{0}};
    char command[560];

    if (snprintf(command, sizeof(command), "Filer_Run \"%s.!Help\"", app->directory) >= (int)sizeof(command))
        return;
    r.r[0] = (int)command;
    if (_kernel_swi(OS_CLI | X_SWI, &r, &r))
        ext_error("ScreenExt could not open its help file.");
}

static PollResult ext_choice_action(ScreenExt *app, int action, int adjust)
{
    if (action == CHOICE_DEFAULT) {
        ext_choice_reset(app, default_choices);
        return POLL_READY;
    }
    if (!adjust)
        wimp_block(WIMP_CLOSE_WINDOW, &app->choices);
    if (action == CHOICE_CANCEL) {
        ext_choice_reset(app, app->selected);
    } else if (memcmp(app->pending, app->selected, sizeof(app->selected))) {
        app->save_settings = action == CHOICE_SAVE;
        return POLL_APPLY;
    } else if (action == CHOICE_SAVE && !save_choices(app)) {
        ext_error("ScreenExt could not save Choices.");
    }
    return POLL_READY;
}

static void ext_interactive_help(const ScreenExt *app, const int request[64], int running)
{
    static const char *const fields[CHOICE_FIELDS] = {
        "Choose the colour order for HDMI1.",
        "Choose the desktop resolution to use on both screens.",
        "Choose whether HDMI1 is to the left or right of HDMI0.",
        "Keep the iconbar on HDMI0 or span both screens."
    };
    static const char *const actions[CHOICE_ACTIONS] = {
        "Fill in the default ScreenExt choices.",
        "Cancel changes and keep the current choices.",
        "Apply the choices and save them for future sessions.",
        "Apply the choices for this session."
    };
    const char *text = NULL;
    int reply[64] = {0, 0, 0, request[2], MESSAGE_HELP_REPLY};
    _kernel_swi_regs r = {{0}};

    if (request[0] < 40)
        return;
    if (request[8] == -2 && request[9] == app->icon) {
        text = running ? "Select to return to one screen. Menu opens the ScreenExt menu." :
                         "Select to extend the desktop to HDMI1. Menu opens the ScreenExt menu.";
    } else if (request[8] == app->choices && app->choices >= 0) {
        text = "Change how the desktop is extended to HDMI1.";
        for (unsigned i = 0; i < CHOICE_FIELDS; ++i)
            if (request[9] == app->values[i] || request[9] == app->arrows[i])
                text = fields[i];
        for (unsigned i = 0; i < CHOICE_ACTIONS; ++i)
            if (request[9] == app->actions[i])
                text = actions[i];
    }
    if (!text)
        return;
    strcpy((char *)&reply[5], text);
    reply[0] = (int)((20 + strlen(text) + 1 + 3) & ~3u);
    r.r[0] = 17;
    r.r[1] = (int)reply;
    r.r[2] = request[1];
    _kernel_swi(WIMP_SEND_MESSAGE | X_SWI, &r, &r);
}

static PollResult poll_viewport(ScreenExt *app, unsigned due, int running,
                                const volatile uint32_t *notify_word)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int block[64];

    r.r[1] = (int)block;
    r.r[2] = (int)due;
    if (app && !running)
        r.r[0] = 1; /* Mask null events while the extension is idle. */
    if (notify_word) {
        r.r[0] |= 1u << 22;
        r.r[3] = (int)notify_word;
    }
    error = _kernel_swi(((app && !running) ? WIMP_POLL : WIMP_POLL_IDLE) | X_SWI, &r, &r);
    if (log_file)
        log_error("Wimp poll", error);
    if (error)
        return POLL_FAILED;
    if (r.r[0] == 17 || r.r[0] == 18) {
        if (block[4] == 0) {
            if (app)
                app->quit = 1;
            return POLL_QUIT;
        }
        if (app && block[4] == MESSAGE_MENUS_DELETED && block[5] == app->menu_handle)
            app->menu = NO_MENU;
        if (app && block[4] == MESSAGE_HELP_REQUEST)
            ext_interactive_help(app, block, running);
    }
    if (!app)
        return POLL_READY;
    if (r.r[0] == 2 && block[0] == app->choices)
        wimp_block(WIMP_OPEN_WINDOW, block);
    else if (r.r[0] == 3 && block[0] == app->choices)
        return ext_choice_action(app, CHOICE_CANCEL, 0);
    else if (r.r[0] == 8 && block[0] == app->choices) {
        if (block[6] == 13)
            return ext_choice_action(app, CHOICE_SET, 0);
        if (block[6] == 27)
            return ext_choice_action(app, CHOICE_CANCEL, 0);
        r.r[0] = block[6];
        _kernel_swi(WIMP_PROCESS_KEY | X_SWI, &r, &r);
    } else if (r.r[0] == 6) {
        app->menu = NO_MENU;
        if (block[3] == -2 && block[4] == app->icon) {
            if (block[2] == 2) {
                int bar[9] = {-2};

                wimp_block(WIMP_GET_WINDOW_STATE, bar);
                ext_menu(app, ROOT_MENU, block[0] - 64, bar[4] + MENU_ITEMS * MENU_ROW_HEIGHT);
            } else if (block[2] == 4) {
                return POLL_TOGGLE;
            }
        } else if (app->choices >= 0 && block[3] == app->choices) {
            ext_choice_focus(app);
            if (block[2] & 5)
                for (unsigned i = 0; i < CHOICE_ACTIONS; ++i)
                    if (block[4] == app->actions[i])
                        return ext_choice_action(app, i, block[2] == 1);
            for (int i = 0; i < CHOICE_FIELDS; ++i) {
                if (block[4] == app->arrows[i] && (block[2] & 6)) {
                    int state[9] = {app->choices}, icon[10] = {app->choices, app->arrows[i]};

                    if (wimp_block(WIMP_GET_WINDOW_STATE, state) >= 0 &&
                        wimp_block(WIMP_GET_ICON_STATE, icon) >= 0)
                        ext_menu(app, i, state[1] - state[5] + icon[4] + 2,
                                 state[4] - state[6] + icon[5]);
                }
            }
        }
    } else if (r.r[0] == 9 && app->menu != NO_MENU) {
        int menu = app->menu, pointer[5];
        int adjust = wimp_block(WIMP_GET_POINTER, pointer) >= 0 && (pointer[2] & 1);

        app->menu = NO_MENU;
        if (menu == ROOT_MENU && block[0] == MENU_HELP) {
            ext_help(app);
        } else if (menu == ROOT_MENU && block[0] == MENU_CHOICES) {
            if (!ext_choices(app))
                ext_error("ScreenExt could not open Choices.");
        } else if (menu == ROOT_MENU && block[0] == MENU_QUIT) {
            app->quit = 1;
            return POLL_QUIT;
        } else if (menu >= 0 && (unsigned)block[0] < MAX_CHOICES) {
            unsigned index = menu_choice_index((unsigned)menu, (unsigned)block[0]);

            if (choice_values[menu][index]) {
                app->pending[menu] = index;
                ext_choice_update(app, (unsigned)menu);
            }
        }
        if (adjust)
            ext_menu(app, menu, app->menu_x, app->menu_y);
    }
    return POLL_READY;
}

static PollResult poll_until(unsigned due)
{
    return poll_viewport(NULL, due, 1, NULL);
}

static int confirm_primary(void)
{
    _kernel_oserror question = {0, "Both monitors match the desktop. Click OK only if the RISC OS desktop is on HDMI0 and the second screen is on HDMI1. If unsure, click Cancel."};
    _kernel_swi_regs r = {{0}};
    r.r[0] = (int)&question;
    r.r[1] = 1 | 2 | 4 | 16 | 128; /* OK, Cancel (default), no error prefix or beep. */
    r.r[2] = (int)"ScreenExt";
    return !_kernel_swi(WIMP_REPORT_ERROR, &r, &r) && r.r[1] == 1;
}

static int display_route(ScreenExt *app)
{
    unsigned deadline = now() + 300;
    int owner = 0;
    int state = ss_client_refresh_availability(&owner);

    while (!owner && (state == SS_MONITOR_CHECKING || state == SS_MONITOR_BUSY) &&
           (int)(now() - deadline) < 0) {
        if (poll_viewport(app, now() + 3u, 1, NULL) != POLL_READY)
            return 0;
        state = ss_client_availability(&owner);
    }
    fprintf(log_file, "HDMI1 availability %d, owner &%08lx\n", state, (unsigned long)owner);
    if (app && !owner && state == SS_MONITOR_MATCH_BOTH) {
        fprintf(log_file, "Both active HDMI ports match the primary monitor identity.\n");
        return state;
    }
    return !owner && state == SS_MONITOR_READY ? SS_MONITOR_READY : 0;
}

static const char *ext_load_output(const char *directory, int large_viewport)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int status = resolve_swi("SecondScreen_Status");
    char path[512];

    if (status) {
        r.r[0] = (int)SS_STATUS_SIZED_SNAPSHOT;
        if (_kernel_swi(status, &r, &r) || r.r[0] != 1 || r.r[1] != 0 || r.r[3])
            return "HDMI1 is in use. Stop screen mirroring or Presenter Mode first.";
        if ((uint32_t)r.r[4] == SS_CLAIM_SIZED_VIEWPORT && (uint32_t)r.r[5] == SS_STATUS_SIZED_SNAPSHOT &&
            (!large_viewport || (uint32_t)r.r[6] == SS_STATUS_LARGE_VIEWPORT) &&
            (uint32_t)r.r[7] == SS_VIEWPORT_CONFIRM_HDMI0)
            return NULL;
    } else if (!ss_module_supported()) {
        return "This Pi does not support the SecondScreen output.";
    }

    if (snprintf(path, sizeof(path), "%s.SecondScreen", directory) >= (int)sizeof(path))
        return "The ScreenExt application path is too long.";
    if (!status)
        return ss_module_load(path, SS_LAB_CHUNK, 0);

    /* The installed mirror and presenter can share the newer viewport module. */
    r.r[0] = 1; /* OS_Module: load and initialise. */
    r.r[1] = (int)path;
    error = _kernel_swi(OS_MODULE | X_SWI, &r, &r);
    return error ? error->errmess : NULL;
}

static int check_range(const Screen *screen)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int carry = -1;
    int swi = resolve_swi("OS_ValidateAddress");

    if (!swi || screen->draw + screen->bytes <= screen->draw)
        return 0;
    r.r[0] = (int)screen->draw;
    r.r[1] = (int)(screen->draw + screen->bytes - 1u);
    error = _kernel_swi_c(swi, &r, &r, &carry);
    log_error("Validate screen address", error);
    return !error && !carry;
}

static int check_wide_scanout(const Screen *screen, unsigned width, unsigned height,
                              int left, int geometry_valid, int range_valid)
{
    int swi = resolve_swi("BCMSupport_SendTempPropertyBuffer");
    _kernel_swi_regs r = {{0}};
    unsigned packet[] = {0, 0, 0x40003, 8, 0, 0, 0, 0x40004, 8, 0, 0, 0,
                         0x40008, 4, 0, 0, 0x40009, 8, 0, 0, 0, 0};

    fprintf(log_file, "Wide VDU %u x %u, pitch %u, page %u, total %u, depth %u, shared address %s.\n",
            screen->width, screen->height, screen->pitch, screen->bytes, screen->total_bytes,
            screen->depth, screen->draw && screen->draw == screen->display ? "yes" : "no");
    fprintf(log_file, "Wide VDU geometry %s, address range %s.\n",
            geometry_valid ? "valid" : "invalid", range_valid ? "valid" : "unverified");
    packet[0] = sizeof(packet);
    r.r[0] = (int)packet;
    r.r[1] = (int)packet;
    if (!swi || _kernel_swi(swi, &r, &r) || packet[1] != 0x80000000u ||
        packet[4] != 0x80000008u || packet[9] != 0x80000008u ||
        packet[14] != 0x80000004u || packet[18] != 0x80000008u) {
        fprintf(log_file, "Wide firmware geometry was unavailable.\n");
        return 0;
    }
    fprintf(log_file, "Wide firmware physical %u x %u, virtual %u x %u, pitch %u, offset %u,%u.\n",
            packet[5], packet[6], packet[10], packet[11], packet[15], packet[19], packet[20]);
    return packet[5] == width && packet[6] == height &&
           packet[10] == 2u * width && packet[11] == height &&
           packet[15] == screen->pitch && packet[19] == (left ? width : 0u) && !packet[20];
}

static int set_layout(unsigned primary_width, int left, int span)
{
    char command[64];
    _kernel_swi_regs r = {{0}};

    snprintf(command, sizeof(command), "Set ScreenTwo$PrimaryWidth %u", primary_width);
    r.r[0] = (int)command;
    if (_kernel_swi(OS_CLI | X_SWI, &r, &r))
        return 0;
    snprintf(command, sizeof(command), "Set ScreenTwo$SecondaryLeft %d", left);
    r.r[0] = (int)command;
    if (_kernel_swi(OS_CLI | X_SWI, &r, &r))
        return 0;
    snprintf(command, sizeof(command), "Set ScreenTwo$SpanIconbar %d", span);
    r.r[0] = (int)command;
    return !_kernel_swi(OS_CLI | X_SWI, &r, &r);
}

static int has_one_page(const Screen *screen)
{
    /* The kernel's total includes allocation padding beyond the drawable page. */
    return screen->bytes && screen->bytes == screen->pitch * screen->height &&
           screen->total_bytes / screen->bytes == 1u;
}

static uint32_t sample(const Screen *screen)
{
    unsigned y;
    uint32_t sum = 2166136261u;
    for (y = 0; y < screen->height; ++y) {
        const volatile uint32_t *row = (const volatile uint32_t *)(screen->draw + y * screen->pitch);
        sum = (sum ^ row[screen->width / 2u]) * 16777619u;
    }
    return sum;
}

static int same_screen(const Screen *a, const Screen *b)
{
    return a->width == b->width && a->height == b->height &&
           a->depth == b->depth && a->pitch == b->pitch &&
           a->flags == b->flags && a->xeig == b->xeig && a->yeig == b->yeig;
}

typedef enum { VIEWPORT_ERROR, VIEWPORT_UNCHANGED, VIEWPORT_COPIED } ViewportCopy;

static SsPixelOrder screen_pixel_order(const Screen *screen)
{
    /* RISC OS names the word order. ARM stores its least significant byte first. */
    return (screen->flags & MODE_WORD_XRGB) ? SS_BGR_BYTES : SS_RGB_BYTES;
}

static ViewportCopy copy_viewport_rows(SsSurface *frame, const Screen *screen, unsigned source_x,
                                      unsigned width, int brg, unsigned first, unsigned count,
                                      int skip_unchanged)
{
    unsigned rows, x, top, y, end;
    int changed = !skip_unchanged;
    int swap = frame->order != screen_pixel_order(screen);

    if (!ss_surface_valid(frame) || source_x >= screen->width || !width ||
        width > screen->width - source_x || width > frame->width)
        return VIEWPORT_ERROR;
    rows = screen->height < frame->height ? screen->height : frame->height;
    x = (frame->width - width) / 2u;
    top = (frame->height - rows) / 2u;
    if (first >= rows)
        return VIEWPORT_ERROR;
    end = count < rows - first ? first + count : rows;

    for (y = first; y < end; ++y) {
        const uint8_t *source = (const uint8_t *)(screen->draw + y * screen->pitch + source_x * 4u);
        uint8_t *destination = frame->pixels + (top + y) * frame->pitch + x * 4u;

        if (swap || brg) {
            unsigned column;
            unsigned red = swap ? 2 : 0, blue = swap ? 0 : 2;
            unsigned first_byte = brg ? blue : red;
            unsigned second_byte = brg ? red : 1;
            unsigned third_byte = brg ? 1 : blue;

            for (column = 0; column < width; ++column, source += 4, destination += 4) {
                if (!changed && (destination[0] != source[first_byte] || destination[1] != source[second_byte] ||
                                 destination[2] != source[third_byte] || destination[3] != source[3]))
                    changed = 1;
                destination[0] = source[first_byte];
                destination[1] = source[second_byte];
                destination[2] = source[third_byte];
                destination[3] = source[3];
            }
            continue;
        }
        if (changed || memcmp(destination, source, width * 4u)) {
            memcpy(destination, source, width * 4u);
            changed = 1;
        }
    }
    return changed ? VIEWPORT_COPIED : VIEWPORT_UNCHANGED;
}

static ViewportCopy copy_right(SsSurface *frame, const Screen *screen, unsigned split,
                               int skip_unchanged)
{
    return copy_viewport_rows(frame, screen, split, screen->width - split, 0, 0, screen->height, skip_unchanged);
}

static void paint_marker(const Screen *screen, unsigned split)
{
    static const uint32_t colours[] = {0x00ffffffu, 0x00ffff00u, 0x0000ffffu, 0x00ff00ffu};
    unsigned y, x;
    for (y = 32; y < 96; ++y) {
        volatile uint32_t *row = (volatile uint32_t *)(screen->draw + y * screen->pitch);
        for (x = split; x < screen->width; ++x)
            row[x] = colours[((x - split) * 4u) / (screen->width - split)];
    }
}

static int start_filer_probe(const Screen *initial, const char *path)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int bounds[9] = {-2};
    char command[256];
    unsigned edge = initial->width << initial->xeig;
    int n;

    r.r[1] = (int)bounds;
    error = _kernel_swi(WIMP_GET_WINDOW_STATE | X_SWI, &r, &r);
    log_error("Read iconbar bounds", error);
    if (error || bounds[1] < 0 || (unsigned)bounds[3] > edge) {
        fprintf(log_file, "Filer test requires the primary-viewport WindowManager.\n");
        return 0;
    }
    fprintf(log_file, "Iconbar x %d..%d stays within primary edge %u.\n",
            bounds[1], bounds[3], edge);
    n = snprintf(command, sizeof(command), "BASIC -quit %s", path);
    if (n < 0 || (size_t)n >= sizeof(command) || strchr(path, ' '))
        return 0;
    memset(&r, 0, sizeof(r));
    r.r[0] = (int)command;
    error = _kernel_swi(WIMP_START_TASK | X_SWI, &r, &r);
    log_error("Start Filer probe task", error);
    return !error && r.r[0] != 0;
}

static int read_pointer(SsSurface *frame, const Screen *screen, unsigned split,
                        int native, unsigned *desktop_x)
{
    _kernel_swi_regs r = {{0}};
    int mouse[5];
    unsigned ox, oy, px, py, row, column;
    unsigned rows = screen->height < frame->height ? screen->height : frame->height;

    r.r[1] = (int)mouse;
    if (_kernel_swi(WIMP_GET_POINTER | X_SWI, &r, &r) || mouse[0] < 0 || mouse[1] < 0)
        return 0;
    px = (unsigned)mouse[0] >> screen->xeig;
    py = (unsigned)mouse[1] >> screen->yeig;
    if (px >= screen->width || py >= screen->height)
        return 0;
    *desktop_x = px;
    if (px < split)
        return 1;
    if (native)
        return px >= screen->width - 64u ? 3 : 2;
    py = screen->height - 1u - py;
    if (py >= rows)
        return 0;
    ox = (frame->width - (screen->width - split)) / 2u + px - split;
    oy = (frame->height - rows) / 2u + py;
    for (row = 0; row < 11 && py + row < rows; ++row) {
        uint32_t *line = (uint32_t *)(frame->pixels + (oy + row) * frame->pitch);
        unsigned end = row < 7 ? row / 2u : 2u;
        for (column = 0; column <= end && px + column < screen->width; ++column)
            line[ox + column] = column == 0 || column == end || row == 10 ? 0u : 0x00ffffffu;
    }
    return px >= screen->width - 64u ? 3 : 2;
}

static int capture_to_file(const Screen *screen, const char *path)
{
    unsigned split = screen->width / 2u;
    unsigned x, y, red = screen_pixel_order(screen) == SS_RGB_BYTES ? 0 : 2;
    unsigned width;
    int mode[MODE_WORDS];
    SsSurface frame;
    uint8_t *line = NULL;
    FILE *output = NULL;
    int success = 0;

    if (read_selector(mode) && mode[1] >= 640 && (unsigned)mode[1] < screen->width)
        split = (unsigned)mode[1];
    width = screen->width - split;
    frame = (SsSurface){NULL, (size_t)width * screen->height * 4u,
                        width, screen->height, width * 4u,
                         screen_pixel_order(screen)};
    frame.pixels = malloc(frame.bytes);
    line = malloc(width * 3u);
    if (!frame.pixels || !line || copy_right(&frame, screen, split, 0) != VIEWPORT_COPIED)
        goto done;
    output = fopen(path, "wb");
    if (!output || fprintf(output, "P6\n%u %u\n255\n", width, screen->height) < 0)
        goto done;
    for (y = 0; y < screen->height; ++y) {
        const uint8_t *row = frame.pixels + y * frame.pitch;
        for (x = 0; x < width; ++x) {
            line[x * 3u] = row[x * 4u + red];
            line[x * 3u + 1u] = row[x * 4u + 1u];
            line[x * 3u + 2u] = row[x * 4u + 2u - red];
        }
        if (fwrite(line, 3, width, output) != width)
            goto done;
    }
    success = 1;
done:
    if (output && fclose(output) == EOF)
        success = 0;
    free(line);
    free(frame.pixels);
    return success;
}

static uint32_t viewport_signature(const SsSurface *frame, unsigned columns)
{
    uint32_t value = 2166136261u;
    unsigned y, x, left = (frame->width - columns) / 2u;
    for (y = 0; y < frame->height; y += 4) {
        const uint32_t *row = (const uint32_t *)(frame->pixels + y * frame->pitch);
        for (x = left; x < left + columns; x += 8)
            value = (value ^ row[x]) * 16777619u;
    }
    return value;
}

typedef struct {
    uint32_t signature;
    unsigned changed_at;
    int sampled;
} SnapshotActivity;

static uint32_t snapshot_pointer_signature(uint32_t signature, const int mouse[3],
                                           unsigned xeig, unsigned source_x, unsigned columns)
{
    unsigned x = (unsigned)mouse[0] >> xeig;

    /* Movement on HDMI0 must not accelerate an unchanged HDMI1 viewport. */
    if (mouse[0] < 0 || x < source_x || x - source_x >= columns)
        return signature;
    for (unsigned i = 0; i < 3; ++i)
        signature = (signature ^ (uint32_t)mouse[i]) * 16777619u;
    return signature;
}

static uint32_t snapshot_activity(const Screen *screen, unsigned source_x, unsigned columns)
{
    _kernel_swi_regs r = {{0}};
    int mouse[5];
    unsigned x_step = columns / 32u, y_step = screen->height / 24u;
    uint32_t signature = 2166136261u;

    /* The pointer can reveal a small or newly initiated HDMI1 drag before
       the sampled pixels change. */
    r.r[1] = (int)mouse;
    if (!_kernel_swi(WIMP_GET_POINTER | X_SWI, &r, &r))
        signature = snapshot_pointer_signature(signature, mouse, screen->xeig, source_x, columns);
    for (unsigned y = y_step / 2u; y < screen->height; y += y_step) {
        const volatile uint32_t *row = (const volatile uint32_t *)(screen->draw + y * screen->pitch);

        for (unsigned x = x_step / 2u; x < columns; x += x_step)
            signature = (signature ^ row[source_x + x]) * 16777619u;
    }
    return signature;
}

static int snapshot_due(SnapshotActivity *activity, uint32_t signature,
                        unsigned tick, unsigned previous_start)
{
    unsigned stationary;
    unsigned interval;

    if (!activity->sampled || signature != activity->signature) {
        activity->signature = signature;
        activity->changed_at = tick;
        activity->sampled = 1;
    }
    /* The grid affects cadence only. Always capture a full frame at the
       idle interval so a change between sample points still gets displayed. */
    stationary = tick - activity->changed_at;
    interval = stationary < SNAPSHOT_QUIET_AFTER ? SNAPSHOT_IDLE_INTERVAL : SNAPSHOT_QUIET_INTERVAL;
    return stationary < SNAPSHOT_MOTION_HOLD || tick - previous_start >= interval;
}

static int run_viewport(int argc, char **argv, ScreenExt *app)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    unsigned task = 0, frames = 0;
    int rc = EXIT_FAILURE, changed = 0, read_only, capture, filer, desktop, desktop_live, preview, full, mode_only;
    int previous_pointer = 0, banded, uploading = 0, changed_rows = 0, cancelled = 0, snapshot_swi = 0;
    int old_mode[MODE_WORDS] = {0}, candidate[MODE_WORDS] = {0};
    int restore_mode[MODE_WORDS] = {0};
    static const int messages[] = {0};
    Screen original = {0}, initial = {0}, active = {0};
    SsClient client = {0};
    SsSurface frame = {0};
    unsigned end, due, columns, source_x = 0, target_rows = FULL_ROWS;
    unsigned started = 0, copy_time = 0, present_time = 0, unchanged = 0;
    int changed_band_path = 0;
    int route = SS_MONITOR_READY, declined = 0;
    unsigned capture_row = 0, frame_started = 0, first_present = 0, max_copy_step = 0, max_upload_step = 0;
    unsigned frame_gaps[16] = {0}, last_frame = 0, worst_gap = 0, warmup_gap = 0, timed_gaps = 0;
    const volatile uint32_t *notify_word = NULL;
    SnapshotActivity activity = {0};
    unsigned paced_polls = 0;
    uint32_t previous_signature = 0;
    int async_updates = 0, direct_buffers = 0;
    int left = app && app->selected[DIRECTION], brg = app && app->selected[COLOUR];
    int span_iconbar = app && app->selected[ICONBAR];

    if (argc < 2)
        return EXIT_FAILURE;
    read_only = !strcmp(argv[1], "check");
    capture = !strcmp(argv[1], "capture");
    banded = !strcmp(argv[1], "desktop-bands") || !strcmp(argv[1], "filer-bands");
    desktop_live = !strcmp(argv[1], "desktop-live") || !strcmp(argv[1], "desktop-bands");
    desktop = desktop_live || banded || !strcmp(argv[1], "desktop");
    preview = !strcmp(argv[1], "preview");
    mode_only = !strcmp(argv[1], "mode-full");
    filer = !strcmp(argv[1], "filer-full") || !strcmp(argv[1], "filer-bands") || !strcmp(argv[1], "filer");
    full = desktop || mode_only || !strcmp(argv[1], "filer-full");
    columns = full ? FULL_COLUMNS : EXTRA_COLUMNS;
    if (app) {
        columns = choice_modes[app->selected[RESOLUTION]][0];
        target_rows = choice_modes[app->selected[RESOLUTION]][1];
        app->apply = 0;
    }
    if (argc != ((capture || filer) ? 4 : 3) ||
        (!read_only && !capture && !filer && !desktop && !preview && !mode_only))
        return EXIT_FAILURE;
    log_file = fopen(argv[capture ? 3 : 2], "w");
    if (!log_file)
        return EXIT_FAILURE;
    setvbuf(log_file, NULL, _IOLBF, 0);
    if (!app) {
        r.r[0] = 310;
        r.r[1] = DESKTOP_TASK;
        r.r[2] = (int)"ScreenTwo viewport lab";
        r.r[3] = (int)messages;
        error = _kernel_swi(WIMP_INITIALISE | X_SWI, &r, &r);
        if (error) {
            log_error("Wimp initialise", error);
            goto finish;
        }
        task = (unsigned)r.r[1];
    }
    if (!read_screen(&original) || !check_range(&original)) {
        fprintf(log_file, "The current desktop layout could not be verified.\n");
        goto finish;
    }
    initial = original;
    if (capture) {
        rc = capture_to_file(&initial, argv[2]) ? EXIT_SUCCESS : EXIT_FAILURE;
        goto finish;
    }
    if (full && !app && (initial.width != FULL_COLUMNS || initial.height != FULL_ROWS)) {
        fprintf(log_file, "The full-width test needs a 1920 x 1080 primary desktop.\n");
        goto finish;
    }
    if (full && (!has_lab_module("BCMVideo", "ScreenTwo native pointer lab") ||
                 !has_lab_module("WindowManager", "ScreenTwo lab"))) {
        fprintf(log_file, "Full-width mode requires the single-page BCMVideo and split Wimp lab builds.\n");
        goto finish;
    }
    if ((mode_only || banded) && !has_lab_module("BCMVideo", "ScreenTwo native pointer lab PSR fix")) {
        fprintf(log_file, "This renderer requires the corrected hardware-pointer driver.\n");
        if (app)
            app->failure = "The ScreenExt startup modules are missing. Check the startup hook and restart RISC OS.";
        goto finish;
    }
    if (!read_selector(restore_mode)) {
        fprintf(log_file, "The original desktop mode could not be saved.\n");
        goto finish;
    }
    if (app) {
        int large_viewport = needs_large_viewport(columns, target_rows);
        const char *load_error;

        if (large_viewport && !has_lab_module("BCMVideo", "larger viewports")) {
            app->failure = "This resolution needs the updated ScreenExt BCMVideo module.";
            goto finish;
        }
        load_error = ext_load_output(app->directory, large_viewport);
        if (load_error) {
            fprintf(log_file, "%s\n", load_error);
            app->failure = "HDMI1 could not be opened. Check that ScreenTwo mirroring or Presenter Mode is off.";
            goto finish;
        }
        route = display_route(app);
        if (!route) {
            app->failure = "HDMI1 is unavailable. Check the monitor connection and that no other task is using it.";
            goto finish;
        }
        if (route == SS_MONITOR_MATCH_BOTH) {
            if (!confirm_primary()) {
                declined = 1;
                app->failure = NULL;
                fprintf(log_file, "HDMI0 not confirmed. No display change requested.\n");
                goto finish;
            }
            fprintf(log_file, "Desktop on HDMI0 confirmed for this extension only.\n");
        }
        if ((left || columns != FULL_COLUMNS) &&
            (!has_lab_module("BCMVideo", "snapshot direct choices") ||
             !has_lab_module("WindowManager", "backdrop left layout"))) {
            app->failure = "This choice needs the ScreenExt Choices startup modules.";
            goto finish;
        }
        if (span_iconbar && !has_lab_module("WindowManager", "left layout iconbar span")) {
            app->failure = "The full-width iconbar needs the updated ScreenExt WindowManager.";
            goto finish;
        }
        if (original.width != columns || original.height != target_rows) {
            int choice[MODE_WORDS];
            if (!choose_resolution_mode(app->selected[RESOLUTION], restore_mode, choice)) {
                app->failure = "The current monitor settings cannot use this desktop resolution for ScreenExt.";
                goto finish;
            }
            changed = 1;
            if (!select_mode(choice) || !read_screen(&initial) || !check_range(&initial) ||
                initial.width != columns || initial.height != target_rows) {
                app->failure = "The primary display rejected the chosen desktop resolution.";
                goto finish;
            }
        }
    }
    source_x = left ? 0 : initial.width;
    if (!read_selector(old_mode) || !extended_selector(&initial, columns, old_mode, candidate)) {
        fprintf(log_file, "The current mode selector could not be used.\n");
        goto finish;
    }
    fprintf(log_file, "Initial %u x %u stride %u, CPU sample &%08lx\n",
            initial.width, initial.height, initial.pitch, (unsigned long)sample(&initial));
    if (!check_mode(candidate)) {
        fprintf(log_file, "Extended layout rejected by mode check.\n");
        goto finish;
    }
    fprintf(log_file, "Mode check accepted %u logical columns at %d x %d @ %d Hz.\n",
            initial.width + columns, candidate[1], candidate[2], candidate[4]);
    if (read_only) {
        fprintf(log_file, "Read-only check finished.\n");
        rc = EXIT_SUCCESS;
        goto finish;
    }
    if (!app && !display_route(NULL)) {
        fprintf(log_file, "HDMI1 claim unavailable.\n");
        goto finish;
    }
    if (full) {
        int geometry_valid, range_valid, scanout_valid;

        fprintf(log_file, "Selecting one wide primary page before allocating HDMI1 resources.\n");
        if (mode_only) {
            int close_status = fclose(log_file);

            log_file = fopen(argv[2], "a");
            if (close_status || !log_file)
                goto finish;
            setvbuf(log_file, NULL, _IOLBF, 0);
        } else {
            fflush(log_file);
        }
        changed = 1;
        if (app && !set_layout(initial.width << initial.xeig, left, span_iconbar))
            goto finish;
        if (!select_mode(candidate))
            goto finish;
        geometry_valid = read_screen(&active);
        range_valid = geometry_valid && check_range(&active);
        scanout_valid = check_wide_scanout(&active, columns, target_rows, left, geometry_valid, range_valid);
        if (!scanout_valid || !range_valid ||
            active.width != initial.width + columns || active.height != initial.height ||
            active.pitch != active.width * 4u || !has_one_page(&active)) {
            fprintf(log_file, "Single-page desktop geometry could not be verified.\n");
            goto finish;
        }
        fprintf(log_file, "One primary page verified: %u bytes, pitch %u.\n", active.bytes, active.pitch);
        if (mode_only) {
            due = now() + 300u;
            do {
                if (poll_until(due) != POLL_READY)
                    goto finish;
            } while ((int)(now() - due) < 0);
            rc = display_route(NULL) ? EXIT_SUCCESS : EXIT_FAILURE;
            goto finish;
        }
        if (display_route(app) != route) {
            fprintf(log_file, "HDMI routing changed during setup. Stopping before claim.\n");
            goto finish;
        }
    }
    if (!(app ?
          (route == SS_MONITOR_MATCH_BOTH ?
           ss_client_open_confirmed_viewport(&client, columns, target_rows) :
           ss_client_open_sized_viewport(&client, columns, target_rows)) :
          banded ? ss_client_open_viewport(&client) : ss_client_open_checked(&client))) {
        fprintf(log_file, "HDMI1 claim unavailable.\n");
        goto finish;
    }
    if (client.width < columns || (full && (client.width != columns || client.height != target_rows))) {
        fprintf(log_file, "Unexpected HDMI1 canvas %u x %u.\n", client.width, client.height);
        goto finish;
    }
    fprintf(log_file, "HDMI1 canvas %u x %u, viewport %u x %u.\n",
            client.width, client.height, columns, initial.height);
    if (banded)
        fprintf(log_file, "Viewport readback bands: %u rows.\n", client.upload_rows);
    frame = (SsSurface){NULL, (size_t)client.width * client.height * 4u,
                        client.width, client.height, client.width * 4u, SS_RGB_BYTES};
    if (!full && !select_mode(candidate))
        goto finish;
    changed = 1;
    if (!read_screen(&active) || !check_range(&active) ||
        active.width != initial.width + columns ||
        active.pitch != active.width * 4u || active.height != initial.height ||
        (full && !has_one_page(&active))) {
        fprintf(log_file, "Active framebuffer did not match the verified extended geometry.\n");
        goto finish;
    }
    fprintf(log_file, "Active %u x %u, stride %u, source %s bytes, CPU sample &%08lx\n",
            active.width, active.height, active.pitch,
            screen_pixel_order(&active) == SS_RGB_BYTES ? "RGB" : "BGR", (unsigned long)sample(&active));
    if (app) {
        if (span_iconbar) {
            int bar[9] = {-2};
            unsigned primary_width = columns << active.xeig;

            if (wimp_block(WIMP_GET_WINDOW_STATE, bar) < 0 || bar[1] < 0 ||
                (unsigned)bar[1] >= primary_width || (unsigned)bar[3] <= primary_width) {
                app->failure = "The full-width iconbar could not be verified.";
                goto finish;
            }
            fprintf(log_file, "Iconbar spans both screens at x %d to %d.\n", bar[1], bar[3]);
        }
        app->primary_right = (int)((left ? active.width : columns) << active.xeig);
        ext_reanchor_choices(app);
    }
    if (app && !brg && screen_pixel_order(&active) == SS_RGB_BYTES)
        snapshot_swi = resolve_swi("SecondScreen_SnapshotStep");
    if (!snapshot_swi) {
        frame.pixels = calloc(1, frame.bytes);
        if (!frame.pixels)
            goto finish;
    }
    if (filer) {
        unsigned stable_at = now() + 20u;
        while ((int)(now() - stable_at) < 0)
            if (poll_until(stable_at) != POLL_READY)
                goto finish;
        if (!start_filer_probe(&initial, argv[3]))
            goto finish;
    }
    started = now();
    end = started + (filer ? (full ? 4600u : 2600u) : desktop ? 6000u : 700u);
    due = started;
    while (desktop_live || (int)(now() - end) < 0) {
        Screen current;
        unsigned pointer_x = 0, work_started, elapsed, dma_cs = 0;
        int pointer = 0, presented;
        PollResult request = poll_viewport(app, due, 1, notify_word);
        if (request == POLL_FAILED)
            goto finish;
        if (request == POLL_QUIT || request == POLL_TOGGLE || request == POLL_APPLY) {
            if (app)
                app->apply = request == POLL_APPLY;
            cancelled = 1;
            break;
        }
        if (!notify_word && (int)(now() - due) < 0)
            continue;
        if (!read_screen(&current)) {
            fprintf(log_file, "Could not read the active framebuffer.\n");
            goto finish;
        }
        if (!same_screen(&current, &active)) {
            changed = 0;
            fprintf(log_file, "Desktop mode changed from outside the test.\n");
            goto finish;
        }
        if (current.draw != active.draw)
            goto finish;
        if (full && current.total_bytes != active.total_bytes) {
            fprintf(log_file, "The active framebuffer allocation changed during the test.\n");
            goto finish;
        }
        if (snapshot_swi && !uploading && frames > (unsigned)direct_buffers) {
            unsigned tick = now();

            if (!snapshot_due(&activity, snapshot_activity(&current, source_x, columns), tick, frame_started)) {
                ++paced_polls;
                due = tick + 1u;
                continue;
            }
        }
        if (preview)
            paint_marker(&current, initial.width);
        if (!uploading && !snapshot_swi) {
            /* Holding a single Wimp timeslice for a software capture keeps
               moving windows coherent when hardware capture is unavailable. */
            unsigned rows = banded && !app ? CAPTURE_ROWS_PER_POLL : current.height;
            ViewportCopy copied;

            work_started = desktop ? now() : 0;
            if (!capture_row)
                frame_started = work_started;
            copied = copy_viewport_rows(&frame, &current, source_x, columns, brg, capture_row, rows,
                                        (desktop_live || banded) && frames);
            if (copied == VIEWPORT_ERROR) {
                fprintf(log_file, "HDMI1 viewport copy stopped.\n");
                goto finish;
            }
            if (desktop) {
                elapsed = now() - work_started;
                copy_time += elapsed;
                if (elapsed > max_copy_step)
                    max_copy_step = elapsed;
            }
            changed_rows |= copied == VIEWPORT_COPIED;
            capture_row += rows;
            if (capture_row < current.height) {
                due = now();
                continue;
            }
            capture_row = 0;
            if (!changed_rows) {
                ++unchanged;
                due = now() + 3u;
                continue;
            }
            changed_rows = 0;
        }
        if (filer && !uploading) {
            uint32_t signature = viewport_signature(&frame, columns);
            if (!frames || signature != previous_signature)
                fprintf(log_file, "Frame %u viewport pixels &%08lx\n",
                        frames + 1, (unsigned long)signature);
            previous_signature = signature;
        }
        work_started = desktop ? now() : 0;
        if (!banded && (filer || desktop))
            pointer = read_pointer(&frame, &current, initial.width, full, &pointer_x);
        if (snapshot_swi) {
            _kernel_swi_regs snapshot = {{0}};

            if (!uploading)
                frame_started = work_started;
            error = _kernel_swi(snapshot_swi, &snapshot, &snapshot);
            log_error("Hardware capture or upload", error);
            presented = error ? -1 : snapshot.r[0];
            notify_word = presented == 0 ? (const volatile uint32_t *)snapshot.r[3] : NULL;
            if (snapshot.r[4] && presented >= 0)
                changed_band_path = 1;
            if (presented == 2) {
                uploading = 0;
                ++unchanged;
                due = frame_started + 2u;
                continue;
            }
            if (presented == -2) {
                snapshot_swi = 0;
                frame.pixels = calloc(1, frame.bytes);
                if (!frame.pixels)
                    goto finish;
                fprintf(log_file, "Hardware capture unavailable. Using coherent software capture.\n");
                due = now();
                continue;
            }
            dma_cs = (unsigned)snapshot.r[1];
            async_updates = snapshot.r[2] & 1;
            direct_buffers = snapshot.r[2] >> 2;
            copy_time += dma_cs;
            if (dma_cs > max_copy_step)
                max_copy_step = dma_cs;
        } else {
            presented = banded ? ss_client_viewport_step(&client, &frame) :
                        ss_client_present(&client, &frame) ? 1 : -1;
        }
        if (presented < 0) {
            fprintf(log_file, "HDMI1 viewport transfer stopped.\n");
            goto finish;
        }
        if (desktop) {
            elapsed = now() - work_started;
            if (dma_cs <= elapsed)
                elapsed -= dma_cs;
            present_time += elapsed;
            if (frames && elapsed > max_upload_step)
                max_upload_step = elapsed;
        }
        uploading = !presented;
        if (uploading) {
            due = now() + (notify_word ? 2u : 0u);
            continue;
        }
        if (banded && !frames) {
            first_present = present_time;
            if (changed_band_path)
                fprintf(log_file, "Rotating row scan detected bands before capture and upload.\n");
            else if (snapshot_swi)
                fprintf(log_file, "Hardware captured each complete viewport %s.\n",
                        direct_buffers ? "directly into an HDMI1 buffer" : "before upload");
            fprintf(log_file, "First full %s frame matched firmware readback.\n",
                    columns == FULL_COLUMNS && target_rows == FULL_ROWS ? "1080p" : "viewport");
            if (app) {
                if (app->trial_choices && app->save_settings && !save_choices(app)) {
                    fprintf(log_file, "Could not save ScreenExt Choices.\n");
                    ext_error("ScreenExt applied the choices for this session. It could not save them.");
                }
                app->trial_choices = 0;
            }
        }
        if (banded)
            pointer = read_pointer(&frame, &current, initial.width, full, &pointer_x);
        if (left && pointer)
            pointer = pointer == 1 ? 2 : 1;
        if (snapshot_swi) {
            unsigned completed_at = now();
            unsigned warmup_frames = direct_buffers > 0 ? (unsigned)direct_buffers : 2;
            unsigned gap = completed_at - last_frame;

            if (frames >= warmup_frames) {
                ++frame_gaps[gap < 15 ? gap : 15];
                ++timed_gaps;
                if (gap > worst_gap)
                    worst_gap = gap;
            } else if (frames && gap > warmup_gap)
                warmup_gap = gap;
            last_frame = completed_at;
        }
        ++frames;
        if (full && pointer && pointer != previous_pointer) {
            if (pointer == 1)
                fprintf(log_file, "Frame %u pointer HDMI0 x %u.\n", frames, pointer_x);
            else
                fprintf(log_file, "Frame %u pointer HDMI1 x %u, viewport x %u.\n",
                        frames, pointer_x, pointer_x - source_x);
            previous_pointer = pointer;
        }
        /* Three buffers let the firmware's display completion set the pace. */
        if (direct_buffers == 3 && async_updates)
            due = now();
        else
            due = desktop_live || banded ? frame_started + 2u : now() + (desktop ? 5u : 20u);
    }
    rc = frames || (app && cancelled) ? EXIT_SUCCESS : EXIT_FAILURE;

finish:
    if (desktop && frames)
        fprintf(log_file, "Native desktop: %u frames in %u cs, copy %u cs, present %u cs.\n",
                frames, now() - started, copy_time, present_time);
    if (desktop && frames)
        fprintf(log_file, "First-frame output %u cs, max capture step %u cs, max later output step %u cs.\n",
                first_present, max_copy_step, max_upload_step);
    if (timed_gaps) {
        unsigned seen = 0, median = 0, p95 = 0;

        for (unsigned gap = 0; gap < 16; ++gap) {
            seen += frame_gaps[gap];
            if (seen < timed_gaps - timed_gaps / 2u)
                median = gap + 1u;
            if (seen < timed_gaps - timed_gaps / 20u)
                p95 = gap + 1u;
        }
        fprintf(log_file, "Steady frame submission gaps: median %s%u cs, p95 %s%u cs, longest %u cs (%u samples).\n",
                median == 15 ? ">=" : "", median, p95 == 15 ? ">=" : "", p95, worst_gap, timed_gaps);
        if (warmup_gap)
            fprintf(log_file, "Longest frame gap during initial buffer checks: %u cs.\n", warmup_gap);
        fprintf(log_file, "Display updates: %s.\n", async_updates ? "asynchronous" : "synchronous");
        if (direct_buffers && async_updates)
            fprintf(log_file, "Viewport path: direct DMA to %d display buffers, all verified by readback.\n", direct_buffers);
        else if (direct_buffers)
            fprintf(log_file, "Viewport path: direct DMA to %d display buffers.\n", direct_buffers);
        else if (changed_band_path)
            fprintf(log_file, "Viewport path: rotating row scan with changed-band upload.\n");
        else
            fprintf(log_file, "Viewport path: DMA snapshot and VCHIQ upload.\n");
    }
    if (desktop_live || banded)
        fprintf(log_file, "%u unchanged viewport polls skipped.\n", unchanged);
    if (paced_polls)
        fprintf(log_file, "%u snapshot polls deferred during low activity.\n", paced_polls);
    free(frame.pixels);
    if (client.width && !ss_client_close(&client)) {
        fprintf(log_file, "HDMI1 release failed.\n");
        rc = EXIT_FAILURE;
    }
    if (app) {
        app->primary_right = 0;
        set_layout(0, 0, 0);
    }
    if (changed) {
        if (!select_mode(restore_mode) || !read_screen(&active) || !same_screen(&active, &original) ||
            (full && active.total_bytes != original.total_bytes)) {
            fprintf(log_file, "Original desktop geometry could not be confirmed.\n");
            rc = EXIT_FAILURE;
            if (app)
                app->restore_failed = 1;
        } else {
            fprintf(log_file, "Original desktop geometry restored.\n");
            if (app)
                ext_reanchor_choices(app);
        }
    }
    if (frames)
        fprintf(log_file, "%u %s-hand viewport frames submitted.\n", frames, left ? "left" : "right");
    if (log_file) {
        fprintf(log_file, "Result %s.\n", declined ? "cancelled" : rc == EXIT_SUCCESS ? "pass" : "failed");
        fclose(log_file);
        log_file = NULL;
    }
    if (task) {
        r.r[0] = (int)task;
        r.r[1] = DESKTOP_TASK;
        _kernel_swi(WIMP_CLOSE_DOWN | X_SWI, &r, &r);
    }
    return rc;
}

static void ext_error(const char *message)
{
    _kernel_oserror error = {0, {0}};
    _kernel_swi_regs r = {{0}};

    snprintf(error.errmess, sizeof(error.errmess), "%s", message);
    r.r[0] = (int)&error;
    r.r[1] = 1;
    r.r[2] = (int)"ScreenExt";
    _kernel_swi(WIMP_REPORT_ERROR, &r, &r);
}

static int run_screenext(char *directory)
{
    static const int messages[] = {MESSAGE_MENUS_DELETED, MESSAGE_HELP_REQUEST, 0};
    static const char sprite[] = "!screenext";
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    ScreenExt app = {0};
    int task, index, icon[9] = {-8, 0, 0, 72, 60, 0x3002};
    char report[512];
    char *args[] = {NULL, "desktop-bands", report};

    if (snprintf(report, sizeof(report), "%s.ExtLog", directory) >= (int)sizeof(report))
        return EXIT_FAILURE;
    app.directory = directory;
    app.info = app.choices = -1;
    app.menu = NO_MENU;
    load_choices(&app);
    r.r[0] = 310;
    r.r[1] = DESKTOP_TASK;
    r.r[2] = (int)"ScreenExt";
    r.r[3] = (int)messages;
    if (_kernel_swi(WIMP_INITIALISE | X_SWI, &r, &r))
        return EXIT_FAILURE;
    task = r.r[1];

    /* Wimp returns a deleted icon for an out-of-range handle, without an error. */
    for (index = 0; index < 1024; ++index) {
        int state[10] = {-2, index};

        r.r[1] = (int)state;
        if (_kernel_swi(WIMP_GET_ICON_STATE | X_SWI, &r, &r))
            break;
        if ((state[6] & 0x00800103) == 2 && !memcmp(&state[7], sprite, sizeof(sprite)))
            goto close;
    }

    memcpy(&icon[6], sprite, sizeof(sprite));
    /* The built-in Display Manager is &20000000 and Task Manager is &60000000. */
    r.r[0] = 0x40000001;
    r.r[1] = (int)icon;
    error = _kernel_swi(WIMP_CREATE_ICON | X_SWI, &r, &r);
    if (error) {
        ext_error(error->errmess);
        goto close;
    }
    app.icon = r.r[0];

    while (!app.quit) {
        PollResult event = poll_viewport(&app, 0, 0, NULL);

        if (event == POLL_FAILED || event == POLL_QUIT)
            break;
        if (event == POLL_APPLY) {
            unsigned previous[CHOICE_FIELDS];

            memcpy(previous, app.selected, sizeof(previous));
            memcpy(app.selected, app.pending, sizeof(app.selected));
            if (app.save_settings && !save_choices(&app)) {
                memcpy(app.selected, previous, sizeof(previous));
                if (app.choices >= 0)
                    ext_choice_reset(&app, app.selected);
                ext_error("ScreenExt could not save Choices.");
            }
        }
        if (event == POLL_TOGGLE) {
            unsigned previous[CHOICE_FIELDS];
            int again;

            if (app.restore_failed) {
                ext_error("Restore the primary desktop mode before extending it again.");
                continue;
            }
            do {
                int result;

                again = 0;
                app.failure = "The desktop extension stopped. See ExtLog inside !ScreenExt for details.";
                result = run_viewport(3, args, &app);
                if (app.quit)
                    break;
                if (result != EXIT_SUCCESS) {
                    if (app.trial_choices) {
                        memcpy(app.selected, previous, sizeof(previous));
                        app.trial_choices = 0;
                        if (app.choices >= 0)
                            ext_choice_reset(&app, app.selected);
                        again = !app.restore_failed;
                    }
                    if (app.failure)
                        ext_error(app.failure);
                } else if (app.apply && !app.restore_failed) {
                    if (!app.trial_choices)
                        memcpy(previous, app.selected, sizeof(previous));
                    memcpy(app.selected, app.pending, sizeof(app.selected));
                    app.trial_choices = 1;
                    again = 1;
                } else if (app.trial_choices) {
                    memcpy(app.selected, previous, sizeof(previous));
                    app.trial_choices = 0;
                }
            } while (again);
        }
    }

close:
    r.r[0] = task;
    r.r[1] = DESKTOP_TASK;
    _kernel_swi(WIMP_CLOSE_DOWN | X_SWI, &r, &r);
    return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "screenext"))
        return run_screenext(argv[2]);
    return run_viewport(argc, argv, NULL);
}
