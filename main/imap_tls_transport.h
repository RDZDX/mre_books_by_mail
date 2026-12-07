#ifndef MRE_BOOKS_BY_MAIL_IMAP_TLS_TRANSPORT_H
#define MRE_BOOKS_BY_MAIL_IMAP_TLS_TRANSPORT_H

#include <stddef.h>
#include "bearssl.h"
#include "imap_client.h"
#include "vmsock.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IMAP_TLS_TIMEOUT_MS 45000
#define IMAP_TLS_PORT 993

/* One active transport per app instance (MRE socket callbacks are global). */
typedef struct ImapTlsTransport {
    VMINT socket;
    VMINT deadline;
    volatile VMINT socket_event;
    br_ssl_client_context client;
    br_x509_minimal_context x509;
    br_sslio_context io;
    unsigned char io_buffer[BR_SSL_BUFSIZE_BIDI];
    unsigned char first_byte;
    VMBOOL have_first_byte;
    char error[128];
} ImapTlsTransport;

/*
 * Connect to IMAPS and complete TLS verification before returning success.
 * `trust_anchors` must be a maintained CA bundle; host is used for SNI and
 * certificate hostname verification. Call from the app's network coroutine,
 * where thread_next() can yield while MRE callbacks run.
 */
int imap_tls_open(ImapTlsTransport *transport, const char *host,
                  const br_x509_trust_anchor *trust_anchors,
                  size_t trust_anchor_count, ImapStream *stream);
void imap_tls_close(ImapTlsTransport *transport);
const char *imap_tls_error(const ImapTlsTransport *transport);

#ifdef __cplusplus
}
#endif
#endif
