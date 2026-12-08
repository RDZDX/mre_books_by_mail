#ifndef MRE_BOOKS_BY_MAIL_CONFIG_H
#define MRE_BOOKS_BY_MAIL_CONFIG_H

#include "vmio.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BOOKS_CONFIG_HOST_MAX 128
#define BOOKS_CONFIG_USERNAME_MAX 128
#define BOOKS_CONFIG_PASSWORD_MAX 160
#define BOOKS_CONFIG_EXTENSIONS_MAX 96
#define BOOKS_CONFIG_PATH_MAX 260

typedef struct BooksByMailConfig {
    char imap_host[BOOKS_CONFIG_HOST_MAX];
    int imap_port;
    char username[BOOKS_CONFIG_USERNAME_MAX];
    char password[BOOKS_CONFIG_PASSWORD_MAX];
    unsigned max_age_days;
    char extensions[BOOKS_CONFIG_EXTENSIONS_MAX];
    VMWCHAR path[BOOKS_CONFIG_PATH_MAX];
} BooksByMailConfig;

/* 1=loaded, 0=created template (edit it before connecting), -1=invalid/I/O. */
int books_config_load_or_create(BooksByMailConfig *config);

#ifdef __cplusplus
}
#endif
#endif
