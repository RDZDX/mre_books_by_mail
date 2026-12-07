# MRE BooksByMail

A MediaTek MRE 3.0 / VXP email attachment receiver inspired by
[mcastillof/BooksByMail](https://github.com/mcastillof/BooksByMail), using
[RDZDX/mre_email_send](https://github.com/RDZDX/mre_email_send) for MRE socket/TLS
patterns and [RDZDX/mre_notes](https://github.com/RDZDX/mre_notes) for keypad GUI,
file-browser, and lifecycle patterns. The Nokia 216 `nokia216-new-life` sample is
also a reference for the animated indeterminate progress bar and timer-driven UI refresh.

## Current features

- MRE keypad/file-browser interface.
- `E:\BooksByMail` or system-drive fallback directory.
- Ebook-list filtering for `.mobi`, `.epub`, `.pdf`, `.azw`, and `.azw3`.
- A timer-driven animated progress bar for indeterminate work, and a determinate
  bar when total and completed bytes are known.
- Transport-independent IMAP login/select/search scaffold.

## Security and implementation status

The progress UI is ready to be updated by the future network worker through
`progress_begin()`, `progress_update()`, and `progress_end()` in
`main/mre_books_by_mail.cpp`. The current Fetch action intentionally reports that
the IMAP/TLS adapter is not connected; it does not simulate a download.

The network implementation must use IMAP over implicit TLS (port 993) and verify
both certificate chain and hostname. Do not copy the certificate-verification-
disabled TLS callback from an SMTP sample. Keep real credentials out of source control.

Still to implement:

1. Certificate-verified BearSSL IMAPS socket adapter, default-APN setup, and timeout handling.
2. Runtime account settings UI/storage.
3. IMAP `FETCH` with bounded literal reads.
4. MIME attachment extraction and transfer decoding.
5. Safe ebook filename handling and streamed device-storage writes.

## Build

This project uses CMake and the helper macros from the MRE CMake sample. Set
`MRE_SDK` and `TinyMRESDK`, then configure with the ARM toolchain file and build
the `main_vxp` target. A VXP build requires the MRE SDK, MRE helper scripts, and
`PackApp` utility; those binaries are not included here.
