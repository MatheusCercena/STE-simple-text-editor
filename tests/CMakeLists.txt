add_executable(test_smoke
        test_smoke.cpp
)

target_link_libraries(test_smoke PRIVATE
        ste_deps
        Qt6::Test
)

add_test(NAME test_smoke COMMAND test_smoke)

add_executable(test_memory_tuning
        test_memory_tuning.cpp
)

target_link_libraries(test_memory_tuning PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_memory_tuning COMMAND test_memory_tuning)
set_tests_properties(test_memory_tuning PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_secure_buffer
        test_secure_buffer.cpp
)

target_link_libraries(test_secure_buffer PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_secure_buffer COMMAND test_secure_buffer)

add_executable(test_single_instance_lock
        test_single_instance_lock.cpp
)

target_link_libraries(test_single_instance_lock PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_single_instance_lock COMMAND test_single_instance_lock)

add_executable(test_sqlite_connection
        test_sqlite_connection.cpp
)

target_link_libraries(test_sqlite_connection PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_sqlite_connection COMMAND test_sqlite_connection)

add_executable(test_database_repository
        test_database_repository.cpp
)

target_link_libraries(test_database_repository PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_database_repository COMMAND test_database_repository)

add_executable(test_database_worker
        test_database_worker.cpp
)

target_link_libraries(test_database_worker PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_database_worker COMMAND test_database_worker)

add_executable(test_password_dialog
        test_password_dialog.cpp
)

target_link_libraries(test_password_dialog PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_password_dialog COMMAND test_password_dialog)
set_tests_properties(test_password_dialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_node_tree_model
        test_node_tree_model.cpp
)

target_link_libraries(test_node_tree_model PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_node_tree_model COMMAND test_node_tree_model)

add_executable(test_main_layout
        test_main_layout.cpp
)

target_link_libraries(test_main_layout PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_main_layout COMMAND test_main_layout)
set_tests_properties(test_main_layout PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_sidebar_tree
        test_sidebar_tree.cpp
)

target_link_libraries(test_sidebar_tree PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_sidebar_tree COMMAND test_sidebar_tree)
set_tests_properties(test_sidebar_tree PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_trash_dialog
        test_trash_dialog.cpp
)

target_link_libraries(test_trash_dialog PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_trash_dialog COMMAND test_trash_dialog)
set_tests_properties(test_trash_dialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_note_editor
        test_note_editor.cpp
)

target_link_libraries(test_note_editor PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_note_editor COMMAND test_note_editor)
set_tests_properties(test_note_editor PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_html_sanitizer
        test_html_sanitizer.cpp
)

target_link_libraries(test_html_sanitizer PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_html_sanitizer COMMAND test_html_sanitizer)
set_tests_properties(test_html_sanitizer PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_toolbar_formatting
        test_toolbar_formatting.cpp
)

target_link_libraries(test_toolbar_formatting PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_toolbar_formatting COMMAND test_toolbar_formatting)
set_tests_properties(test_toolbar_formatting PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_note_cache
        test_note_cache.cpp
)

target_link_libraries(test_note_cache PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_note_cache COMMAND test_note_cache)
set_tests_properties(test_note_cache PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_session_controller
        test_session_controller.cpp
)

target_link_libraries(test_session_controller PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_session_controller COMMAND test_session_controller)

add_executable(test_session_wiring
        test_session_wiring.cpp
)

