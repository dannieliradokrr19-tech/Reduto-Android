cmake_minimum_required(VERSION 3.12)
project(samp)

set(CMAKE_CXX_STANDARD 20)

if(${ANDROID_ABI} STREQUAL "armeabi-v7a")
    add_definitions(-DVER_x32=true)
elseif(${ANDROID_ABI} STREQUAL "arm64-v8a")
    add_definitions(-DVER_x32=false)
endif()

# Add source files
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_LIST_DIR}/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/**/**/*.c*
        )

# Add include directories
include_directories(
        ${CMAKE_CURRENT_LIST_DIR}
        ${CMAKE_CURRENT_LIST_DIR}/util/
        ${CMAKE_CURRENT_LIST_DIR}/vendor/armhook
        ${CMAKE_CURRENT_LIST_DIR}/vendor/imgui
        ${CMAKE_CURRENT_LIST_DIR}/vendor/
        ${CMAKE_CURRENT_LIST_DIR}/game/RW/
        ${CMAKE_CURRENT_LIST_DIR}/game/Core/
)

# Opus
#add_library(libopus STATIC IMPORTED)
#set_target_properties(libopus PROPERTIES IMPORTED_LOCATION ${CMAKE_CURRENT_SOURCE_DIR}/vendor/opus/libopus.a)

add_library(samp SHARED ${SOURCES})
target_link_libraries(samp log EGL GLESv3 opus shadowhook::shadowhook ${CMAKE_CURRENT_SOURCE_DIR}/vendor/bass/libs/${ANDROID_ABI}/libbass.so)

# The supplied SAMPMobileCef archive is ARMv7 (32-bit) only.
if(ANDROID_ABI STREQUAL "armeabi-v7a")
    set(CEF_PACKAGE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../../../cef-package")
    if(NOT EXISTS "${CEF_PACKAGE_DIR}/libSAMPMobileCef.a")
        message(FATAL_ERROR "Missing cef-package/libSAMPMobileCef.a")
    endif()
    add_library(sampmobilecef STATIC IMPORTED)
    set_target_properties(sampmobilecef PROPERTIES
        IMPORTED_LOCATION "${CEF_PACKAGE_DIR}/libSAMPMobileCef.a"
    )
    target_include_directories(samp PRIVATE "${CEF_PACKAGE_DIR}")
    target_compile_definitions(samp PRIVATE VOLTS_CEF_AVAILABLE=1)
    target_link_libraries(samp sampmobilecef)
endif()

# Set compilation flags
#
# Diagnostic build: keep native debug symbols and frame pointers so tombstone PCs can be symbolicated.
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -w -g -fno-omit-frame-pointer -fvisibility=hidden -pthread -Wall -O3 -fexceptions")

