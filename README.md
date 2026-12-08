# MRE BooksByMail

MRE 3.0 / VXP app scaffold inspired by [BooksByMail](https://github.com/mcastillof/BooksByMail), the [MRE SMTP sample](https://github.com/RDZDX/mre_email_send/tree/Gui), and [mre_notes](https://github.com/RDZDX/mre_notes).

## Runtime configuration

At startup the app derives a `.txt` config filename from its executable name (for example `E:\Apps\mre_books_by_mail.vxp` uses `E:\Apps\mre_books_by_mail.txt`). If that file does not exist, it creates a template there. Copy/edit the example [books_by_mail.example.txt](books_by_mail.example.txt) and set the IMAP host, port, account username/password, age limit, and accepted ebook extensions.

```ini
[imap]
host="imap.example.com"
port="993"
username="your-account@example.com"
password="YOUR_APP_PASSWORD"
max_age_days="30"
extensions=".mobi,.epub,.pdf,.azw,.azw3"
```

The config is plain text and the password is not encrypted. Use a provider app-password, keep the phone/storage protected, and never commit real credentials. The example contains placeholders only.

The parser applies strict bounds and validates hostname syntax, port, username/password control characters, and extension characters. The settings are loaded into memory on startup. The current UI reports whether the template was created or a config was loaded; the end-to-end IMAP fetch worker still needs to consume these settings.

## Current implementation

- MRE keypad file browser and timer-driven progress bar.
- Secure IMAPS transport scaffold with BearSSL hostname/certificate verification, default APN, and timeouts.
- Bounded IMAP FETCH literal reader, constrained MIME parsing, base64/quoted-printable decoding, ebook extension allowlist, and temporary-file output.
- CMake build layout.

The MIME implementation supports single-part messages and top-level multipart attachments only. Nested multipart, RFC 2231 filenames, encoded-word filenames, and `.gpg` decryption are not supported.

## Build and security

Provide the target MRE SDK, MRE CMake helper scripts, BearSSL headers/implementation, a maintained CA bundle, and a suitable entropy source. Do not disable certificate validation or use placeholder trust anchors in production. Test against a real device/SDK, including malformed MIME, invalid certificates, timeouts, path traversal filenames, write failures, and oversized literals.