target_link_libraries(test_session_wiring PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_session_wiring COMMAND test_session_wiring)
set_tests_properties(test_session_wiring PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
set_tests_properties(test_session_controller PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_heading_index
        test_heading_index.cpp
)

target_link_libraries(test_heading_index PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_heading_index COMMAND test_heading_index)
set_tests_properties(test_heading_index PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_special_char_picker
        test_special_char_picker.cpp
)

target_link_libraries(test_special_char_picker PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_special_char_picker COMMAND test_special_char_picker)
set_tests_properties(test_special_char_picker PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_image_pipeline
        test_image_pipeline.cpp
)

target_link_libraries(test_image_pipeline PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_image_pipeline COMMAND test_image_pipeline)
set_tests_properties(test_image_pipeline PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_image_insertion
        test_image_insertion.cpp
)

target_link_libraries(test_image_insertion PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_image_insertion COMMAND test_image_insertion)
set_tests_properties(test_image_insertion PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_image_lazy_loading
        test_image_lazy_loading.cpp
)

target_link_libraries(test_image_lazy_loading PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_image_lazy_loading COMMAND test_image_lazy_loading)
set_tests_properties(test_image_lazy_loading PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_image_resize
        test_image_resize.cpp
)

target_link_libraries(test_image_resize PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_image_resize COMMAND test_image_resize)
set_tests_properties(test_image_resize PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_image_dialogs
        test_image_dialogs.cpp
)

target_link_libraries(test_image_dialogs PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_image_dialogs COMMAND test_image_dialogs)
set_tests_properties(test_image_dialogs PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_search
        test_search.cpp
)

target_link_libraries(test_search PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_search COMMAND test_search)
set_tests_properties(test_search PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_spell_checker
        test_spell_checker.cpp
)

target_link_libraries(test_spell_checker PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_spell_checker COMMAND test_spell_checker)
set_tests_properties(test_spell_checker PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_backup_service
        test_backup_service.cpp
)

target_link_libraries(test_backup_service PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_backup_service COMMAND test_backup_service)
set_tests_properties(test_backup_service PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_exporters
        test_exporters.cpp
)

target_link_libraries(test_exporters PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_exporters COMMAND test_exporters)
set_tests_properties(test_exporters PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_vault_lifecycle
        test_vault_lifecycle.cpp
)

target_link_libraries(test_vault_lifecycle PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_vault_lifecycle COMMAND test_vault_lifecycle)
set_tests_properties(test_vault_lifecycle PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_settings_dialog
        test_settings_dialog.cpp
)

target_link_libraries(test_settings_dialog PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_settings_dialog COMMAND test_settings_dialog)
set_tests_properties(test_settings_dialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_qa_soak
        test_qa_soak.cpp
)

target_link_libraries(test_qa_soak PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_qa_soak COMMAND test_qa_soak)
set_tests_properties(test_qa_soak PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(test_app_paths_config
        test_app_paths_config.cpp
)

target_link_libraries(test_app_paths_config PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME test_app_paths_config COMMAND test_app_paths_config)
set_tests_properties(test_app_paths_config PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(bench_performance
        bench_performance.cpp
)

target_link_libraries(bench_performance PRIVATE
        ste_core
        Qt6::Test
)

add_test(NAME bench_performance_smoke COMMAND bench_performance)
set_tests_properties(bench_performance_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;STE_BENCH_QUICK=1"
)

if(STE_ENABLE_PCH)
    set(STE_CORE_TEST_TARGETS
            test_memory_tuning
            test_secure_buffer
            test_single_instance_lock
            test_sqlite_connection
            test_database_repository
            test_database_worker
            test_password_dialog
            test_node_tree_model
            test_main_layout
            test_sidebar_tree
            test_trash_dialog
            test_note_editor
            test_html_sanitizer
            test_toolbar_formatting
            test_note_cache
            test_session_controller
            test_session_wiring
            test_heading_index
            test_special_char_picker
            test_image_pipeline
            test_image_insertion
            test_image_lazy_loading
            test_image_resize
            test_image_dialogs
            test_search
            test_spell_checker
            test_backup_service
            test_exporters
            test_vault_lifecycle
            test_settings_dialog
            test_qa_soak
            test_app_paths_config
            bench_performance
    )

    target_precompile_headers(test_secure_buffer PRIVATE
            <QByteArray>
            <QColor>
            <QImage>
            <QMetaObject>
            <QObject>
            <QSignalSpy>
            <QString>
            <QTemporaryDir>
            <QTextBlock>
            <QTextDocument>
            <QWidget>
            <QtTest>
            <algorithm>
            <memory>
            <optional>
            <utility>
            <vector>
    )

    foreach(_ste_test_target IN LISTS STE_CORE_TEST_TARGETS)
        if(NOT _ste_test_target STREQUAL "test_secure_buffer")
            target_precompile_headers(${_ste_test_target} REUSE_FROM test_secure_buffer)
        endif()
    endforeach()
    unset(_ste_test_target)
endif()

if(WIN32)
    target_link_libraries(test_memory_tuning PRIVATE psapi)
    target_link_libraries(test_qa_soak PRIVATE psapi)
    target_link_libraries(bench_performance PRIVATE psapi)

    set(_ste_all_ctest_names
            test_smoke
            test_memory_tuning
            test_secure_buffer
            test_single_instance_lock
            test_sqlite_connection
            test_database_repository
            test_database_worker
            test_password_dialog
            test_node_tree_model
            test_main_layout
            test_sidebar_tree
            test_trash_dialog
            test_note_editor
            test_html_sanitizer
            test_toolbar_formatting
            test_note_cache
            test_session_controller
            test_session_wiring
            test_heading_index
            test_special_char_picker
            test_image_pipeline
            test_image_insertion
            test_image_lazy_loading
            test_image_resize
            test_image_dialogs
            test_search
            test_spell_checker
            test_backup_service
            test_exporters
            test_vault_lifecycle
            test_settings_dialog
            test_qa_soak
            test_app_paths_config
            bench_performance_smoke
    )

    set(_ste_win_dll_dirs "")
    if(DEFINED Qt6_DIR)
        get_filename_component(_ste_qt_bin_dir "${Qt6_DIR}/../../../bin" ABSOLUTE)
        if(EXISTS "${_ste_qt_bin_dir}")
            list(APPEND _ste_win_dll_dirs "${_ste_qt_bin_dir}")
        endif()
        unset(_ste_qt_bin_dir)
    endif()
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND EXISTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
            list(APPEND _ste_win_dll_dirs "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
        elseif(EXISTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
            list(APPEND _ste_win_dll_dirs "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
        endif()
    endif()

    foreach(_ste_test_name IN LISTS _ste_all_ctest_names)
        foreach(_ste_dll_dir IN LISTS _ste_win_dll_dirs)
            set_property(TEST ${_ste_test_name} APPEND PROPERTY
                    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_ste_dll_dir}"
            )
        endforeach()
    endforeach()
    unset(_ste_all_ctest_names)
    unset(_ste_win_dll_dirs)
    unset(_ste_test_name)
    unset(_ste_dll_dir)
endif()
