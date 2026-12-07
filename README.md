# MRE BooksByMail

A MediaTek MRE 3.0 / VXP email attachment receiver inspired by
[mcastillof/BooksByMail](https://github.com/mcastillof/BooksByMail). Its keypad UI
and animated progress bar follow [mre_notes](https://github.com/RDZDX/mre_notes)
and [nokia216-new-life](https://github.com/mduomarco-sketch/nokia216-new-life).

## Secure IMAPS transport scaffold

`main/imap_tls_transport.cpp` now provides:

- default data-account selection with the Nokia MRE fallback APN;
- asynchronous DNS and TCP connect using the selected APN;
- bounded timeout handling for DNS, connect, reads, and writes;
- BearSSL implicit TLS on port 993, with the original hostname used for both
  SNI and certificate hostname verification;
- trust-anchor input supplied by the caller, with certificate-chain validation
  enabled and no insecure verification bypass;
- TLS handshake and certificate validation before returning a usable IMAP stream.

The IMAP greeting byte is retained after TLS handshake and delivered to the
line reader. The IMAP command layer must read and validate the greeting before
sending `LOGIN` (this sequencing is still a follow-up integration task).

## Required integration inputs

The adapter intentionally takes the server trust anchors as an argument so the
application can use a maintained CA bundle and policy. Vendor BearSSL's headers
and implementation with the project, then set `BEARSSL_INCLUDE_DIR` to the
folder containing `bearssl.h`. The MRE port must also link its BearSSL
implementation and provide BearSSL's `br_mre_get_entropy()` hook. Timer ticks,
IMEI, and saved hashes are not a cryptographically secure entropy source by
themselves; do not ship verified TLS credentials until a suitable entropy source
is available for the target device.

Set `MRE_SDK`, `TinyMRESDK`, and `BEARSSL_INCLUDE_DIR` for the CMake build. Build
on the target MRE toolchain and test with valid/invalid certificates, hostname
mismatch, unavailable APN, DNS timeout, socket timeout, and server disconnect.

## Not yet implemented

- Runtime configuration UI and credential storage.
- Full IMAP `FETCH` literal handling, MIME parsing, attachment decoding, and
  safe ebook file writes.
- Production entropy integration and a checked-in maintained CA bundle.
