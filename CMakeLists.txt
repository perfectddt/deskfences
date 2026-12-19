cmake_minimum_required(VERSION 3.20)
project(DeskFences LANGUAGES CXX RC)

add_executable(DeskFences WIN32 src/main.cpp src/app_icon.rc src/appearance.cpp src/appearance.rc src/desktop.cpp src/desktop_catalog.cpp
    src/color_picker.cpp src/color_picker.rc
    src/desktop_monitor.cpp src/desktop_picker.cpp src/desktop_placement.cpp src/desktop_rule.cpp src/dialog_style.cpp
    src/desktop_picker.rc src/rule_store.cpp src/fence_icons.cpp src/fence_search.cpp src/layout.cpp src/peek_shortcut.cpp src/peek_shortcut.rc
    src/plugin_store.cpp src/plugins.cpp src/plugins.rc src/org_tasks.cpp src/todo_tasks.cpp
    src/portal.cpp src/portal_drop.cpp src/fence_files.cpp src/fence_shell.cpp src/shell_menu.cpp src/shell_menu.rc
    src/snapshots.cpp src/snapshots.rc src/wallpaper.cpp src/wallpaper.rc src/settings.cpp src/settings.rc
    src/desktop_pages.cpp src/desktop_pages.rc src/icon_pages.cpp src/organizer.cpp src/organizer.rc
    src/appearance_templates.cpp src/appearance_templates.rc src/item_selection.cpp src/menu_style.cpp
    src/ui_theme.cpp src/ui_theme_editor.cpp src/ui_theme.rc)
