# MRE BooksByMail (starter)

An MRE 3.0 / VXP porting project for receiving ebook attachments over IMAP, inspired by [mcastillof/BooksByMail](https://github.com/mcastillof/BooksByMail) and using [RDZDX/mre_email_send](https://github.com/RDZDX/mre_email_send) as an MRE networking/TLS reference.

## Current status

This commit adds a small, transport-independent IMAP command layer. It can log in, select `INBOX`, and search for unread message IDs. It is **not yet a complete VXP app**: it does not yet establish TLS, fetch messages, parse MIME, decode attachments, or save ebook files.

## Security and transport requirements

- Use IMAP over implicit TLS, normally port 993. Never send IMAP credentials over a plaintext socket.
- The TLS adapter must validate the server certificate and hostname. Do not copy the certificate-verification-disabled SMTP example as-is for a credential-bearing IMAP client.
- Keep real credentials out of source control. The config values are supplied by the caller at runtime.
- The transport adapter must provide bounded, timeout-aware `read_line`, `read_exact`, and `write_all` operations.

## Integrate with the MRE sample

Create an `ImapStream` adapter around the connected BearSSL stream from `mre_email_send`, then call `imap_login`, `imap_select_inbox`, and `imap_search_unseen`. The MRE UI and socket/TLS lifecycle should follow the sample's MRE 3.0 callbacks and build setup. The TLS adapter and certificate trust configuration are intentionally not fabricated here because they depend on the target SDK/build's BearSSL configuration.

## Next implementation steps

1. Add certificate-verified IMAPS connection and MRE UI/configuration.
2. Fetch matching RFC822 messages while correctly consuming IMAP literals.
3. Parse MIME multipart bodies and decode base64/quoted-printable attachment data.
4. Allowlist ebook extensions, sanitize filenames, and write files to device storage.
5. Add optional encrypted attachment support only after selecting a compatible crypto implementation.

Build and test on the target MRE SDK/device; the protocol module itself has no MRE SDK dependency.
