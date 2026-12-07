#include "imap_tls_transport.h"

#include <stdio.h>
#include <string.h>

#include "vmstdlib.h"
#include "vmsys.h"
#include "vmio.h"
#include "thread.h"

#define NET_OK 0
#define NET_CONNECTED 1
#define NET_FAILED -1
#define NET_DNS_FAILED -2

static ImapTlsTransport *active_transport;
static int active_apn = -1;
static volatile VMBOOL dns_done;
static vm_soc_dns_result dns_result;

static void set_error(ImapTlsTransport *t, const char *message)
{
    if (!t) return;
    strncpy(t->error, message, sizeof(t->error) - 1);
    t->error[sizeof(t->error) - 1] = '\0';
}

static int deadline_expired(const ImapTlsTransport *t)
{
    return (VMINT)(vm_get_tick_count() - t->deadline) >= 0;
}

static void reset_deadline(ImapTlsTransport *t)
{
    t->deadline = vm_get_tick_count() + IMAP_TLS_TIMEOUT_MS;
}

static int configure_default_apn(ImapTlsTransport *t)
{
    vm_apn_info_ext apn;
    memset(&apn, 0, sizeof(apn));
    if (vm_get_default_apn_info(&apn) == 0) {
        if (vm_dtacct_set(0, apn.apn_info_id) < 0) {
            set_error(t, "Could not select the phone's default data account");
            return -1;
        }
        active_apn = VM_APN_USER_DEFINE;
    } else {
        /* Compatibility fallback used by the MRE samples; operator-specific. */
        active_apn = VM_TCP_APN_CMNET;
    }
    return 0;
}

static VMINT dns_callback(vm_soc_dns_result *result)
{
    if (result) dns_result = *result;
    dns_done = VM_TRUE;
    return 0;
}

static int resolve_host(ImapTlsTransport *t, const char *host, char ip[16])
{
    VMINT rc;
    const unsigned char *address;

    memset(&dns_result, 0, sizeof(dns_result));
    dns_done = VM_FALSE;
    rc = vm_soc_get_host_by_name(active_apn, (VMCHAR *)host,
                                 &dns_result, dns_callback);
    if (rc == VM_E_SOC_WOULDBLOCK) {
        while (!dns_done) {
            if (deadline_expired(t)) {
                set_error(t, "DNS lookup timed out");
                return -1;
            }
            thread_next();
        }
    } else if (rc != VM_E_SOC_SUCCESS) {
        set_error(t, "DNS lookup failed");
        return -1;
    }

    if (dns_result.num <= 0) {
        set_error(t, "DNS returned no address");
        return -1;
    }
    address = (const unsigned char *)&dns_result.address[0];
    if (snprintf(ip, 16, "%u.%u.%u.%u", address[0], address[1],
                 address[2], address[3]) >= 16) {
        set_error(t, "Invalid DNS address");
        return -1;
    }
    return 0;
}

static void tcp_callback(VMINT handle, VMINT event)
{
    if (!active_transport || handle != active_transport->socket) return;
    if (event == VM_TCP_EVT_CONNECTED)
        active_transport->socket_event = NET_CONNECTED;
    else if (event == VM_TCP_EVT_HOST_NOT_FOUND)
        active_transport->socket_event = NET_DNS_FAILED;
    else if (event == VM_TCP_EVT_PIPE_BROKEN ||
             event == VM_TCP_EVT_PIPE_CLOSED)
        active_transport->socket_event = NET_FAILED;
}

static int tcp_connect(ImapTlsTransport *t, const char *ip)
{
    t->socket_event = 0;
    t->socket = vm_tcp_connect((char *)ip, IMAP_TLS_PORT, active_apn,
                               tcp_callback);
    if (t->socket < 0) {
        set_error(t, "Could not start TCP connection");
        return -1;
    }
    while (t->socket_event == 0) {
        if (deadline_expired(t)) {
            set_error(t, "TCP connection timed out");
            return -1;
        }
        thread_next();
    }
    if (t->socket_event != NET_CONNECTED) {
        set_error(t, t->socket_event == NET_DNS_FAILED ?
                  "TCP host lookup failed" : "TCP connection failed");
        return -1;
    }
    reset_deadline(t);
    return 0;
}

static int raw_read(void *context, unsigned char *buffer, size_t length)
{
    ImapTlsTransport *t = (ImapTlsTransport *)context;
    for (;;) {
        VMINT count = vm_tcp_read(t->socket, buffer, (VMUINT)length);
        if (count > 0) {
            reset_deadline(t);
            return count;
        }
        if (t->socket_event == NET_FAILED || deadline_expired(t)) return -1;
        thread_next();
    }
}

static int raw_write(void *context, const unsigned char *buffer, size_t length)
{
    ImapTlsTransport *t = (ImapTlsTransport *)context;
    size_t sent = 0;
    while (sent < length) {
        VMINT count = vm_tcp_write(t->socket,
            (void *)(buffer + sent), (VMUINT)(length - sent));
        if (count > 0) {
            sent += (size_t)count;
            reset_deadline(t);
        } else {
            if (t->socket_event == NET_FAILED || deadline_expired(t)) return -1;
            thread_next();
        }
    }
    return (int)sent;
}

