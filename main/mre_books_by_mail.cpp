#include <stdio.h>
#include <string.h>

#include "vmchset.h"
#include "vmgraph.h"
#include "vmio.h"
#include "vmstdlib.h"
#include "vmsys.h"
#include "vmeditor.h"
#include "vmtimer.h"

#include "books_config.h"

#define MAX_BOOKS 128
#define MAX_FILENAME 128
#define MAX_PATH 260
#define PROGRESS_BAR_HEIGHT 5

typedef enum { UI_BROWSER, UI_MENU } UiMode;
typedef struct { VMWCHAR name[MAX_FILENAME]; } BookEntry;

static VMINT g_layer = -1;
static VMINT g_screen_w, g_screen_h, g_font_h, g_header_h, g_footer_h;
static VMINT g_softkey_h, g_selected, g_scroll, g_book_count, g_visible_rows;
static VMINT g_menu_selected, g_timer_id = -1;
static UiMode g_ui = UI_BROWSER;
static VMWCHAR g_folder[MAX_PATH];
static VMWCHAR g_status[160];
static char g_status_ascii[160] = "Ready";
static BookEntry g_books[MAX_BOOKS];
static BooksByMailConfig g_config;
static VMBOOL g_config_loaded = VM_FALSE;

/* Progress state is updated by the future IMAP worker, never by UI drawing. */
static volatile VMBOOL g_operation_busy = VM_FALSE;
static volatile VMBOOL g_progress_known = VM_FALSE;
static volatile VMUINT32 g_progress_done = 0;
static volatile VMUINT32 g_progress_total = 0;
static VMUINT32 g_animation_step = 0;

static vm_graphic_color rgb(VMUINT8 r, VMUINT8 g, VMUINT8 b)
{
    vm_graphic_color c;
    c.vm_color_565 = VM_COLOR_888_TO_565(r, g, b);
    c.vm_color_888 = ((VMUINT32)b << 16) | ((VMUINT32)g << 8) | r;
    return c;
}

static void ascii_text(VMWSTR dst, VMINT size, const char *src)
{
    if (dst && size > 0) vm_ascii_to_ucs2(dst, size, (VMSTR)(src ? src : ""));
}

static void set_status(const char *text)
{
    strncpy(g_status_ascii, text ? text : "", sizeof(g_status_ascii) - 1);
    g_status_ascii[sizeof(g_status_ascii) - 1] = '\0';
    ascii_text(g_status, sizeof(g_status), g_status_ascii);
}

static void progress_begin(const char *message)
{
    g_progress_done = 0;
    g_progress_total = 0;
    g_progress_known = VM_FALSE;
    g_operation_busy = VM_TRUE;
    set_status(message);
}

static void progress_update(VMUINT32 done, VMUINT32 total)
{
    g_progress_done = done;
    g_progress_total = total;
    g_progress_known = (total > 0) ? VM_TRUE : VM_FALSE;
}

static void progress_end(const char *message)
{
    g_operation_busy = VM_FALSE;
    g_progress_known = VM_FALSE;
    set_status(message);
}

static void create_book_folder(void)
{
    VMCHAR path[64];
    VMINT drive = vm_get_removable_driver();
    if (drive < 0) drive = vm_get_system_driver();
    sprintf(path, "%c:\\BooksByMail", drive);
    vm_ascii_to_ucs2(g_folder, sizeof(g_folder), path);
    vm_file_mkdir(g_folder);
}

static VMBOOL is_ebook_name(const VMWCHAR *name)
{
    VMINT n = vm_wstrlen((VMWSTR)name), i;
    char ascii[MAX_FILENAME];
    if (n <= 0 || n >= (VMINT)sizeof(ascii)) return VM_FALSE;
    for (i = 0; i < n; ++i) {
        VMWCHAR c = name[i];
        if (c >= 'A' && c <= 'Z') c += ('a' - 'A');
        ascii[i] = (char)c;
    }
    ascii[n] = '\0';
    return (n >= 5 && strcmp(ascii + n - 5, ".mobi") == 0) ||
           (n >= 5 && strcmp(ascii + n - 5, ".epub") == 0) ||
           (n >= 4 && strcmp(ascii + n - 4, ".pdf") == 0) ||
           (n >= 4 && strcmp(ascii + n - 4, ".azw") == 0) ||
           (n >= 5 && strcmp(ascii + n - 5, ".azw3") == 0);
}

