#ifndef MRE_BOOKS_BY_MAIL_IMAP_FETCH_H
#define MRE_BOOKS_BY_MAIL_IMAP_FETCH_H

#include "imap_client.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Fetch one complete RFC822 message by IMAP sequence number, scan supported
 * top-level multipart MIME parts, decode ebook attachments and save them in
 * `folder` (a UCS-2 MRE directory path such as E:\\BooksByMail).
 * Returns number of files saved, or a negative value on protocol/I/O failure.
 * Invalid/unsupported attachments are skipped; partial files are removed.
 */
int imap_fetch_ebook_attachments(ImapStream *stream, unsigned long sequence,
                                 const VMWCHAR *folder);

#ifdef __cplusplus
}
#endif
#endif
