#include <stdio.h>
#include <string.h>

#include "vmchset.h"
#include "vmgraph.h"
#include "vmio.h"
#include "vmstdlib.h"
#include "vmsys.h"
#include "vmeditor.h"

#include "imap_client.h"

#define MAX_BOOKS 128
#define MAX_FILENAME 128
#define MAX_PATH 260

typedef enum {
    UI_BROWSER,
    UI_MENU,
    UI_CONFIRM_FETCH
} UiMode;

typedef struct {
    VMWCHAR name[MAX_FILENAME];
} BookEntry;

static VMINT g_layer = -1;
static VMINT g_screen_w;
static VMINT g_screen_h;
static VMINT g_font_h;
static VMINT g_header_h;
static VMINT g_footer_h;
static VMINT g_softkey_h;
static VMINT g_selected;
static VMINT g_scroll;
static VMINT g_book_count;
static VMINT g_visible_rows;
static VMINT g_menu_selected;
static UiMode g_ui;
static VMWCHAR g_folder[MAX_PATH];
static VMWCHAR g_status[160];
static BookEntry g_books[MAX_BOOKS];

static vm_graphic_color rgb(VMUINT8 r, VMUINT8 g, VMUINT8 b)
{
    vm_graphic_color c;
    c.vm_color_565 = VM_COLOR_888_TO_565(r, g, b);
    c.vm_color_888 = ((VMUINT32)b << 16) | ((VMUINT32)g << 8) | r;
    return c;
}

static void ascii_text(VMWSTR dst, VMINT size, const char *src)
{
    if (!dst || size <= 0) return;
    vm_ascii_to_ucs2(dst, size, (VMSTR)(src ? src : ""));
}

static void set_status(const char *text)
{
    ascii_text(g_status, sizeof(g_status), text);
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
    VMINT n = vm_wstrlen((VMWSTR)name);
    char ascii[MAX_FILENAME];
    VMINT i;

    if (n <= 0 || n >= (VMINT)sizeof(ascii)) return VM_FALSE;
    for (i = 0; i < n; ++i) {
        VMWCHAR c = name[i];
        if (c >= 'A' && c <= 'Z') c += ('a' - 'A');
        ascii[i] = (char)c;
    }
    ascii[n] = '\0';

    return strstr(ascii, ".mobi") == ascii + n - 5 ||
           strstr(ascii, ".epub") == ascii + n - 5 ||
           strstr(ascii, ".pdf") == ascii + n - 4 ||
           strstr(ascii, ".azw") == ascii + n - 4 ||
           strstr(ascii, ".azw3") == ascii + n - 5;
}

