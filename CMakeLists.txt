cmake_minimum_required(VERSION 3.10)

project("mre_books_by_mail")

set(APP_NAME "mre_books_by_mail")
set(DEVELOPER_NAME "RDZDX")
set(RAM "1500")
set(IMSI "1234567890" CACHE STRING "IMSI of first SIM card")
set(API "File TCP Sec SysStorage SysFile ProMng")
set(APPID "0")
set(CERTID "1" CACHE STRING "Certificate ID")
set(CERT "none" CACHE STRING "Certificate path")

option(BACKGROUND "App can work in background" OFF)

set(MRE_SDK "$ENV{MRE_SDK}" CACHE STRING "MRE SDK directory")
set(TinyMRESDK "$ENV{TinyMRESDK}" CACHE STRING "Tiny MRE SDK directory")

if(BACKGROUND)
    add_definitions(-DSUPPORT_BG)
endif()

include(cmake/MreUtils.cmake)

add_subdirectory(resourses)
add_subdirectory(mreapi)
add_subdirectory(run)

add_subdirectory(main)
