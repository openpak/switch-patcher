cmake_minimum_required(VERSION 3.16)

set(BOREALIS_LIBRARY ${CMAKE_CURRENT_SOURCE_DIR}/external/borealis/library)

# Borealis build options
include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)

set(OPENPAK_APP_VERSION "dev" CACHE STRING "OpenPak Switch Patcher version string")
set(OPENPAK_SERVER "145.241.199.19" CACHE STRING "Default OpenPak server address")
option(USE_SHARED_LIB "Whether to use shared libs provided by system" OFF)
cmake_dependent_option(USE_SYSTEM_FMT "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TINYXML2 "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TWEENY "" OFF "NOT USE_SHARED_LIB" ON)

# Toolchain setup
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(switch_patcher VERSION 0.7.0 LANGUAGES C CXX)

set(PROJECT_AUTHOR "OpenPak")
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)
set(BOREALIS_DEMO_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/external/borealis/resources)

add_subdirectory(external/borealis/library)

find_package(Threads REQUIRED)
list(APPEND APP_PLATFORM_LIB ${CMAKE_THREAD_LIBS_INIT})

set(PATCHER_CORE_C
    source/ca.c
    source/ceiling.c
    source/clockcheck.c
    source/crash.c
    source/diagnostics.c
    source/ed25519.c
    source/hosts.c
    source/i18n.c
    source/installtrust.c
    source/ksp.c
    source/netfetch.c
    source/news.c
    source/nssettings.c
    source/patches.c
    source/policy.c
    source/report.c
    source/system.c
)

set(PATCHER_UI_CXX
    source/ui_main.cpp
    source/guide_catalog.cpp
    source/video_player.cpp
)

program_target(switch-patcher "${PATCHER_CORE_C};${PATCHER_UI_CXX}")
set_target_properties(switch-patcher PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)

target_include_directories(switch-patcher PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/source
)
target_compile_definitions(switch-patcher PRIVATE
    OPENPAK_VERSION="${OPENPAK_APP_VERSION}"
    OPENPAK_SERVER="${OPENPAK_SERVER}"
)
target_compile_options(switch-patcher PRIVATE
    -ffunction-sections
    -fdata-sections
    -Wall
    -Wextra
)
target_link_options(switch-patcher PRIVATE -Wl,--gc-sections)

if (PLATFORM_SWITCH)
    target_link_libraries(switch-patcher PRIVATE
        borealis
        ${APP_PLATFORM_LIB}
        curl
        json-c
        mbedtls
        mbedx509
        mbedcrypto
        z
        m
    )

    set(STAGE_ROMFS "${CMAKE_BINARY_DIR}/romfs")
    if (USE_DEKO3D)
        gen_dksh("${STAGE_ROMFS}/shaders")
    endif()

    # Merge OpenPak romfs/ assets (CA, system KIPs, patches, HOC, qlaunch_brand.bin, CI policy.json)
    # with Borealis UI assets (deko3d shaders, system icons, material icons font, i18n hints).
    add_custom_target(switch_patcher_romfs
        COMMAND ${CMAKE_COMMAND} -E make_directory "${STAGE_ROMFS}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/romfs" "${STAGE_ROMFS}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${STAGE_ROMFS}/img/sys"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${STAGE_ROMFS}/material"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${STAGE_ROMFS}/i18n/en-US"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${BOREALIS_DEMO_RESOURCES}/img/sys" "${STAGE_ROMFS}/img/sys"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${BOREALIS_DEMO_RESOURCES}/material" "${STAGE_ROMFS}/material"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_RESOURCES}/i18n" "${STAGE_ROMFS}/i18n"
    )

    # Package switch-patcher.nro directly at repo root so make nsp & release.yml pick it up unchanged.
    set(OUT_NRO "${CMAKE_CURRENT_SOURCE_DIR}/switch-patcher.nro")
    add_custom_target(switch_patcher_nro ALL
        DEPENDS switch-patcher switch_patcher_romfs
        COMMAND ${NX_NACPTOOL_EXE} --create "OpenPak Switch Patcher" "${PROJECT_AUTHOR}" "${OPENPAK_APP_VERSION}" "${CMAKE_BINARY_DIR}/switch-patcher.nacp"
        COMMAND ${NX_ELF2NRO_EXE} "$<TARGET_FILE:switch-patcher>" "${OUT_NRO}"
            --nacp="${CMAKE_BINARY_DIR}/switch-patcher.nacp"
            --icon="${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg"
            --romfsdir="${STAGE_ROMFS}"
        COMMENT "Packaging switch-patcher.nro (${OPENPAK_APP_VERSION})"
    )
endif()
