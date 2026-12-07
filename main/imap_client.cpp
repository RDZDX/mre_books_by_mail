#include "imap_client.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define IMAP_LINE_CAPACITY 512
#define IMAP_COMMAND_CAPACITY 512
#define IMAP_TAG_PREFIX "MRE"

static unsigned long next_tag = 1;

static int valid_stream(const ImapStream *stream)
{
    return stream != NULL && stream->write_all != NULL && stream->read_line != NULL;
}

static int write_text(ImapStream *stream, const char *text)
{
    return stream->write_all(stream->context,
                             (const unsigned char *)text, strlen(text));
}

static int next_command_tag(char *tag, size_t capacity)
{
    int n = snprintf(tag, capacity, IMAP_TAG_PREFIX "%lu", next_tag++);
    return n > 0 && (size_t)n < capacity ? 0 : -1;
}

/* IMAP quoted strings cannot contain control characters; escape quote and slash. */
static int quote_argument(const char *input, char *output, size_t capacity)
{
    size_t used = 0;
    const unsigned char *p = (const unsigned char *)input;

    if (input == NULL || capacity < 3) return -1;
    output[used++] = '"';
    for (; *p != '\0'; ++p) {
        if (*p < 0x20 || *p == 0x7f) return -1;
        if (*p == '"' || *p == '\\') {
            if (used + 2 >= capacity) return -1;
            output[used++] = '\\';
        } else if (used + 1 >= capacity) {
            return -1;
        }
        output[used++] = (char)*p;
    }
    if (used + 2 > capacity) return -1;
    output[used++] = '"';
    output[used] = '\0';
    return 0;
}

/* Read until this command's tagged completion, ignoring untagged server data. */
static int command_complete(ImapStream *stream, const char *tag,
                            const char *success_status)
{
    char line[IMAP_LINE_CAPACITY];
    for (;;) {
        int result = stream->read_line(stream->context, line, sizeof(line));
        if (result != 1) return -1;
        line[sizeof(line) - 1] = '\0';
        if (strncmp(line, tag, strlen(tag)) == 0 &&
            (line[strlen(tag)] == ' ' || line[strlen(tag)] == '\t')) {
            const char *status = line + strlen(tag);
            while (*status == ' ' || *status == '\t') ++status;
            return strncmp(status, success_status, strlen(success_status)) == 0 &&
                   (status[strlen(success_status)] == '\0' ||
                    status[strlen(success_status)] == ' ')
                       ? 0 : -1;
        }
    }
}

static int run_simple_command(ImapStream *stream, const char *command)
{
    char tag[32];
    char line[IMAP_COMMAND_CAPACITY];
    if (next_command_tag(tag, sizeof(tag)) < 0) return -1;
    if (snprintf(line, sizeof(line), "%s %s\r\n", tag, command) >=
        (int)sizeof(line)) return -1;
    if (write_text(stream, line) < 0) return -1;
    return command_complete(stream, tag, "OK");
}

int imap_login(ImapStream *stream, const char *username, const char *password)
{
    char tag[32];
    char user[160];
    char pass[256];
    char command[IMAP_COMMAND_CAPACITY];

    if (!valid_stream(stream) || quote_argument(username, user, sizeof(user)) < 0 ||
        quote_argument(password, pass, sizeof(pass)) < 0 ||
        next_command_tag(tag, sizeof(tag)) < 0) return -1;

    if (snprintf(command, sizeof(command), "%s LOGIN %s %s\r\n",
                 tag, user, pass) >= (int)sizeof(command)) return -1;
    if (write_text(stream, command) < 0) return -1;
    return command_complete(stream, tag, "OK");
}

int imap_select_inbox(ImapStream *stream)
{
    if (!valid_stream(stream)) return -1;
    return run_simple_command(stream, "SELECT INBOX");
}

int imap_search_unseen(ImapStream *stream, unsigned long *ids,
                       size_t ids_capacity, size_t *ids_count)
{
    char tag[32];
    char line[IMAP_LINE_CAPACITY];
    size_t count = 0;
    int found_search = 0;

    if (!valid_stream(stream) || ids_count == NULL ||
        (ids_capacity != 0 && ids == NULL) ||
        next_command_tag(tag, sizeof(tag)) < 0) return -1;
    *ids_count = 0;

    {
        char command[64];
        if (snprintf(command, sizeof(command), "%s SEARCH UNSEEN\r\n", tag) >=
            (int)sizeof(command) || write_text(stream, command) < 0) return -1;
    }

    for (;;) {
        int result = stream->read_line(stream->context, line, sizeof(line));
        if (result != 1) return -1;
        line[sizeof(line) - 1] = '\0';

        if (strncmp(line, "* SEARCH", 8) == 0 &&
            (line[8] == '\0' || line[8] == ' ')) {
            const char *p = line + 8;
            found_search = 1;
            while (*p != '\0') {
                char *end;
                unsigned long id;
                while (*p == ' ') ++p;
                if (*p == '\0') break;
                if (*p < '0' || *p > '9') return -1;
                id = strtoul(p, &end, 10);
                if (end == p || id == 0) return -1;
                if (count < ids_capacity) ids[count] = id;
                ++count;
                p = end;
                if (*p != '\0' && *p != ' ') return -1;
            }
        }

        if (strncmp(line, tag, strlen(tag)) == 0 &&
            (line[strlen(tag)] == ' ' || line[strlen(tag)] == '\t')) {
            const char *status = line + strlen(tag);
            while (*status == ' ' || *status == '\t') ++status;
            if (strncmp(status, "OK", 2) != 0 ||
                (status[2] != '\0' && status[2] != ' ')) return -1;
            break;
        }
    }

    if (!found_search || count > ids_capacity) return -1;
    *ids_count = count;
    return 0;
}