static void refresh_books(void)
{
    VMWCHAR pattern[MAX_PATH], suffix[16];
    vm_fileinfo_ext info;
    VMINT find_handle;
    g_book_count = g_selected = g_scroll = 0;
    ascii_text(suffix, sizeof(suffix), "\\*.*");
    vm_wstrcpy(pattern, g_folder);
    vm_wstrcat(pattern, suffix);
    find_handle = vm_find_first_ext(pattern, &info);
    if (find_handle >= 0) {
        do {
            if (!(info.attributes & VM_FS_ATTR_DIR) &&
                is_ebook_name(info.filefullname) && g_book_count < MAX_BOOKS) {
                vm_wstrncpy(g_books[g_book_count].name,
                            info.filefullname, MAX_FILENAME - 1);
                g_books[g_book_count].name[MAX_FILENAME - 1] = 0;
                ++g_book_count;
            }
        } while (vm_find_next_ext(find_handle, &info) == 0);
        vm_find_close_ext(find_handle);
    }
}

static void draw_text(VMINT x, VMINT y, const char *text,
                      vm_graphic_color color)
{
    VMWCHAR wide[256];
    ascii_text(wide, sizeof(wide), text);
    vm_graphic_setcolor(&color);
    vm_graphic_textout_to_layer(g_layer, x, y, wide, vm_wstrlen(wide));
}

static void draw_progress_bar(void)
{
    VMINT x = 14, y = g_header_h + 48;
    VMINT width = g_screen_w - 28;
    VMINT fill;
    vm_graphic_color track = rgb(205, 205, 205);
    vm_graphic_color accent = rgb(225, 90, 0);
    if (width <= 0) return;
    vm_graphic_setcolor(&track);
    vm_graphic_fill_rect_ex(g_layer, x, y, width, PROGRESS_BAR_HEIGHT);
    if (g_progress_known && g_progress_total > 0) {
        VMUINT32 done = g_progress_done > g_progress_total ?
                        g_progress_total : g_progress_done;
        fill = (VMINT)(((unsigned long long)width * done) / g_progress_total);
        if (fill > 0) {
            vm_graphic_setcolor(&accent);
            vm_graphic_fill_rect_ex(g_layer, x, y, fill, PROGRESS_BAR_HEIGHT);
        }
    } else {
        VMINT segment = width / 5;
        VMINT travel;
        VMINT left;
        if (segment < 8) segment = 8;
        if (segment > width) segment = width;
        travel = width - segment;
        left = travel > 0 ? (VMINT)(g_animation_step % (travel + 1)) : 0;
        vm_graphic_setcolor(&accent);
        vm_graphic_fill_rect_ex(g_layer, x + left, y, segment, PROGRESS_BAR_HEIGHT);
    }
}

static void update_scroll(void)
{
    if (g_book_count <= 0) { g_selected = g_scroll = 0; return; }
    if (g_selected < 0) g_selected = 0;
    if (g_selected >= g_book_count) g_selected = g_book_count - 1;
    if (g_selected < g_scroll) g_scroll = g_selected;
    if (g_visible_rows > 0 && g_selected >= g_scroll + g_visible_rows)
        g_scroll = g_selected - g_visible_rows + 1;
}

