#include "books_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vmstdlib.h"
#include "vmsys.h"
#include "vmchset.h"

#define CONFIG_FILE_MAX 4096
#define CONFIG_LINE_MAX 256
#define CONFIG_ENTRIES_MAX 32
#define CONFIG_SECTION_MAX 24
#define CONFIG_KEY_MAX 32
#define CONFIG_VALUE_MAX 192

typedef struct ConfigEntry {
    char section[CONFIG_SECTION_MAX];
    char key[CONFIG_KEY_MAX];
    char value[CONFIG_VALUE_MAX];
} ConfigEntry;

static ConfigEntry entries[CONFIG_ENTRIES_MAX];
static unsigned entry_count;

static void copy_string(char *dst, size_t capacity, const char *src)
{
    size_t n;
    if (!capacity) return;
    n = strlen(src);
    if (n >= capacity) n = capacity - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static char *trim(char *text)
{
    char *end;
    while (*text == ' ' || *text == '\t') ++text;
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' ||
                          end[-1] == '\r' || end[-1] == '\n')) --end;
    *end = '\0';
    return text;
}

static int copy_config_value(char *out, size_t capacity, char *value)
{
    size_t in = 0, used = 0, n;
    value = trim(value);
    n = strlen(value);
    if (n >= 2 && value[0] == '"' && value[n - 1] == '"') {
        ++in;
        --n;
    }
    while (in < n) {
        char c = value[in++];
        if (c == '\\' && in < n && (value[in] == '\\' || value[in] == '"'))
            c = value[in++];
        if (used + 1 >= capacity) return -1;
        out[used++] = c;
    }
    out[used] = '\0';
    return 0;
}

static int parse_config(char *data)
{
    char section[CONFIG_SECTION_MAX] = "";
    char *line = data;
    entry_count = 0;
    memset(entries, 0, sizeof(entries));

    while (line && *line) {
        char *next = strchr(line, '\n');
        char *s;
        if (next) *next++ = '\0';
        s = trim(line);

        if (*s && *s != '#' && *s != ';') {
            if (*s == '[') {
                char *close = strchr(s + 1, ']');
                if (!close) return -1;
                *close = '\0';
                copy_string(section, sizeof(section), trim(s + 1));
            } else {
                char *equal = strchr(s, '=');
                if (!equal || entry_count >= CONFIG_ENTRIES_MAX) return -1;
                *equal = '\0';
                s = trim(s);
                if (!*s) return -1;
                copy_string(entries[entry_count].section,
                            sizeof(entries[entry_count].section), section);
                copy_string(entries[entry_count].key,
                            sizeof(entries[entry_count].key), s);
                if (copy_config_value(entries[entry_count].value,
                                      sizeof(entries[entry_count].value),
                                      equal + 1) < 0) return -1;
                ++entry_count;
            }
        }
        line = next;
    }
    return 0;
}

static const char *get_value(const char *section, const char *key,
                             const char *fallback)
{
    unsigned i;
    for (i = 0; i < entry_count; ++i) {
        if (strcmp(entries[i].section, section) == 0 &&
            strcmp(entries[i].key, key) == 0)
            return entries[i].value;
    }
    return fallback;
}

static int valid_host(const char *host)
{
    size_t i, n = strlen(host);
    if (!n || n >= BOOKS_CONFIG_HOST_MAX || host[0] == '.' || host[n - 1] == '.')
        return 0;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)host[i];
        if (!(isalnum(c) || c == '.' || c == '-')) return 0;
    }
    return 1;
}

static int valid_text_field(const char *text, size_t capacity)
{
    size_t i, n = strlen(text);
    if (!n || n >= capacity) return 0;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7f) return 0;
    }
    return 1;
}

static int valid_extensions(const char *extensions)
{
    const char *p = extensions;
    if (!*p) return 0;
    while (*p) {
        const char *start;
        size_t n;
        while (*p == ' ' || *p == ',') ++p;
        start = p;
        while (*p && *p != ',') ++p;
        n = (size_t)(p - start);
        while (n && (start[n - 1] == ' ' || start[n - 1] == '\t')) --n;
        if (n < 3 || start[0] != '.') return 0;
        while (n--) {
            unsigned char c = (unsigned char)*start++;
            if (!(isalnum(c) || c == '.')) return 0;
        }
    }
    return 1;
}

static int resolve_config_path(VMWSTR path, size_t path_bytes)
{
    VMWCHAR executable[BOOKS_CONFIG_PATH_MAX];
    VMINT length;
    vm_get_exec_filename(executable);
    executable[BOOKS_CONFIG_PATH_MAX - 1] = 0;
    length = vm_wstrlen(executable);
    if (length > 0) {
        VMINT i, dot = -1;
        for (i = 0; i < length; ++i) {
            if (executable[i] == '\\' || executable[i] == '/') dot = -1;
            else if (executable[i] == '.') dot = i;
        }
        if (dot >= 0) length = dot;
        if ((size_t)(length + 5) * sizeof(VMWCHAR) > path_bytes) return -1;
        executable[length++] = '.';
        executable[length++] = 't';
        executable[length++] = 'x';
        executable[length++] = 't';
        executable[length] = 0;
        vm_wstrcpy(path, executable);
        return 0;
    }

    {
        VMCHAR ascii[64];
        VMINT drive = vm_get_removable_driver();
        if (drive < 0) drive = vm_get_system_driver();
        snprintf(ascii, sizeof(ascii), "%c:\\mre_books_by_mail.txt", drive);
        return vm_ascii_to_ucs2(path, (VMINT)path_bytes, ascii) < 0 ? -1 : 0;
    }
}

