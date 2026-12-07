# MRE BooksByMail

A MediaTek MRE 3.0 / VXP project inspired by [mcastillof/BooksByMail](https://github.com/mcastillof/BooksByMail).

The IMAP download layer now includes bounded `FETCH BODY.PEEK[]` literal reads,
MIME header parsing, top-level multipart extraction, base64 and quoted-printable
transfer decoding, ebook extension allowlisting, strict filename sanitization,
and write-to-temporary-file followed by commit and rename.

## Current supported mail format

- IMAP sequence-number `FETCH` of the complete message literal.
- Single-part or top-level multipart message bodies.
- Direct attachment parts named with `Content-Disposition: attachment; filename=...`
  or `Content-Type` `name=...` parameters.
- `.mobi`, `.epub`, `.pdf`, `.azw`, and `.azw3` attachments.
- Base64, quoted-printable, and identity transfer encodings.
- Strict caps: 16 MiB per full message, 8 MiB per attachment, fixed MIME line/header
  sizes, and 64 top-level parts.
- Unsafe names and unsupported attachments are ignored; partial output files are
  removed on errors. Existing files are preserved by choosing a numbered name.

This is deliberately a constrained MIME profile, not a complete RFC 2045/2046/2231
implementation. Nested multipart bodies, RFC 2231 extended filenames, encoded-word
filenames, encrypted `.gpg` content, and malformed/non-CRLF mail are not supported.

## API integration

The caller must first read and validate the IMAP greeting, log in, select INBOX,
search for unread sequence numbers, then call
`imap_fetch_ebook_attachments(stream, sequence, folder)` for each selected message.
The IMAP transport must provide `read_exact` in addition to line reads. The TLS
adapter implements it, preserving the initial greeting byte and enforcing read
timeouts. Call these blocking protocol functions from the network coroutine so
MRE callbacks continue to run.

## Safety and verification

Do not connect to IMAP without verified TLS. Supply a maintained CA bundle to
BearSSL, use the actual IMAP hostname for SNI/hostname verification, and keep the
phone clock valid. The platform-specific file API and MIME logic require build and
device tests against the target MRE SDK. Test malformed literals, truncated data,
invalid base64/QP, boundary-like payload lines, path traversal filenames, name
collisions, write/commit/rename failures, maximum sizes, and server disconnects.