static void render_screen(void)
{
    VMINT i, footer_y, row_h, body_h, content_y;
    vm_graphic_color bg = rgb(255, 255, 255);
    vm_graphic_color header = rgb(35, 39, 48);
    vm_graphic_color text = rgb(245, 245, 245);
    vm_graphic_color dark = rgb(25, 25, 25);
    vm_graphic_color selected = rgb(90, 130, 170);
    vm_graphic_color popup = rgb(45, 49, 58);

    if (g_layer < 0) return;
    vm_graphic_active_layer(g_layer);
    vm_graphic_set_font(VM_SMALL_FONT);
    vm_graphic_setcolor(&bg);
    vm_graphic_fill_rect_ex(g_layer, 0, 0, g_screen_w, g_screen_h);
    vm_graphic_setcolor(&header);
    vm_graphic_fill_rect_ex(g_layer, 0, 0, g_screen_w, g_header_h);
    {
        char title[64];
        sprintf(title, "BooksByMail (%d)", g_book_count);
        draw_text(8, (g_header_h - g_font_h) / 2 + 3, title, text);
    }

    if (g_operation_busy) {
        draw_text(8, g_header_h + 18, g_status_ascii, dark);
        draw_progress_bar();
        if (g_progress_known && g_progress_total > 0) {
            char amount[48];
            sprintf(amount, "%lu / %lu bytes", (unsigned long)g_progress_done,
                    (unsigned long)g_progress_total);
            draw_text(8, g_header_h + 62, amount, dark);
        }
    } else {
        footer_y = g_screen_h - g_footer_h;
        row_h = g_font_h + 6;
        content_y = g_header_h + g_font_h + 6;
        body_h = footer_y - content_y;
        g_visible_rows = body_h > 0 ? body_h / row_h : 1;
        if (g_visible_rows < 1) g_visible_rows = 1;
        if (g_status_ascii[0] && strcmp(g_status_ascii, "Ready") != 0)
            draw_text(8, g_header_h + 2, g_status_ascii, dark);

        if (g_book_count == 0) {
            draw_text(8, content_y + 4, "No ebook files found.", dark);
            draw_text(8, content_y + 4 + row_h, "Use Options to configure IMAP.", dark);
        } else {
            vm_graphic_set_font(VM_MEDIUM_FONT);
            for (i = 0; i < g_visible_rows; ++i) {
                VMINT index = g_scroll + i, y = content_y + i * row_h;
                VMWCHAR dots[4];
                if (index >= g_book_count) break;
                if (index == g_selected) {
                    vm_graphic_setcolor(&selected);
                    vm_graphic_fill_rect_ex(g_layer, 3, y, g_screen_w - 6, row_h);
                }
                ascii_text(dots, sizeof(dots), "...");
                vm_graphic_show_truncated_text(g_layer, 8, y + 5,
                    g_screen_w - 16, g_books[index].name, dots, 0,
                    index == g_selected ? text.vm_color_565 : dark.vm_color_565);
            }
        }

        vm_graphic_setcolor(&header);
        vm_graphic_fill_rect_ex(g_layer, 0, footer_y, g_screen_w, g_footer_h);
        vm_graphic_set_font(VM_SMALL_FONT);
        draw_text(3, footer_y + (g_footer_h - g_font_h) / 2 + 5,
                  g_ui == UI_BROWSER ? "Options" : "Back", text);
        draw_text((g_screen_w - 40) / 2,
                  footer_y + (g_footer_h - g_font_h) / 2 + 5,
                  g_ui == UI_BROWSER ? "Fetch" : "Choose", text);
        draw_text(g_screen_w - 30, footer_y + (g_footer_h - g_font_h) / 2 + 5,
                  g_ui == UI_BROWSER ? "Exit" : "Back", text);

        if (g_ui == UI_MENU) {
            VMINT menu_y = g_screen_h - 3 * g_softkey_h;
            const char *items[] = {"Fetch mail", "Refresh files", "Settings"};
            vm_graphic_setcolor(&popup);
            vm_graphic_fill_rect_ex(g_layer, 0, menu_y, g_screen_w, 3 * g_softkey_h);
            vm_graphic_set_font(VM_MEDIUM_FONT);
            for (i = 0; i < 3; ++i) {
                VMINT y = menu_y + i * g_softkey_h;
                if (i == g_menu_selected) {
                    vm_graphic_setcolor(&selected);
                    vm_graphic_fill_rect_ex(g_layer, 0, y, g_screen_w, g_softkey_h);
                }
                draw_text(8, y + (g_softkey_h - g_font_h) / 2, items[i], text);
            }
        }
    }
    {
        VMINT layer = g_layer;
        vm_graphic_flush_layer(&layer, 1);
    }
}

/* This step only loads/creates runtime settings. Network login and FETCH are
   intentionally separate until the verified-IMAPS worker is wired in. */
