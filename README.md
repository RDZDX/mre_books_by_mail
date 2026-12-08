# MRE BooksByMail

MRE 3.0 / VXP app scaffold inspired by [BooksByMail](https://github.com/mcastillof/BooksByMail), the [MRE SMTP sample](https://github.com/RDZDX/mre_email_send/tree/Gui), and [mre_notes](https://github.com/RDZDX/mre_notes).

## Runtime configuration

Press **Fetch** (OK) or choose **Options → Fetch mail**. `fetch_mail()` now calls `books_config_load_or_create()` and reports whether it loaded an existing configuration, created a starter template, or encountered a configuration error. The generated filename is based on the VXP executable name, typically `mre_books_by_mail.txt` beside the app.

Example format (`books_by_mail.example.txt`):

```ini
[imap]
host="imap.example.com"
port="993"
username="your-account@example.com"
password="YOUR_APP_PASSWORD"
max_age_days="30"
extensions=".mobi,.epub,.pdf,.azw,.azw3"
```

The password is stored as **plain text**. Use a provider app-password, protect access to the phone/storage, and never commit real credentials. `.gitignore` excludes the generated runtime filename; only the placeholder example is tracked.

The parser applies size limits and validates hostname syntax, port, username/password control characters, and extension characters. The loaded settings are held in `g_config` for the network worker.

## Important status

This update wires the Fetch action to configuration loading only. A successful load currently reports that the IMAP worker is not connected; it does not claim that mail has been fetched. The next step is to pass `g_config` into the verified-IMAPS login/search/FETCH worker.

The project also contains secure IMAPS transport and a bounded MIME attachment pipeline, but those pieces are not yet invoked by the GUI. Provide the MRE SDK, CMake helpers, BearSSL, maintained CA trust anchors, and a suitable entropy source for a complete device build.
