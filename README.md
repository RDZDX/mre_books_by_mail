# MRE BooksByMail

A MediaTek MRE 3.0 / VXP email attachment receiver inspired by
[mcastillof/BooksByMail](https://github.com/mcastillof/BooksByMail), using
[RDZDX/mre_email_send](https://github.com/RDZDX/mre_email_send) for MRE socket/TLS
patterns and [RDZDX/mre_notes](https://github.com/RDZDX/mre_notes) for keypad GUI,
file-browser, and lifecycle patterns.

## Features implemented

- MRE keypad/file-browser interface.
- `E:\BooksByMail` or system-drive fallback directory.
- Ebook-list filtering for `.mobi`, `.epub`, `.pdf`, `.azw`, and `.azw3`.
- Left softkey opens Options; OK refreshes; right softkey exits.
- Transport-independent IMAP login/select/search scaffold.

## Security status

The repository does not contain credentials or accept them from source code.
The network implementation must use certificate-verifying IMAP-over-TLS on port
993. Do not reuse the deliberately insecure certificate callback from an SMTP
send-only example for this credential-bearing application.

## Still to implement

1. Certificate-verified BearSSL socket adapter for IMAPS.
2. Runtime account configuration UI/storage.
3. IMAP `FETCH` handling with literal byte limits.
4. MIME multipart attachment extraction and base64/quoted-printable decoding.
5. Filename sanitization and streamed file writes.
6. Optional GPG/OpenPGP decryption using a supported MRE crypto implementation.

## Build

Set `MRE_SDK` and `TinyMRESDK`, then configure the project with the same CMake
preset/toolchain pattern used by `mre_notes`. No real `.vxp` build is possible
until the missing SDK directory and MRE utility CMake file are provided.
