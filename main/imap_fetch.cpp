#include "imap_fetch.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "vmchset.h"
#include "vmio.h"
#include "vmstdlib.h"
#include <strings.h>

#define FETCH_LINE_MAX 768
#define MIME_FIELD_MAX 384
#define MIME_FILENAME_MAX 128
#define MIME_HEADER_TOTAL_MAX 8192
#define MESSAGE_LITERAL_MAX (16UL * 1024UL * 1024UL)
#define ATTACHMENT_MAX (8UL * 1024UL * 1024UL)
#define IMAP_TAG_MAX 32
#define MIME_PART_MAX 64

typedef struct {
    ImapStream *stream;
    unsigned long left;
} LiteralReader;

typedef struct {
    char content_type[MIME_FIELD_MAX];
    char disposition[MIME_FIELD_MAX];
    char transfer_encoding[48];
    char filename[MIME_FILENAME_MAX];
} MimeHeaders;

typedef struct {
    VMFILE file;
    VMWCHAR temporary_path[260];
    VMWCHAR final_path[260];
    unsigned long written;
    unsigned long sequence;
    unsigned part;
} AttachmentWriter;

static unsigned long fetch_tag = 1000;

static int ascii_equal_ci(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        ++a; ++b;
    }
    return *a == '\0' && *b == '\0';
}

static int starts_ci(const char *text, const char *prefix)
{
    while (*prefix) {
        if (!*text || tolower((unsigned char)*text) !=
                      tolower((unsigned char)*prefix)) return 0;
        ++text; ++prefix;
    }
    return 1;
}

static int stream_line(ImapStream *stream, char *line, size_t capacity)
{
    if (!stream || !stream->read_line) return -1;
    return stream->read_line(stream->context, line, capacity);
}

static int literal_read_byte(LiteralReader *reader, unsigned char *byte)
{
    if (reader->left == 0) return 0;
    if (!reader->stream->read_exact ||
        reader->stream->read_exact(reader->stream->context, byte, 1) < 0)
        return -1;
    --reader->left;
    return 1;
}

/* Returns 1 for a line, 0 at literal end, and -1 for malformed/failed input. */
static int literal_read_line(LiteralReader *reader, char *line, size_t capacity,
                             size_t *line_length)
{
    size_t used = 0;
    unsigned char c;
    int rc;
    if (!line || capacity < 2) return -1;

    while ((rc = literal_read_byte(reader, &c)) > 0) {
        if (c == '\n') {
            if (used && line[used - 1] == '\r') --used;
            line[used] = '\0';
            if (line_length) *line_length = used;
            return 1;
        }
        if (used + 1 >= capacity) return -1;
        line[used++] = (char)c;
    }
    if (rc < 0) return -1;
    if (used == 0) return 0;
    line[used] = '\0';
    if (line_length) *line_length = used;
    return 1;
}

