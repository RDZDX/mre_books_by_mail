#ifndef MRE_BOOKS_BY_MAIL_IMAP_CLIENT_H
#define MRE_BOOKS_BY_MAIL_IMAP_CLIENT_H

#include <stddef.h>
#include "vmio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ImapStream {
    void *context;
    int (*write_all)(void *context, const unsigned char *data, size_t length);
    /* Read CRLF-delimited line without CRLF. 1=line, 0=EOF/timeout, <0=error. */
    int (*read_line)(void *context, char *line, size_t capacity);
    /* Read exactly length raw bytes; 0=success, <0=EOF/timeout/error. */
    int (*read_exact)(void *context, unsigned char *data, size_t length);
} ImapStream;

int imap_login(ImapStream *stream, const char *username, const char *password);
int imap_select_inbox(ImapStream *stream);
int imap_search_unseen(ImapStream *stream, unsigned long *ids,
                       size_t ids_capacity, size_t *ids_count);

#ifdef __cplusplus
}
#endif
#endif
