#ifndef MRE_BOOKS_BY_MAIL_IMAP_CLIENT_H
#define MRE_BOOKS_BY_MAIL_IMAP_CLIENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Minimal line-oriented IMAP transport interface.
 * Implement this over an authenticated TLS stream, not a raw TCP socket.
 * Return 0 on success and a negative value on failure.
 */
typedef struct ImapStream {
    void *context;
    int (*write_all)(void *context, const unsigned char *data, size_t length);
    /* Read one CRLF-terminated protocol line; remove CRLF and NUL-terminate.
       Return 1 for a line, 0 on timeout/EOF, and a negative value on error. */
    int (*read_line)(void *context, char *line, size_t capacity);
} ImapStream;

/* Use a unique tag prefix per connection. Credentials are never logged. */
int imap_login(ImapStream *stream, const char *username, const char *password);
int imap_select_inbox(ImapStream *stream);
/* Returns the count of IDs copied to ids; IDs are positive message sequence IDs. */
int imap_search_unseen(ImapStream *stream, unsigned long *ids,
                       size_t ids_capacity, size_t *ids_count);

#ifdef __cplusplus
}
#endif
#endif