static void copy_trimmed(char *dst, size_t dst_size, const char *src)
{
    size_t n;
    if (!dst_size) return;
    while (*src == ' ' || *src == '\t') ++src;
    n = strlen(src);
    while (n && (src[n - 1] == ' ' || src[n - 1] == '\t')) --n;
    if (n >= dst_size) n = dst_size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int parse_mime_headers(LiteralReader *reader, MimeHeaders *headers)
{
    char line[FETCH_LINE_MAX];
    char *current = NULL;
    unsigned total = 0;
    int rc;

    memset(headers, 0, sizeof(*headers));
    while ((rc = literal_read_line(reader, line, sizeof(line), NULL)) > 0) {
        char *colon;
        char *value;
        char *target = NULL;
        size_t used, add;

        total += (unsigned)strlen(line) + 2;
        if (total > MIME_HEADER_TOTAL_MAX) return -1;
        if (line[0] == '\0') return 0;

        if (line[0] == ' ' || line[0] == '\t') {
            if (!current) continue;
            value = line;
            while (*value == ' ' || *value == '\t') ++value;
            used = strlen(current);
            add = strlen(value);
            if (used + add + 2 >= MIME_FIELD_MAX) return -1;
            current[used++] = ' ';
            memcpy(current + used, value, add + 1);
            continue;
        }

        colon = strchr(line, ':');
        if (!colon) return -1;
        *colon = '\0';
        value = colon + 1;
        if (ascii_equal_ci(line, "Content-Type")) target = headers->content_type;
        else if (ascii_equal_ci(line, "Content-Disposition")) target = headers->disposition;
        else if (ascii_equal_ci(line, "Content-Transfer-Encoding")) target = headers->transfer_encoding;
        current = target;
        if (target) copy_trimmed(target, MIME_FIELD_MAX, value);
    }
    return rc == 0 ? -1 : -1; /* A MIME header block must end with an empty line. */
}

static int parameter_value(const char *header, const char *name,
                           char *out, size_t capacity)
{
    size_t name_len = strlen(name);
    const char *p = header;
    if (!capacity) return 0;
    out[0] = '\0';

    while ((p = strchr(p, ';')) != NULL) {
        const char *key;
        const char *end;
        size_t key_len;
        ++p;
        while (*p == ' ' || *p == '\t') ++p;
        key = p;
        while (*p && *p != '=' && *p != ';' && *p != ' ' && *p != '\t') ++p;
        key_len = (size_t)(p - key);
        while (*p == ' ' || *p == '\t') ++p;
        if (*p != '=') continue;
        ++p;
        while (*p == ' ' || *p == '\t') ++p;
        if (key_len != name_len || strncasecmp(key, name, name_len) != 0) {
            if (*p == '"') {
                ++p;
                while (*p && *p != '"') { if (*p == '\\' && p[1]) ++p; ++p; }
                if (*p == '"') ++p;
            } else while (*p && *p != ';') ++p;
            continue;
        }
        if (*p == '"') {
            ++p; end = p;
            while (*end && *end != '"') { if (*end == '\\' && end[1]) ++end; ++end; }
            {
                size_t n = (size_t)(end - p), i, o = 0;
                for (i = 0; i < n && o + 1 < capacity; ++i) {
                    if (p[i] == '\\' && i + 1 < n) ++i;
                    out[o++] = p[i];
                }
                out[o] = '\0';
            }
        } else {
            end = p;
            while (*end && *end != ';' && *end != ' ' && *end != '\t') ++end;
            copy_trimmed(out, capacity, p);
            if (strlen(out) > (size_t)(end - p)) out[end - p] = '\0';
        }
        return out[0] != '\0';
    }
    return 0;
}

static int accepted_ebook_extension(const char *filename)
{
    const char *dot = strrchr(filename, '.');
    if (!dot) return 0;
    return ascii_equal_ci(dot, ".mobi") || ascii_equal_ci(dot, ".epub") ||
           ascii_equal_ci(dot, ".pdf") || ascii_equal_ci(dot, ".azw") ||
           ascii_equal_ci(dot, ".azw3");
}

/* Reject path syntax and non-portable characters instead of trusting mail data. */
static int safe_filename(char *filename)
{
    size_t i, n = strlen(filename);
    if (!n || n >= MIME_FILENAME_MAX || filename[0] == '.' ||
        !accepted_ebook_extension(filename)) return 0;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)filename[i];
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int make_path(VMWSTR out, size_t out_bytes, const VMWSTR folder,
                     const char *name)
{
    VMWCHAR wide_name[MIME_FILENAME_MAX];
    VMWCHAR slash[2];
    size_t folder_chars, name_bytes = (strlen(name) + 1) * sizeof(VMWCHAR);
    if (!out || !folder || name_bytes > sizeof(wide_name)) return -1;
    folder_chars = (size_t)vm_wstrlen((VMWSTR)folder);
    if ((folder_chars + strlen(name) + 2) * sizeof(VMWCHAR) > out_bytes) return -1;
    if (vm_ascii_to_ucs2(wide_name, sizeof(wide_name), (VMSTR)name) < 0) return -1;
    vm_ascii_to_ucs2(slash, sizeof(slash), (VMSTR)"\\");
    vm_wstrcpy(out, (VMWSTR)folder);
    vm_wstrcat(out, slash);
    vm_wstrcat(out, wide_name);
    return 0;
}

static int choose_final_path(const VMWSTR folder, const char *filename,
                             unsigned sequence, unsigned part,
                             VMWSTR final_path, size_t path_bytes,
                             VMWSTR temp_path)
{
    char candidate[MIME_FILENAME_MAX + 24];
    unsigned suffix;
    VMFILE existing;

    snprintf(candidate, sizeof(candidate), ".bmail_%lu_%u.part",
             sequence, part);
    if (make_path(temp_path, path_bytes, folder, candidate) < 0) return -1;

    for (suffix = 0; suffix < 1000; ++suffix) {
        if (suffix == 0) snprintf(candidate, sizeof(candidate), "%s", filename);
        else {
            const char *dot = strrchr(filename, '.');
            size_t stem = dot ? (size_t)(dot - filename) : strlen(filename);
            if (stem > MIME_FILENAME_MAX - 16) return -1;
            snprintf(candidate, sizeof(candidate), "%.*s_%u%s", (int)stem,
                     filename, suffix, dot ? dot : "");
        }
        if (make_path(final_path, path_bytes, folder, candidate) < 0) return -1;
        existing = vm_file_open(final_path, MODE_READ, VM_TRUE);
        if (existing < 0) return 0;
        vm_file_close(existing);
    }
    return -1;
}

//static int writer_open(AttachmentWriter *writer, const VMWCHAR *folder,
static int writer_open(AttachmentWriter *writer, const VMWSTR folder,
                       const char *filename, unsigned long sequence,
                       unsigned part)
{
    if (choose_final_path(folder, filename, (unsigned)sequence, part,
                          writer->final_path, sizeof(writer->final_path),
                          writer->temporary_path) < 0) return -1;
    writer->file = vm_file_open(writer->temporary_path,
                                MODE_CREATE_ALWAYS_WRITE, VM_TRUE);
    writer->written = 0;
    writer->sequence = sequence;
    writer->part = part;
    return writer->file < 0 ? -1 : 0;
}

static int writer_bytes(AttachmentWriter *writer, const unsigned char *data,
                        size_t length)
{
    VMUINT written = 0;
    if (length == 0) return 0;
    if (writer->written + length > ATTACHMENT_MAX) return -1;
    if (vm_file_write(writer->file, (void *)data, (VMUINT)length, &written) < 0 ||
        written != length) return -1;
    writer->written += (unsigned long)written;
    return 0;
}

static void writer_abort(AttachmentWriter *writer)
{
    if (writer->file >= 0) {
        vm_file_close(writer->file);
        writer->file = -1;
    }
    if (writer->temporary_path[0]) vm_file_delete(writer->temporary_path);
}

static int writer_finish(AttachmentWriter *writer)
{
    int rc;
    if (writer->file < 0) return -1;
    if (vm_file_commit(writer->file) != 0) {
        writer_abort(writer);
        return -1;
    }
    vm_file_close(writer->file);
    writer->file = -1;
    rc = vm_file_rename(writer->temporary_path, writer->final_path);
    if (rc != 0) {
        vm_file_delete(writer->temporary_path);
        return -1;
    }
    return 0;
}

static int base64_value(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    if (c == '=') return -2;
    if (c == ' ' || c == '\t') return -3;
    return -1;
}

typedef struct { int q[4]; unsigned count; int ended; } Base64Decoder;

static int decode_base64_line(Base64Decoder *decoder, AttachmentWriter *writer,
                              const char *line, size_t length)
{
    size_t i;
    unsigned char out[3];
    for (i = 0; i < length; ++i) {
        int v = base64_value((unsigned char)line[i]);
        if (v == -3) continue;
        if (v == -1 || decoder->ended) return -1;
        decoder->q[decoder->count++] = v;
        if (decoder->count == 4) {
            if (decoder->q[0] < 0 || decoder->q[1] < 0) return -1;
            out[0] = (unsigned char)((decoder->q[0] << 2) | (decoder->q[1] >> 4));
            if (writer_bytes(writer, out, 1) < 0) return -1;
            if (decoder->q[2] == -2) {
                if (decoder->q[3] != -2) return -1;
                decoder->ended = 1;
            } else {
                if (decoder->q[2] < 0) return -1;
                out[0] = (unsigned char)((decoder->q[1] << 4) | (decoder->q[2] >> 2));
                if (writer_bytes(writer, out, 1) < 0) return -1;
                if (decoder->q[3] == -2) decoder->ended = 1;
                else {
                    if (decoder->q[3] < 0) return -1;
                    out[0] = (unsigned char)((decoder->q[2] << 6) | decoder->q[3]);
                    if (writer_bytes(writer, out, 1) < 0) return -1;
                }
            }
            decoder->count = 0;
        }
    }
    return 0;
}

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower((unsigned char)c);
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

static int decode_qp_line(AttachmentWriter *writer, const char *line,
                          size_t length, int has_newline)
{
    size_t i;
    unsigned char c;
    for (i = 0; i < length; ++i) {
        if (line[i] != '=') {
            c = (unsigned char)line[i];
            if (writer_bytes(writer, &c, 1) < 0) return -1;
        } else if (i + 1 < length && line[i + 1] == '=') {
            c = '=';
            if (writer_bytes(writer, &c, 1) < 0) return -1;
            ++i;
        } else if (i + 2 < length && hex_digit(line[i + 1]) >= 0 &&
                   hex_digit(line[i + 2]) >= 0) {
            c = (unsigned char)((hex_digit(line[i + 1]) << 4) |
                                hex_digit(line[i + 2]));
            if (writer_bytes(writer, &c, 1) < 0) return -1;
            i += 2;
        } else if (i == length - 1 && has_newline) {
            /* Soft line break: remove the line ending. */
        } else return -1;
    }
    if (has_newline && !(length && line[length - 1] == '=')) {
        static const unsigned char crlf[2] = {'\r', '\n'};
        if (writer_bytes(writer, crlf, 2) < 0) return -1;
    }
    return 0;
}

static int is_boundary(const char *line, const char *boundary,
                       int *is_final)
{
    size_t n = strlen(boundary);
    if (line[0] != '-' || line[1] != '-' || strncmp(line + 2, boundary, n))
        return 0;
    line += 2 + n;
    *is_final = 0;
    if (line[0] == '-' && line[1] == '-') {
        *is_final = 1;
        line += 2;
    }
    while (*line == ' ' || *line == '\t') ++line;
    return *line == '\0';
}

static int extract_boundary(const char *content_type, char *boundary,
                            size_t capacity)
{
    return parameter_value(content_type, "boundary", boundary, capacity);
}

static int prepare_attachment_headers(MimeHeaders *headers)
{
    if (!headers->filename[0]) {
        if (!parameter_value(headers->disposition, "filename",
                             headers->filename, sizeof(headers->filename))) {
            if (!parameter_value(headers->content_type, "name",
                                 headers->filename, sizeof(headers->filename)))
                return 0;
        }
    }
    return safe_filename(headers->filename);
}

/* Consume one MIME part body through the next multipart delimiter. */
static int consume_part_body(LiteralReader *reader, const char *boundary,
                             const MimeHeaders *headers, const VMWCHAR *folder,
                             unsigned long sequence, unsigned part,
                             int *found_next, int *final_boundary)
{
    char line[FETCH_LINE_MAX];
    size_t length;
    int rc, boundary_final = 0;
    int is_attachment = prepare_attachment_headers((MimeHeaders *)headers);
    int encoding_base64 = ascii_equal_ci(headers->transfer_encoding, "base64");
    int encoding_qp = ascii_equal_ci(headers->transfer_encoding,
                                     "quoted-printable");
    AttachmentWriter writer;
    Base64Decoder decoder;
    int writing = 0;

    memset(&writer, 0, sizeof(writer));
    writer.file = -1;
    memset(&decoder, 0, sizeof(decoder));
    *found_next = 0;
    *final_boundary = 0;

//    if (is_attachment && writer_open(&writer, folder, headers->filename,
//                                      sequence, part) == 0) writing = 1;

    if (is_attachment && writer_open(&writer, (VMWSTR)folder, headers->filename,
                                      sequence, part) == 0) writing = 1;

    while ((rc = literal_read_line(reader, line, sizeof(line), &length)) > 0) {
        int newline_was_present = reader->left > 0 ||
                                 (length > 0 && line[length - 1] == '\r');
        if (is_boundary(line, boundary, &boundary_final)) {
            *found_next = 1;
            *final_boundary = boundary_final;
            break;
        }
        if (writing) {
            int decode_rc;
            if (encoding_base64)
                decode_rc = decode_base64_line(&decoder, &writer, line, length);
            else if (encoding_qp)
                decode_rc = decode_qp_line(&writer, line, length,
                                            newline_was_present);
            else {
                static const unsigned char crlf[2] = {'\r', '\n'};
                decode_rc = writer_bytes(&writer, (const unsigned char *)line,
                                         length);
                if (decode_rc == 0 && newline_was_present)
                    decode_rc = writer_bytes(&writer, crlf, 2);
            }
            if (decode_rc < 0) {
                writer_abort(&writer);
                writing = 0;
            }
        }
    }

    if (rc < 0) {
        if (writing) writer_abort(&writer);
        return -1;
    }
    if (!*found_next) {
        if (writing) writer_abort(&writer);
        return 0;
    }
    if (writing) {
        if (encoding_base64 && decoder.count != 0) {
            writer_abort(&writer);
            return -1;
        }
        if (writer_finish(&writer) < 0) return -1;
        return 1;
    }
    return 0;
}

static int parse_message_literal(ImapStream *stream, unsigned long literal_size,
                                 unsigned long sequence, const VMWCHAR *folder)
{
    LiteralReader reader;
    MimeHeaders top;
    char boundary[160];
    char line[FETCH_LINE_MAX];
    int multipart, rc, final_boundary = 0;
    unsigned part = 0;
    int saved = 0;

    if (literal_size > MESSAGE_LITERAL_MAX) return -1;
    reader.stream = stream;
    reader.left = literal_size;

    if (parse_mime_headers(&reader, &top) < 0) return -1;
    multipart = starts_ci(top.content_type, "multipart/") &&
                extract_boundary(top.content_type, boundary, sizeof(boundary));
    if (!multipart) {
        /* Single-part mail attachments are supported too. Treat the message
           body as one MIME part; its literal end is the end delimiter. */
        int found = 1;
        final_boundary = 1;
        rc = consume_part_body(&reader, "", &top, folder, sequence,
                               ++part, &found, &final_boundary);
        if (rc < 0) return rc;
        return rc;
    }

    while (reader.left > 0 && !final_boundary && part < MIME_PART_MAX) {
        size_t line_length;
        int is_final = 0;
        rc = literal_read_line(&reader, line, sizeof(line), &line_length);
        if (rc <= 0) return rc < 0 ? -1 : saved;
        if (!is_boundary(line, boundary, &is_final)) continue;
        if (is_final) break;

        {
            MimeHeaders headers;
            int found_next = 0, last = 0, part_rc;
            if (parse_mime_headers(&reader, &headers) < 0) return -1;
            ++part;
            part_rc = consume_part_body(&reader, boundary, &headers, folder,
                                        sequence, part, &found_next, &last);
            if (part_rc < 0) return -1;
            saved += part_rc;
            if (!found_next) break;
            final_boundary = last;
        }
    }
    if (part >= MIME_PART_MAX && reader.left > 0) return -1;
    return saved;
}

static int parse_fetch_literal_marker(const char *line, unsigned long sequence,
                                     unsigned long *literal_size)
{
    char prefix[64];
    const char *brace, *p;
    unsigned long value = 0;
    snprintf(prefix, sizeof(prefix), "* %lu FETCH", sequence);
    if (!starts_ci(line, prefix) ||
        (line[strlen(prefix)] != ' ' && line[strlen(prefix)] != '(')) return 0;
    brace = strrchr(line, '{');
    if (!brace) return 0;
    p = brace + 1;
    if (!isdigit((unsigned char)*p)) return 0;
    while (isdigit((unsigned char)*p)) {
        unsigned digit = (unsigned)(*p++ - '0');
        if (value > (MESSAGE_LITERAL_MAX - digit) / 10) return -1;
        value = value * 10 + digit;
    }
    if (*p == '+') ++p;
    if (*p != '}') return 0;
    *literal_size = value;
    return 1;
}

static int fetch_tagged_result(ImapStream *stream, const char *tag)
{
    char line[FETCH_LINE_MAX];
    size_t tag_length = strlen(tag);
    for (;;) {
        int rc = stream_line(stream, line, sizeof(line));
        if (rc != 1) return -1;
        if (strncmp(line, tag, tag_length) == 0 &&
            (line[tag_length] == ' ' || line[tag_length] == '\t')) {
            const char *status = line + tag_length;
            while (*status == ' ' || *status == '\t') ++status;
            return starts_ci(status, "OK") ? 0 : -1;
        }
    }
}

int imap_fetch_ebook_attachments(ImapStream *stream, unsigned long sequence,
                                 const VMWCHAR *folder)
{
    char tag[IMAP_TAG_MAX];
    char command[96];
    char line[FETCH_LINE_MAX];
    unsigned long literal_size = 0;
    int rc;

    if (!stream || !stream->write_all || !stream->read_line ||
        !stream->read_exact || !folder || sequence == 0) return -1;
    snprintf(tag, sizeof(tag), "BMF%lu", fetch_tag++);
    if (snprintf(command, sizeof(command), "%s FETCH %lu BODY.PEEK[]\r\n",
                 tag, sequence) >= (int)sizeof(command)) return -1;
    if (stream->write_all(stream->context, (const unsigned char *)command,
                          strlen(command)) < 0) return -1;

    for (;;) {
        rc = stream_line(stream, line, sizeof(line));
        if (rc != 1) return -1;
        rc = parse_fetch_literal_marker(line, sequence, &literal_size);
        if (rc < 0) return -1;
        if (rc == 1) break;
        if (strncmp(line, tag, strlen(tag)) == 0) return -1;
    }

    rc = parse_message_literal(stream, literal_size, sequence, folder);
    if (rc < 0) return -1;

    /* The literal is followed by the remaining FETCH syntax (typically ")"). */
    if (stream_line(stream, line, sizeof(line)) != 1) return -1;
    if (fetch_tagged_result(stream, tag) < 0) return -1;
    return rc;
}