set_property(SOURCE src/app_icon.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/deskfences.ico")
target_include_directories(DeskFences PRIVATE $<$<COMPILE_LANGUAGE:RC>:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_compile_features(DeskFences PRIVATE cxx_std_20)
target_compile_definitions(DeskFences PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_link_libraries(DeskFences PRIVATE user32 gdi32 dwmapi shell32 ole32 uuid comctl32 comdlg32 windowscodecs uxtheme msimg32)

add_library(DeskFencesTodo SHARED plugins/todo/todo_plugin.cpp src/org_tasks.cpp src/todo_tasks.cpp src/plugin_store.cpp)
target_compile_features(DeskFencesTodo PRIVATE cxx_std_20)
target_compile_definitions(DeskFencesTodo PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_include_directories(DeskFencesTodo PRIVATE src)
target_link_libraries(DeskFencesTodo PRIVATE user32 gdi32 shell32 ole32 uuid comctl32 uxtheme windowscodecs)
set_target_properties(DeskFencesTodo PROPERTIES OUTPUT_NAME DeskFences.Todo PREFIX "" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
if(MSVC)
    target_compile_options(DeskFencesTodo PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8>)
elseif(MINGW)
    target_compile_options(DeskFencesTodo PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>)
    target_link_options(DeskFencesTodo PRIVATE -static)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/settings-ui-qa.cpp")
add_executable(Settings-UI-QA WIN32 build/settings-ui-qa.cpp src/appearance.cpp src/appearance.rc src/desktop_catalog.cpp
    src/color_picker.cpp src/color_picker.rc
    src/desktop_monitor.cpp src/desktop_picker.cpp src/desktop_placement.cpp src/desktop_rule.cpp src/dialog_style.cpp
    src/desktop.cpp src/desktop_picker.rc src/rule_store.cpp src/fence_icons.cpp src/layout.cpp src/peek_shortcut.cpp src/peek_shortcut.rc
    src/plugin_store.cpp src/plugins.cpp src/plugins.rc src/org_tasks.cpp src/todo_tasks.cpp src/fence_search.cpp src/fence_files.cpp src/shell_menu.cpp src/shell_menu.rc
    src/snapshots.cpp src/snapshots.rc src/wallpaper.cpp src/wallpaper.rc src/settings.cpp src/settings.rc
    src/desktop_pages.cpp src/desktop_pages.rc src/organizer.cpp src/organizer.rc
    src/appearance_templates.cpp src/appearance_templates.rc src/item_selection.cpp src/menu_style.cpp
    src/ui_theme.cpp src/ui_theme_editor.cpp src/ui_theme.rc)
target_include_directories(Settings-UI-QA PRIVATE $<$<COMPILE_LANGUAGE:RC>:${CMAKE_CURRENT_SOURCE_DIR}/src> src)
target_compile_features(Settings-UI-QA PRIVATE cxx_std_20)
target_compile_definitions(Settings-UI-QA PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_link_libraries(Settings-UI-QA PRIVATE user32 gdi32 dwmapi shell32 ole32 uuid comctl32 comdlg32 windowscodecs uxtheme msimg32)
if(MSVC)
    target_compile_options(Settings-UI-QA PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8>)
elseif(MINGW)
    target_compile_options(Settings-UI-QA PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>)
    target_link_options(Settings-UI-QA PRIVATE -municode -static)
endif()
endif()

if(MSVC)
    target_compile_options(DeskFences PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8>)
    set_property(TARGET DeskFences PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(MINGW)
    target_compile_options(DeskFences PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>)
    target_link_options(DeskFences PRIVATE -municode -static)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(DeskFencesSelectionTest tests/item_selection_test.cpp src/item_selection.cpp src/menu_style.cpp)
    target_compile_features(DeskFencesSelectionTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesSelectionTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesSelectionTest PRIVATE src)
    target_link_libraries(DeskFencesSelectionTest PRIVATE user32 gdi32 comctl32 msimg32 dwmapi)
    if(MSVC)
        target_compile_options(DeskFencesSelectionTest PRIVATE /utf-8)
    elseif(MINGW)
        target_link_options(DeskFencesSelectionTest PRIVATE -static)
    endif()
    add_test(NAME ItemSelection COMMAND DeskFencesSelectionTest)
    set_tests_properties(ItemSelection PROPERTIES TIMEOUT 15)

    add_executable(DeskFencesFilesTest tests/fence_files_test.cpp src/fence_files.cpp)
    target_compile_features(DeskFencesFilesTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesFilesTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(DeskFencesFilesTest PRIVATE src)
    target_link_libraries(DeskFencesFilesTest PRIVATE user32 shell32 ole32 uuid)
    if(MSVC)
        target_compile_options(DeskFencesFilesTest PRIVATE /utf-8)
    endif()
    add_test(NAME FenceFiles COMMAND DeskFencesFilesTest)
    set_tests_properties(FenceFiles PROPERTIES TIMEOUT 30)

    add_executable(DeskFencesSettingsWindowTest tests/settings_window_test.cpp
        src/settings.cpp src/settings.rc src/dialog_style.cpp src/appearance.cpp src/appearance.rc
        src/color_picker.cpp src/color_picker.rc src/desktop_pages.cpp src/desktop_pages.rc
        src/layout.cpp src/wallpaper.cpp src/desktop_placement.cpp src/ui_theme.cpp
        src/ui_theme_editor.cpp src/ui_theme.rc src/peek_shortcut.cpp src/peek_shortcut.rc)
    target_compile_features(DeskFencesSettingsWindowTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesSettingsWindowTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesSettingsWindowTest PRIVATE src)
    target_link_libraries(DeskFencesSettingsWindowTest PRIVATE user32 gdi32 dwmapi comctl32 comdlg32 uxtheme shell32 ole32 uuid windowscodecs msimg32)
    if(MSVC)
        target_compile_options(DeskFencesSettingsWindowTest PRIVATE /utf-8)
    endif()
    add_test(NAME SettingsWindow COMMAND DeskFencesSettingsWindowTest)
    set_tests_properties(SettingsWindow PROPERTIES TIMEOUT 45)

    add_executable(DeskFencesLayoutTest tests/layout_test.cpp src/layout.cpp src/snapshots.cpp src/appearance_templates.cpp
        src/appearance.cpp src/color_picker.cpp src/wallpaper.cpp src/dialog_style.cpp src/desktop_placement.cpp src/ui_theme.cpp)
    target_compile_features(DeskFencesLayoutTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesLayoutTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesLayoutTest PRIVATE src)
    target_link_libraries(DeskFencesLayoutTest PRIVATE shell32 ole32 uuid user32 gdi32
        comdlg32 comctl32 dwmapi windowscodecs uxtheme msimg32)
    if(MSVC)
        target_compile_options(DeskFencesLayoutTest PRIVATE /utf-8)
    endif()
    add_test(NAME LayoutRoundTrip COMMAND DeskFencesLayoutTest)

    add_executable(DeskFencesPortalDropTest tests/portal_drop_test.cpp src/portal_drop.cpp)
    target_compile_features(DeskFencesPortalDropTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesPortalDropTest PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(DeskFencesPortalDropTest PRIVATE src)
    target_link_libraries(DeskFencesPortalDropTest PRIVATE shell32 ole32 uuid user32)
    add_test(NAME PortalDrop COMMAND DeskFencesPortalDropTest)
    set_tests_properties(PortalDrop PROPERTIES TIMEOUT 30)

    add_executable(DeskFencesDesktopRuleTest tests/desktop_rule_test.cpp src/desktop_rule.cpp src/desktop_monitor.cpp)
    target_compile_features(DeskFencesDesktopRuleTest PRIVATE cxx_std_20)
    target_include_directories(DeskFencesDesktopRuleTest PRIVATE src)
    target_link_libraries(DeskFencesDesktopRuleTest PRIVATE shell32 ole32 uuid)
    if(MSVC)
        target_compile_options(DeskFencesDesktopRuleTest PRIVATE /utf-8)
    endif()
    add_test(NAME DesktopRule COMMAND DeskFencesDesktopRuleTest)

    add_executable(DeskFencesIconPagesTest tests/icon_pages_test.cpp src/icon_pages.cpp src/desktop.cpp)
    target_compile_features(DeskFencesIconPagesTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesIconPagesTest PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN
        WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesIconPagesTest PRIVATE src)
    target_link_libraries(DeskFencesIconPagesTest PRIVATE user32 shell32 ole32 uuid)
    add_test(NAME IconPages COMMAND DeskFencesIconPagesTest)

    add_executable(DeskFencesDesktopPlacementTest tests/desktop_placement_test.cpp src/desktop_placement.cpp)
    target_compile_features(DeskFencesDesktopPlacementTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesDesktopPlacementTest PRIVATE NOMINMAX UNICODE _UNICODE WINVER=0x0A00)
    target_include_directories(DeskFencesDesktopPlacementTest PRIVATE src)
    target_link_libraries(DeskFencesDesktopPlacementTest PRIVATE user32 gdi32)
    add_test(NAME DesktopPlacement COMMAND DeskFencesDesktopPlacementTest)

    add_executable(DeskFencesIconsTest tests/fence_icons_test.cpp src/fence_icons.cpp)
    target_compile_features(DeskFencesIconsTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesIconsTest PRIVATE NOMINMAX UNICODE _UNICODE WINVER=0x0A00)
    target_include_directories(DeskFencesIconsTest PRIVATE src)
    target_link_libraries(DeskFencesIconsTest PRIVATE user32 gdi32 shell32 ole32)
    add_test(NAME FenceIcons COMMAND DeskFencesIconsTest)

    add_executable(DeskFencesPluginStoreTest tests/plugin_store_test.cpp src/plugin_store.cpp src/fence_search.cpp)
    target_compile_features(DeskFencesPluginStoreTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesPluginStoreTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(DeskFencesPluginStoreTest PRIVATE src)
    if(MSVC)
        target_compile_options(DeskFencesPluginStoreTest PRIVATE /utf-8)
    endif()
    add_test(NAME PluginStore COMMAND DeskFencesPluginStoreTest)

    add_executable(DeskFencesRuleStoreTest tests/rule_store_test.cpp src/rule_store.cpp src/layout.cpp
        src/desktop_rule.cpp src/desktop_placement.cpp src/ui_theme.cpp)
    target_compile_features(DeskFencesRuleStoreTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesRuleStoreTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesRuleStoreTest PRIVATE src)
    target_link_libraries(DeskFencesRuleStoreTest PRIVATE shell32 ole32 uuid user32)
    if(MSVC)
        target_compile_options(DeskFencesRuleStoreTest PRIVATE /utf-8)
    endif()
    add_test(NAME RuleStore COMMAND DeskFencesRuleStoreTest)

    add_executable(DeskFencesOrgTasksTest tests/org_tasks_test.cpp src/org_tasks.cpp)
    target_compile_features(DeskFencesOrgTasksTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesOrgTasksTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesOrgTasksTest PRIVATE src)
    target_link_libraries(DeskFencesOrgTasksTest PRIVATE user32)
    if(MSVC)
        target_compile_options(DeskFencesOrgTasksTest PRIVATE /utf-8)
    endif()
    add_test(NAME OrgTasks COMMAND DeskFencesOrgTasksTest)

    add_executable(DeskFencesTodoPluginTest tests/todo_plugin_test.cpp
        src/plugins.cpp src/plugins.rc src/plugin_store.cpp src/org_tasks.cpp src/todo_tasks.cpp
        src/fence_search.cpp src/dialog_style.cpp src/ui_theme.cpp
        src/color_picker.cpp src/wallpaper.cpp)
    target_compile_features(DeskFencesTodoPluginTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesTodoPluginTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesTodoPluginTest PRIVATE src)
    target_link_libraries(DeskFencesTodoPluginTest PRIVATE user32 gdi32 shell32 ole32 uuid comctl32 comdlg32 dwmapi uxtheme psapi windowscodecs msimg32)
    add_dependencies(DeskFencesTodoPluginTest DeskFencesTodo)
    if(MSVC)
        target_compile_options(DeskFencesTodoPluginTest PRIVATE /utf-8)
    elseif(MINGW)
        target_link_options(DeskFencesTodoPluginTest PRIVATE -static)
    endif()
    add_test(NAME TodoPluginUI COMMAND DeskFencesTodoPluginTest)
    set_tests_properties(TodoPluginUI PROPERTIES TIMEOUT 60)

    add_executable(DeskFencesTodoTasksTest tests/todo_tasks_test.cpp src/todo_tasks.cpp)
    target_compile_features(DeskFencesTodoTasksTest PRIVATE cxx_std_20)
    target_compile_definitions(DeskFencesTodoTasksTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_include_directories(DeskFencesTodoTasksTest PRIVATE src)
    target_link_libraries(DeskFencesTodoTasksTest PRIVATE user32 gdi32)
    if(MSVC)
        target_compile_options(DeskFencesTodoTasksTest PRIVATE /utf-8)
    endif()
    add_test(NAME TodoTasks COMMAND DeskFencesTodoTasksTest)
endif()