static void fetch_mail(void)
{
    int result;
    if (g_operation_busy) return;
    progress_begin("Loading IMAP config...");
    render_screen();
    result = books_config_load_or_create(&g_config);
    if (result == 1) {
        g_config_loaded = VM_TRUE;
        progress_end("Config loaded; IMAP worker not connected");
    } else if (result == 0) {
        g_config_loaded = VM_FALSE;
        progress_end("Config created; edit the .txt file");
    } else {
        g_config_loaded = VM_FALSE;
        progress_end("Config error; check file and values");
    }
    g_ui = UI_BROWSER;
    render_screen();
}

static void activate_menu(void)
{
    switch (g_menu_selected) {
        case 0: fetch_mail(); break;
        case 1:
            refresh_books();
            set_status("Files refreshed");
            g_ui = UI_BROWSER;
            render_screen();
            break;
        case 2:
            if (books_config_load_or_create(&g_config) >= 0)
                set_status("Edit app .txt config for IMAP");
            else
                set_status("Config error; check app .txt file");
            g_ui = UI_BROWSER;
            render_screen();
            break;
    }
}

static void handle_key(VMINT event, VMINT keycode)
{
    if (event != VM_KEY_EVENT_DOWN && event != VM_KEY_EVENT_REPEAT) return;
    if (g_operation_busy) return;
    if (g_ui == UI_MENU) {
        if (keycode == VM_KEY_UP) g_menu_selected = (g_menu_selected + 2) % 3;
        else if (keycode == VM_KEY_DOWN) g_menu_selected = (g_menu_selected + 1) % 3;
        else if (keycode == VM_KEY_OK || keycode == VM_KEY_LEFT_SOFTKEY)
            activate_menu();
        else if (keycode == VM_KEY_RIGHT_SOFTKEY || keycode == VM_KEY_CLEAR)
            g_ui = UI_BROWSER;
        render_screen();
        return;
    }
    if (keycode == VM_KEY_LEFT_SOFTKEY) {
        g_menu_selected = 0;
        g_ui = UI_MENU;
    } else if (keycode == VM_KEY_RIGHT_SOFTKEY || keycode == VM_KEY_CLEAR ||
               keycode == VM_KEY_BACK) {
        vm_exit_app();
        return;
    } else if (keycode == VM_KEY_UP) {
        if (g_selected > 0) --g_selected;
    } else if (keycode == VM_KEY_DOWN) {
        if (g_selected + 1 < g_book_count) ++g_selected;
    } else if (keycode == VM_KEY_OK) {
        fetch_mail();
        return;
    }
    update_scroll();
    render_screen();
}

static void progress_timer(VMINT timer_id)
{
    (void)timer_id;
    if (g_operation_busy) {
        g_animation_step += 12;
        render_screen();
    }
}

static void handle_sysevt(VMINT message, VMINT param)
{
    (void)param;
    switch (message) {
        case VM_MSG_CREATE:
            g_font_h = vm_graphic_get_character_height();
            if (g_font_h <= 0) g_font_h = 14;
            g_softkey_h = vm_editor_get_softkey_height();
            if (g_softkey_h <= 0) g_softkey_h = 24;
            g_header_h = g_softkey_h;
            g_footer_h = g_softkey_h;
            g_screen_w = vm_graphic_get_screen_width();
            g_screen_h = vm_graphic_get_screen_height();
            g_layer = vm_graphic_create_layer(0, 0, g_screen_w, g_screen_h, -1);
            create_book_folder();
            set_status("Ready");
            refresh_books();
            g_timer_id = vm_create_timer(250, progress_timer);
            render_screen();
            break;
        case VM_MSG_ACTIVE:
        case VM_MSG_PAINT:
            render_screen();
            break;
        case VM_MSG_INACTIVE:
            if (g_layer >= 0) vm_graphic_delete_layer(g_layer);
            g_layer = -1;
            break;
        case VM_MSG_QUIT:
            if (g_timer_id >= 0) vm_delete_timer(g_timer_id);
            g_timer_id = -1;
            if (g_layer >= 0) vm_graphic_delete_layer(g_layer);
            g_layer = -1;
            break;
    }
}

void vm_main(void)
{
    g_selected = g_scroll = g_book_count = 0;
    g_visible_rows = 1;
    g_menu_selected = 0;
    g_config_loaded = VM_FALSE;
    set_status("Ready");
    vm_reg_sysevt_callback(handle_sysevt);
    vm_reg_keyboard_callback(handle_key);
}
