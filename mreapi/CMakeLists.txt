set(TARGET_NAME "mreapi")

add_library(${TARGET_NAME} STATIC "null.cpp")

target_include_directories(${TARGET_NAME} PUBLIC "${MRE_SDK}/include")

if(CMAKE_SYSTEM_NAME STREQUAL Generic)
    target_link_libraries(${TARGET_NAME}
        -L"${MRE_SDK}/lib/MRE30/armgcc/"
        -l:percommon.a -l:pertcp.a -l:persec.a -l:perfile.a
        -l:persysstorage.a -l:persysfile.a -l:perpro.a)
elseif(WIN32)
    target_link_libraries(${TARGET_NAME} ${MRE_SDK}/lib/mrewin32.lib)
else()
    message(FATAL_ERROR "Wrong target system")
endif()