static void refresh_books(void)
{
    VMWCHAR pattern[MAX_PATH];
    VMWCHAR suffix[16];
    vm_fileinfo_ext info;
    VMINT find_handle;

    g_book_count = 0;
    g_selected = 0;
    g_scroll = 0;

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

static void draw_truncated(VMINT x, VMINT y, VMWSTR text,
                           VMINT width, vm_graphic_color color)
{
    VMWCHAR dots[4];
    ascii_text(dots, sizeof(dots), "");
    vm_graphic_show_truncated_text(g_layer, x, y, width, text,
                                   dots, 0, color.vm_color_565);
}

static void update_scroll(void)
{
    if (g_book_count <= 0) {
        g_selected = 0;
        g_scroll = 0;
        return;
    }
    if (g_selected < 0) g_selected = 0;
    if (g_selected >= g_book_count) g_selected = g_book_count - 1;
    if (g_selected < g_scroll) g_scroll = g_selected;
    if (g_visible_rows > 0 && g_selected >= g_scroll + g_visible_rows)
        g_scroll = g_selected - g_visible_rows + 1;
}

static void render_screen(void)
{
    VMINT i;
    VMINT footer_y;
    VMINT row_h;
    VMINT body_h;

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

    footer_y = g_screen_h - g_footer_h;
    row_h = g_font_h + 6;
    body_h = footer_y - g_header_h;
    g_visible_rows = body_h > 0 ? body_h / row_h : 1;
    if (g_visible_rows < 1) g_visible_rows = 1;

    if (g_book_count == 0) {
        draw_text(8, g_header_h + 12, "No ebook files found.", dark);
        draw_text(8, g_header_h + 12 + row_h,
                  "Press Fetch to search IMAP.", dark);
    } else {
        vm_graphic_set_font(VM_MEDIUM_FONT);
        for (i = 0; i < g_visible_rows; ++i) {
            VMINT index = g_scroll + i;
            VMINT y = g_header_h + i * row_h;
            if (index >= g_book_count) break;
            if (index == g_selected) {
                vm_graphic_setcolor(&selected);
                vm_graphic_fill_rect_ex(g_layer, 3, y,
                                        g_screen_w - 6, row_h);
            }
            draw_truncated(8, y + 5, g_books[index].name,
                           g_screen_w - 16,
                           index == g_selected ? text : dark);
        }
    }

    vm_graphic_setcolor(&header);
    vm_graphic_fill_rect_ex(g_layer, 0, footer_y,
                            g_screen_w, g_footer_h);
    vm_graphic_set_font(VM_SMALL_FONT);
    draw_text(3, footer_y + (g_footer_h - g_font_h) / 2 + 5,
              g_ui == UI_BROWSER ? "Options" : "Back", text);
    draw_text((g_screen_w - 40) / 2,
              footer_y + (g_footer_h - g_font_h) / 2 + 5,
              g_ui == UI_BROWSER ? "Fetch" : "Choose", text);
    draw_text(g_screen_w - 30,
              footer_y + (g_footer_h - g_font_h) / 2 + 5,
              g_ui == UI_BROWSER ? "Exit" : "Back", text);

    if (g_ui == UI_MENU) {
        VMINT menu_y = g_screen_h - 3 * g_softkey_h;
        const char *items[] = {"Fetch mail", "Refresh files", "Settings"};
        vm_graphic_setcolor(&popup);
        vm_graphic_fill_rect_ex(g_layer, 0, menu_y,
                                g_screen_w, 3 * g_softkey_h);
        vm_graphic_set_font(VM_MEDIUM_FONT);
        for (i = 0; i < 3; ++i) {
            VMINT y = menu_y + i * g_softkey_h;
            if (i == g_menu_selected) {
                vm_graphic_setcolor(&selected);
                vm_graphic_fill_rect_ex(g_layer, 0, y,
                                        g_screen_w, g_softkey_h);
            }
            draw_text(8, y + (g_softkey_h - g_font_h) / 2,
                      items[i], text);
        }
    }

    if (g_ui == UI_CONFIRM_FETCH) {
        VMINT box_y = g_screen_h - 5 * g_softkey_h;
        vm_graphic_setcolor(&popup);
        vm_graphic_fill_rect_ex(g_layer, 0, box_y,
                                g_screen_w, 5 * g_softkey_h);
        draw_text(8, box_y + g_softkey_h, "Fetch from IMAP?", text);
        draw_text(8, box_y + 2 * g_softkey_h,
                  g_status[0] ? (const char *)"Configure account" : "OK: fetch",
                  text);
    }

    {
        VMINT layer = g_layer;
        vm_graphic_flush_layer(&layer, 1);
    }
}

static void fetch_mail(void)
{
    set_status("IMAP/TLS adapter not connected");
    g_ui = UI_BROWSER;
    render_screen();
}

static void activate_menu(void)
{
    switch (g_menu_selected) {
        case 0:
            fetch_mail();
            break;
        case 1:
            refresh_books();
            set_status("Files refreshed");
            g_ui = UI_BROWSER;
            render_screen();
            break;
        case 2:
            set_status("Account settings: not implemented");
            g_ui = UI_BROWSER;
            render_screen();
            break;
    }
}

static void handle_key(VMINT event, VMINT keycode)
{
    if (event != VM_KEY_EVENT_DOWN && event != VM_KEY_EVENT_REPEAT) return;

    if (g_ui == UI_CONFIRM_FETCH) {
        if (keycode == VM_KEY_OK || keycode == VM_KEY_LEFT_SOFTKEY)
            fetch_mail();
        else {
            g_ui = UI_BROWSER;
            render_screen();
        }
        return;
    }

    if (g_ui == UI_MENU) {
        if (keycode == VM_KEY_UP)
            g_menu_selected = (g_menu_selected + 2) % 3;
        else if (keycode == VM_KEY_DOWN)
            g_menu_selected = (g_menu_selected + 1) % 3;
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
    } else if (keycode == VM_KEY_RIGHT_SOFTKEY ||
               keycode == VM_KEY_CLEAR || keycode == VM_KEY_BACK) {
        vm_exit_app();
        return;
    } else if (keycode == VM_KEY_UP) {
        if (g_selected > 0) --g_selected;
    } else if (keycode == VM_KEY_DOWN) {
        if (g_selected + 1 < g_book_count) ++g_selected;
    } else if (keycode == VM_KEY_OK || keycode == VM_KEY_CENTER_SOFTKEY) {
        g_ui = UI_CONFIRM_FETCH;
    }

    update_scroll();
    render_screen();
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
            render_screen();
            break;

        case VM_MSG_ACTIVE:
        case VM_MSG_PAINT:
            render_screen();
            break;

        case VM_MSG_QUIT:
            if (g_layer >= 0) vm_graphic_delete_layer(g_layer);
            g_layer = -1;
            break;
    }
}

void vm_main(void)
{
    g_selected = 0;
    g_scroll = 0;
    g_book_count = 0;
    g_visible_rows = 1;
    g_menu_selected = 0;
    g_ui = UI_BROWSER;
    g_status[0] = 0;
    vm_reg_sysevt_callback(handle_sysevt);
    vm_reg_keyboard_callback(handle_key);
}