static int stream_write(void *context, const unsigned char *data, size_t length)
{
    ImapTlsTransport *t = (ImapTlsTransport *)context;
    if (deadline_expired(t)) {
        set_error(t, "TLS write timed out");
        return -1;
    }
    if (br_sslio_write_all(&t->io, data, length) < 0 ||
        br_sslio_flush(&t->io) < 0) {
        int tls_error = br_ssl_engine_last_error(&t->client.eng);
        if (tls_error == 0 && deadline_expired(t))
            set_error(t, "TLS write timed out");
        else
            set_error(t, "TLS write failed");
        return -1;
    }
    return 0;
}

static int next_tls_byte(ImapTlsTransport *t, unsigned char *out)
{
    int count;
    if (deadline_expired(t)) {
        set_error(t, "IMAP read timed out");
        return -1;
    }
    count = br_sslio_read(&t->io, out, 1);
    if (count == 1) {
        reset_deadline(t);
        return 1;
    }
    if (deadline_expired(t)) set_error(t, "TLS read timed out");
    else set_error(t, "TLS read failed");
    return -1;
}

static int stream_read_line(void *context, char *line, size_t capacity)
{
    ImapTlsTransport *t = (ImapTlsTransport *)context;
    size_t used = 0;
    unsigned char c;

    if (!line || capacity < 2) return -1;
    for (;;) {
        if (t->have_first_byte) {
            c = t->first_byte;
            t->have_first_byte = VM_FALSE;
        } else if (next_tls_byte(t, &c) < 0) {
            return 0;
        }

        if (c == '\n') {
            if (used > 0 && line[used - 1] == '\r') --used;
            line[used] = '\0';
            return 1;
        }
        if (used + 1 >= capacity) {
            set_error(t, "IMAP line exceeds buffer limit");
            return -1;
        }
        line[used++] = (char)c;
    }
}

static unsigned long days_since_year_zero(int year, int month, int day)
{
    static const unsigned short days_before_month[12] =
        {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    unsigned long y = (unsigned long)year - 1;
    unsigned long days = 365UL * (y + 1) + y / 4 - y / 100 + y / 400;
    days += days_before_month[month - 1] + (unsigned long)day - 1;
    if (month > 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0))
        ++days;
    return days;
}

static int configure_tls(ImapTlsTransport *t, const char *host,
                         const br_x509_trust_anchor *anchors,
                         size_t anchor_count)
{
    vm_time_t now;
    if (!anchors || anchor_count == 0) {
        set_error(t, "No trusted CA certificates configured");
        return -1;
    }
    if (vm_get_time(&now) != 0 || now.year < 2020 || now.mon < 1 ||
        now.mon > 12 || now.day < 1 || now.day > 31) {
        set_error(t, "Set a valid phone date before using verified TLS");
        return -1;
    }

    br_ssl_client_init_full(&t->client, &t->x509, anchors, anchor_count);
    br_x509_minimal_set_time(&t->x509,
        days_since_year_zero(now.year, now.mon, now.day),
        now.hour * 3600UL + now.min * 60UL + now.sec);
    br_ssl_engine_set_buffer(&t->client.eng, t->io_buffer,
                             sizeof(t->io_buffer), 1);
    /* `host` configures SNI and BearSSL's certificate hostname check. */
    if (!br_ssl_client_reset(&t->client, host, 0)) {
        set_error(t, "Could not initialize TLS for server hostname");
        return -1;
    }
    br_sslio_init(&t->io, &t->client.eng, raw_read, t,
                  raw_write, t);

    /* Force TLS handshake/certificate validation before exposing stream. The
       byte is kept for the IMAP greeting line reader, so no protocol data is lost. */
    if (next_tls_byte(t, &t->first_byte) < 0) {
        int error = br_ssl_engine_last_error(&t->client.eng);
        if (error == BR_ERR_X509_NOT_TRUSTED)
            set_error(t, "Server certificate is not trusted");
        else if (error == BR_ERR_X509_BAD_SERVER_NAME)
            set_error(t, "Server certificate hostname mismatch");
        else if (error == BR_ERR_X509_EXPIRED)
            set_error(t, "Server certificate expired or phone date is wrong");
        else
            set_error(t, "Verified TLS handshake failed");
        return -1;
    }
    t->have_first_byte = VM_TRUE;
    return 0;
}

int imap_tls_open(ImapTlsTransport *t, const char *host,
                  const br_x509_trust_anchor *trust_anchors,
                  size_t trust_anchor_count, ImapStream *stream)
{
    char ip[16];
    if (!t || !host || !host[0] || !stream) return -1;
    memset(t, 0, sizeof(*t));
    t->socket = -1;
    stream->context = t;
    stream->write_all = stream_write;
    stream->read_line = stream_read_line;
    active_transport = t;
    reset_deadline(t);

    if (active_apn < 0 && configure_default_apn(t) < 0) goto fail;
    if (resolve_host(t, host, ip) < 0 || tcp_connect(t, ip) < 0) goto fail;
    if (configure_tls(t, host, trust_anchors, trust_anchor_count) < 0) goto fail;
    return 0;

fail:
    imap_tls_close(t);
    return -1;
}

void imap_tls_close(ImapTlsTransport *t)
{
    if (!t) return;
    if (t->socket >= 0) vm_tcp_close(t->socket);
    t->socket = -1;
    t->have_first_byte = VM_FALSE;
    if (active_transport == t) active_transport = NULL;
}

const char *imap_tls_error(const ImapTlsTransport *t)
{
    return t ? t->error : "Invalid IMAPS transport";
}