static int write_template(const VMWSTR path)
{
    static const char template_text[] =
        "# BooksByMail configuration. Replace placeholders before connecting.\r\n"
        "# This file contains the IMAP password in plain text; protect the phone.\r\n"
        "[imap]\r\n"
        "host=\\\"imap.example.com\\\"\r\n"
        "port=993\r\n"
        "username=\\\"your-account@example.com\\\"\r\n"
        "password=\\\"YOUR_APP_PASSWORD\\\"\r\n"
        "max_age_days=30\r\n"
        "extensions=\\\".mobi,.epub,.pdf,.azw,.azw3\\\"\r\n";
    VMFILE file = vm_file_open((VMWSTR)path, MODE_CREATE_ALWAYS_WRITE, VM_TRUE);
    VMUINT written = 0;
    VMUINT length = (VMUINT)(sizeof(template_text) - 1);
    if (file < 0) return -1;
    if (vm_file_write(file, (void *)template_text, length, &written) < 0 ||
        written != length || vm_file_commit(file) != 0) {
        vm_file_close(file);
        return -1;
    }
    vm_file_close(file);
    return 0;
}

int books_config_load_or_create(BooksByMailConfig *config)
{
    VMFILE file;
    VMUINT file_size = 0, read_count = 0;
    char *data;
    const char *port_text, *age_text;
    char *end;
    long port;
    unsigned long age;
    int created = 0;

    if (!config || resolve_config_path(config->path, sizeof(config->path)) < 0)
        return -1;
    memset(config->imap_host, 0, sizeof(config->imap_host));
    memset(config->username, 0, sizeof(config->username));
    memset(config->password, 0, sizeof(config->password));
    memset(config->extensions, 0, sizeof(config->extensions));

    file = vm_file_open(config->path, MODE_READ, VM_TRUE);
    if (file < 0) {
        if (write_template(config->path) < 0) return -1;
        created = 1;
        file = vm_file_open(config->path, MODE_READ, VM_TRUE);
        if (file < 0) return -1;
    }

    if (vm_file_seek(file, 0, BASE_END) != 0) {
        vm_file_close(file);
        return -1;
    }
    {
        VMINT size = vm_file_tell(file);
        if (size < 0 || size > CONFIG_FILE_MAX ||
            vm_file_seek(file, 0, BASE_BEGIN) != 0) {
            vm_file_close(file);
            return -1;
        }
        file_size = (VMUINT)size;
    }
    data = (char *)vm_malloc(file_size + 1);
    if (!data) {
        vm_file_close(file);
        return -1;
    }
    if (file_size && (vm_file_read(file, data, file_size, &read_count) < 0 ||
                      read_count != file_size)) {
        vm_free(data);
        vm_file_close(file);
        return -1;
    }
    data[read_count] = '\0';
    vm_file_close(file);

    if (read_count >= 3 && (unsigned char)data[0] == 0xef &&
        (unsigned char)data[1] == 0xbb && (unsigned char)data[2] == 0xbf) {
        memmove(data, data + 3, read_count - 2);
    }
    if (parse_config(data) < 0) {
        vm_free(data);
        return -1;
    }

    copy_string(config->imap_host, sizeof(config->imap_host),
                get_value("imap", "host", "imap.example.com"));
    copy_string(config->username, sizeof(config->username),
                get_value("imap", "username", "your-account@example.com"));
    copy_string(config->password, sizeof(config->password),
                get_value("imap", "password", "YOUR_APP_PASSWORD"));
    copy_string(config->extensions, sizeof(config->extensions),
                get_value("imap", "extensions", ".mobi,.epub,.pdf,.azw,.azw3"));

    port_text = get_value("imap", "port", "993");
    port = strtol(port_text, &end, 10);
    if (!*port_text || *end || port < 1 || port > 65535) port = 993;
    config->imap_port = (int)port;

    age_text = get_value("imap", "max_age_days", "30");
    age = strtoul(age_text, &end, 10);
    if (!*age_text || *end || age > 3650) age = 30;
    config->max_age_days = (unsigned)age;

    vm_free(data);
    if (!valid_host(config->imap_host) ||
        !valid_text_field(config->username, sizeof(config->username)) ||
        !valid_text_field(config->password, sizeof(config->password)) ||
        !valid_extensions(config->extensions)) return -1;
    return created ? 0 : 1;
}
