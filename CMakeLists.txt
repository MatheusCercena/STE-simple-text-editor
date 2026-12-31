cmake_minimum_required(VERSION 3.25)

project(simple-text-editor
        VERSION 1.0.0
        DESCRIPTION "Ultra-lightweight encrypted hierarchical rich text editor (Qt 6 Widgets)"
        LANGUAGES CXX
)

# ------------------------------------------------------------------------------
# C++20 standard and build options
# ------------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC OFF)

option(STE_BUILD_TESTS "Build unit tests (CTest / QtTest)" ON)
option(STE_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(STE_ENABLE_LTO "Enable Link-Time Optimization (IPO/LTO) in Release" OFF)
option(STE_PORTABLE_BUILD "Configure relative RPATH ($ORIGIN/lib) for portable mode" OFF)
option(STE_ENABLE_PCH "Enable conservative Precompiled Headers for faster builds" ON)
option(STE_USE_FAST_LINKER "Use fastest available modern linker (mold or lld) when LTO is off" ON)
option(STE_USE_CCACHE "Auto-detect ccache/sccache as compiler launcher when available" ON)

set(STE_COMPILE_JOBS "4" CACHE STRING "Max concurrent compile jobs for Ninja job pool (0 = unlimited)")
set(STE_LINK_JOBS "4" CACHE STRING "Max concurrent link jobs for Ninja job pool (0 = unlimited)")

# ------------------------------------------------------------------------------
# Build performance helpers (ccache, Ninja job pools, fast linker)
# ------------------------------------------------------------------------------
if(STE_USE_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(STE_CCACHE_PROGRAM NAMES ccache sccache)
    if(STE_CCACHE_PROGRAM)
        get_filename_component(_ste_cache_name "${STE_CCACHE_PROGRAM}" NAME)
        if(STE_ENABLE_PCH AND _ste_cache_name STREQUAL "ccache")
            set(CMAKE_CXX_COMPILER_LAUNCHER
                    "${CMAKE_COMMAND}" -E env
                    "CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime"
                    "CCACHE_PCH_EXTERNAL_CHECKSUM=true"
                    "${STE_CCACHE_PROGRAM}"
            )
        else()
            set(CMAKE_CXX_COMPILER_LAUNCHER "${STE_CCACHE_PROGRAM}")
        endif()
        unset(_ste_cache_name)
        message(STATUS "Using compiler cache: ${STE_CCACHE_PROGRAM}")
    endif()
endif()

if(CMAKE_GENERATOR MATCHES "Ninja")
    set(_ste_job_pools "")
    if(STE_COMPILE_JOBS GREATER 0)
        list(APPEND _ste_job_pools "ste_compile=${STE_COMPILE_JOBS}")
        set(CMAKE_JOB_POOL_COMPILE ste_compile)
    endif()
    if(STE_LINK_JOBS GREATER 0)
        list(APPEND _ste_job_pools "ste_link=${STE_LINK_JOBS}")
        set(CMAKE_JOB_POOL_LINK ste_link)
    endif()
    if(_ste_job_pools)
        set_property(GLOBAL PROPERTY JOB_POOLS ${_ste_job_pools})
    endif()
    unset(_ste_job_pools)
endif()

# ------------------------------------------------------------------------------
# Dependencies (strictly Qt 6 Widgets + native C/C++ libraries)
# ------------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS
        Core
        Gui
        Widgets
        PrintSupport
        Concurrent
        Svg
)

if(STE_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(PkgConfig QUIET)

# Resolve SQLCipher (vcpkg CONFIG -> PkgConfig -> manual find)
set(STE_SQLCIPHER_TARGET "")
find_package(unofficial-sqlcipher CONFIG QUIET)
if(TARGET unofficial::sqlcipher::sqlcipher)
    set(STE_SQLCIPHER_TARGET unofficial::sqlcipher::sqlcipher)
else()
    find_package(sqlcipher CONFIG QUIET)
    if(TARGET sqlcipher::sqlcipher)
        set(STE_SQLCIPHER_TARGET sqlcipher::sqlcipher)
    endif()
endif()
if(NOT STE_SQLCIPHER_TARGET AND PkgConfig_FOUND)
    pkg_check_modules(SQLCIPHER QUIET IMPORTED_TARGET sqlcipher)
    if(TARGET PkgConfig::SQLCIPHER)
        set(STE_SQLCIPHER_TARGET PkgConfig::SQLCIPHER)
    endif()
endif()
if(NOT STE_SQLCIPHER_TARGET)
    find_path(STE_SQLCIPHER_INCLUDE_DIR
            NAMES sqlcipher/sqlite3.h sqlite3.h
            PATH_SUFFIXES sqlcipher
    )
    find_library(STE_SQLCIPHER_LIBRARY NAMES sqlcipher libsqlcipher)
    if(STE_SQLCIPHER_INCLUDE_DIR AND STE_SQLCIPHER_LIBRARY)
        add_library(ste_sqlcipher UNKNOWN IMPORTED)
        set_target_properties(ste_sqlcipher PROPERTIES
                IMPORTED_LOCATION "${STE_SQLCIPHER_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${STE_SQLCIPHER_INCLUDE_DIR}"
        )
        set(STE_SQLCIPHER_TARGET ste_sqlcipher)
    else()
        message(FATAL_ERROR "SQLCipher library not found via CONFIG, PkgConfig, or library search.")
    endif()
endif()

# Resolve libwebp (vcpkg CONFIG -> PkgConfig -> manual find)
set(STE_LIBWEBP_TARGET "")
find_package(WebP CONFIG QUIET)
if(TARGET WebP::webp)
    set(STE_LIBWEBP_TARGET WebP::webp)
endif()
if(NOT STE_LIBWEBP_TARGET AND PkgConfig_FOUND)
    pkg_check_modules(LIBWEBP QUIET IMPORTED_TARGET libwebp)
    if(TARGET PkgConfig::LIBWEBP)
        set(STE_LIBWEBP_TARGET PkgConfig::LIBWEBP)
    endif()
endif()
if(NOT STE_LIBWEBP_TARGET)
    find_path(STE_LIBWEBP_INCLUDE_DIR NAMES webp/encode.h)
    find_library(STE_LIBWEBP_LIBRARY NAMES webp libwebp)
    if(STE_LIBWEBP_INCLUDE_DIR AND STE_LIBWEBP_LIBRARY)
        add_library(ste_libwebp UNKNOWN IMPORTED)
        set_target_properties(ste_libwebp PROPERTIES
                IMPORTED_LOCATION "${STE_LIBWEBP_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${STE_LIBWEBP_INCLUDE_DIR}"
        )
        set(STE_LIBWEBP_TARGET ste_libwebp)
    else()
        message(FATAL_ERROR "libwebp library not found via CONFIG, PkgConfig, or library search.")
    endif()
endif()

# Resolve Hunspell (vcpkg CONFIG -> PkgConfig -> manual find)
set(STE_HUNSPELL_TARGET "")
find_package(unofficial-hunspell CONFIG QUIET)
if(TARGET unofficial::hunspell::hunspell)
    set(STE_HUNSPELL_TARGET unofficial::hunspell::hunspell)
endif()
if(NOT STE_HUNSPELL_TARGET)
    find_package(hunspell CONFIG QUIET)
    if(TARGET Hunspell::hunspell)
        set(STE_HUNSPELL_TARGET Hunspell::hunspell)
    elseif(TARGET hunspell::hunspell)
        set(STE_HUNSPELL_TARGET hunspell::hunspell)
    endif()
endif()
if(NOT STE_HUNSPELL_TARGET AND PkgConfig_FOUND)
    pkg_check_modules(HUNSPELL QUIET IMPORTED_TARGET hunspell)
    if(TARGET PkgConfig::HUNSPELL)
        set(STE_HUNSPELL_TARGET PkgConfig::HUNSPELL)
    endif()
endif()
if(NOT STE_HUNSPELL_TARGET)
    find_path(STE_HUNSPELL_INCLUDE_DIR
            NAMES hunspell/hunspell.hxx hunspell.hxx
            PATH_SUFFIXES hunspell
    )
    find_library(STE_HUNSPELL_LIBRARY
            NAMES hunspell hunspell-1.7 hunspell-1.8 libhunspell
    )
    if(STE_HUNSPELL_INCLUDE_DIR AND STE_HUNSPELL_LIBRARY)
        add_library(ste_hunspell UNKNOWN IMPORTED)
        set_target_properties(ste_hunspell PROPERTIES
                IMPORTED_LOCATION "${STE_HUNSPELL_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${STE_HUNSPELL_INCLUDE_DIR}"
        )
        set(STE_HUNSPELL_TARGET ste_hunspell)
    else()
        message(FATAL_ERROR "Hunspell library not found via CONFIG, PkgConfig, or library search.")
    endif()
endif()

message(STATUS "Resolved SQLCipher target: ${STE_SQLCIPHER_TARGET}")
message(STATUS "Resolved libwebp target: ${STE_LIBWEBP_TARGET}")
message(STATUS "Resolved Hunspell target: ${STE_HUNSPELL_TARGET}")

# ------------------------------------------------------------------------------
# Shared dependencies and compiler flags target (app + lib + tests)
# ------------------------------------------------------------------------------
add_library(ste_deps INTERFACE)

target_include_directories(ste_deps INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(ste_deps INTERFACE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::PrintSupport
        Qt6::Concurrent
        Qt6::Svg
        OpenSSL::Crypto
        ${STE_SQLCIPHER_TARGET}
        ${STE_LIBWEBP_TARGET}
        ${STE_HUNSPELL_TARGET}
)

if(WIN32)
    target_link_libraries(ste_deps INTERFACE
            advapi32
            dwmapi
    )
endif()

target_compile_definitions(ste_deps INTERFACE
        SQLITE_HAS_CODEC=1
        SQLITE_TEMP_STORE=2
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII
        QT_NO_URL_CAST_FROM_STRING
        STE_APP_VERSION="${PROJECT_VERSION}"
        $<$<BOOL:${STE_PORTABLE_BUILD}>:STE_PORTABLE_BUILD=1>
)

if(WIN32)
    target_compile_definitions(ste_deps INTERFACE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            UNICODE
            _UNICODE
            _CRT_SECURE_NO_WARNINGS
    )
endif()

if(MSVC)
    target_compile_options(ste_deps INTERFACE
            /W4
            /permissive-
            /utf-8
            /Zc:__cplusplus
            /EHsc
            $<$<CONFIG:Release>:/O2>
            $<$<CONFIG:RelWithDebInfo>:/O2;/Zi>
    )
    if(STE_ENABLE_SANITIZERS)
        target_compile_options(ste_deps INTERFACE
                /fsanitize=address
                /Zi
        )
    endif()
else()
    target_compile_options(ste_deps INTERFACE
            -Wall
            -Wextra
            -Wpedantic
            -Wshadow
            -Wnon-virtual-dtor
            -Woverloaded-virtual
            -Wconversion
            -Wsign-conversion
            $<$<CONFIG:Release>:-O3>
            $<$<CONFIG:RelWithDebInfo>:-O2;-g;-fno-omit-frame-pointer>
    )

    if(STE_ENABLE_PCH AND STE_USE_CCACHE AND STE_CCACHE_PROGRAM AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(ste_deps INTERFACE -fpch-preprocess)
    endif()

    if(STE_ENABLE_SANITIZERS)
        target_compile_options(ste_deps INTERFACE
                -O1
                -g
                -fno-omit-frame-pointer
                -fsanitize=address,undefined
        )
        target_link_options(ste_deps INTERFACE
                -fsanitize=address,undefined
        )
    endif()

    if(STE_USE_FAST_LINKER AND NOT STE_ENABLE_LTO)
        find_program(STE_LINKER_MOLD mold)
        find_program(STE_LINKER_LLD ld.lld)
        if(STE_LINKER_MOLD)
            target_link_options(ste_deps INTERFACE -fuse-ld=mold)
            message(STATUS "Using fast linker: mold")
        elseif(STE_LINKER_LLD)
            target_link_options(ste_deps INTERFACE -fuse-ld=lld)
            message(STATUS "Using fast linker: lld")
        endif()
    endif()
endif()

# ------------------------------------------------------------------------------
# Internal library (segmented by architectural layer)
# ------------------------------------------------------------------------------
set(STE_APP_SOURCES
        src/app/AppConfig.h
        src/app/AppConfig.cpp
        src/app/AppPaths.h
        src/app/AppPaths.cpp
        src/app/SessionController.h
        src/app/SessionController.cpp
        src/app/SingleInstanceLock.h
        src/app/SingleInstanceLock.cpp
        src/app/WelcomeContent.h
        src/app/WelcomeContent.cpp
)

set(STE_UI_SOURCES
        src/ui/ImageCropDialog.h
        src/ui/ImageCropDialog.cpp
        src/ui/ImageZoomDialog.h
        src/ui/ImageZoomDialog.cpp
        src/ui/MainToolbar.h
        src/ui/MainToolbar.cpp
        src/ui/MainToolbar_Icons.cpp
        src/ui/MainToolbar_Sections.cpp
        src/ui/MainWindow.h
        src/ui/MainWindow.cpp
        src/ui/MainWindow_Session.cpp
        src/ui/MainWindow_Worker.cpp
        src/ui/NoteDocument.h
        src/ui/NoteDocument.cpp
        src/ui/NoteEditor.h
        src/ui/NoteEditor.cpp
        src/ui/NoteEditor_Formatting.cpp
        src/ui/NoteEditor_Images.cpp
        src/ui/NoteEditor_Internal.h
        src/ui/NoteEditor_Zoom.cpp
        src/ui/PasswordDialog.h
        src/ui/PasswordDialog.cpp
        src/ui/SettingsDialog.h
        src/ui/SettingsDialog.cpp
        src/ui/SidebarWidget.h
        src/ui/SidebarWidget.cpp
        src/ui/SpecialCharPicker.h
        src/ui/SpecialCharPicker.cpp
        src/ui/TrashDialog.h
        src/ui/TrashDialog.cpp
        src/ui/WindowAppearance.h
        src/ui/WindowAppearance.cpp
)

set(STE_MODEL_SOURCES
        src/models/HeadingIndex.h
        src/models/HeadingIndex.cpp
        src/models/NodeTreeModel.h
        src/models/NodeTreeModel.cpp
)

set(STE_SERVICE_SOURCES
        src/services/DatabaseExporter.h
        src/services/DatabaseExporter.cpp
        src/services/ImagePipeline.h
        src/services/ImagePipeline.cpp
        src/services/NoteCache.h
        src/services/NoteCache.cpp
        src/services/PdfExporter.h
        src/services/PdfExporter.cpp
        src/services/SpellChecker.h
        src/services/SpellChecker.cpp
)

set(STE_PERSISTENCE_SOURCES
        src/persistence/BackupService.h
        src/persistence/BackupService.cpp
        src/persistence/SqliteConnection.h
        src/persistence/SqliteConnection.cpp
        src/persistence/DatabaseRepository.h
        src/persistence/DatabaseRepository_Internal.h
        src/persistence/DatabaseRepository_Schema.cpp
        src/persistence/DatabaseRepository_Nodes.cpp
        src/persistence/DatabaseRepository_Trash.cpp
        src/persistence/DatabaseRepository_Images.cpp
        src/persistence/DatabaseRepository_Search.cpp
        src/persistence/DatabaseWorker.h
        src/persistence/DatabaseWorker.cpp
)

set(STE_UTIL_SOURCES
        src/utils/MemoryTuning.h
        src/utils/MemoryTuning.cpp
        src/utils/PlatformFs.h
        src/utils/PlatformFs.cpp
        src/utils/SecureBuffer.h
        src/utils/SecureBuffer.cpp
        src/utils/FontRegistry.h
        src/utils/FontRegistry.cpp
        src/utils/HtmlSanitizer.h
        src/utils/HtmlSanitizer.cpp
)

set(STE_CORE_SOURCES
        ${STE_APP_SOURCES}
        ${STE_UI_SOURCES}
        ${STE_MODEL_SOURCES}
        ${STE_SERVICE_SOURCES}
        ${STE_PERSISTENCE_SOURCES}
        ${STE_UTIL_SOURCES}
)

if(STE_CORE_SOURCES)
    add_library(ste_core STATIC ${STE_CORE_SOURCES})
    target_link_libraries(ste_core PUBLIC ste_deps)
    if(STE_ENABLE_PCH)
        target_precompile_headers(ste_core PRIVATE
                <QByteArray>
                <QColor>
                <QDateTime>
                <QImage>
                <QMetaObject>
                <QObject>
                <QPointer>
                <QSet>
                <QSize>
                <QString>
                <QStringList>
                <QTextBlock>
                <QTextDocument>
                <QWidget>
                <algorithm>
                <cstdint>
                <functional>
                <memory>
                <optional>
                <utility>
                <vector>
        )
    endif()
endif()

# ------------------------------------------------------------------------------
# Main executable
# ------------------------------------------------------------------------------
set(STE_EXECUTABLE_SOURCES
        src/main.cpp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/resources.qrc")
    list(APPEND STE_EXECUTABLE_SOURCES resources/resources.qrc)
endif()

if(WIN32)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/app.rc")
        list(APPEND STE_EXECUTABLE_SOURCES packaging/windows/app.rc)
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/app.manifest")
        list(APPEND STE_EXECUTABLE_SOURCES packaging/windows/app.manifest)
    endif()
    add_executable(simple-text-editor WIN32 ${STE_EXECUTABLE_SOURCES})
else()
    add_executable(simple-text-editor ${STE_EXECUTABLE_SOURCES})
endif()

if(TARGET ste_core)
    target_link_libraries(simple-text-editor PRIVATE ste_core)
else()
    target_link_libraries(simple-text-editor PRIVATE ste_deps)
endif()

# ------------------------------------------------------------------------------
# Release optimizations (LTO) and Portable Mode ($ORIGIN/lib)
# ------------------------------------------------------------------------------
if(STE_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT STE_IPO_SUPPORTED OUTPUT STE_IPO_ERROR)
    if(STE_IPO_SUPPORTED)
        set_property(TARGET simple-text-editor PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
        if(TARGET ste_core)
            set_property(TARGET ste_core PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
        endif()
    else()
        message(WARNING "LTO/IPO is not supported by the current compiler: ${STE_IPO_ERROR}")
    endif()
endif()

if(STE_PORTABLE_BUILD AND UNIX AND NOT APPLE)
    set_target_properties(simple-text-editor PROPERTIES
            BUILD_RPATH "$ORIGIN/lib"
            INSTALL_RPATH "$ORIGIN/lib"
            INSTALL_RPATH_USE_LINK_PATH FALSE
    )
endif()

# ------------------------------------------------------------------------------
# Native install rules (GNUInstallDirs)
# ------------------------------------------------------------------------------
include(GNUInstallDirs)

install(TARGETS simple-text-editor
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

if(UNIX AND NOT APPLE)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/simple-text-editor.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
    )

    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/simple-text-editor.svg"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
    )
endif()

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/simple-text-editor"
)

# ------------------------------------------------------------------------------
# Unit tests (CTest)
# ------------------------------------------------------------------------------
if(STE_BUILD_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
