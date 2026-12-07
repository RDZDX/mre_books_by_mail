set(TARGET_NAME "main")

set(SOURCES
    mre_books_by_mail.cpp
    imap_client.cpp
)

add_exec_vxp(${TARGET_NAME}
    SRCS ${SOURCES}
    APP_NAME "${APP_NAME}"
    APPID "${APPID}"
    BACKGROUND ${BACKGROUND}
    API "${API}"
    RAM "${RAM}"
)

target_link_libraries(${TARGET_NAME} mreapi)
