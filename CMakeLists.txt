cmake_minimum_required(VERSION 3.16)
project(TOS LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Threads REQUIRED)
find_package(X11 REQUIRED)
option(TOS_WITH_WEBENGINE "Build with Qt6 WebEngine browser" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets)
if(TOS_WITH_WEBENGINE)
    find_package(Qt6 QUIET COMPONENTS WebEngineCore WebEngineWidgets)
endif()

add_executable(cppos
    src/main.cpp

    src/core/os_core.c
    src/core/os_core.h
    src/core/sandbox_core.c
    src/core/sandbox_core.h
    src/core/plugin_core.c
    src/core/plugin_core.h
    src/core/tos_container.c
    src/core/tos_container.h
    src/core/tos_ipc.h
    src/core/BootScreen.hpp
    src/core/Theme.hpp
    src/core/OSWindow.hpp
    src/core/TLang.hpp
    src/core/X11AppContainer.hpp

    src/shell/DesktopOverlays.hpp
    src/shell/Desktop.hpp
    src/shell/DesktopShell.cpp
    src/shell/DesktopIcons.cpp
    src/shell/DesktopLauncher.cpp
    src/shell/DesktopControls.cpp
    src/shell/DesktopCapture.cpp
    src/shell/DesktopX11.cpp
    src/shell/DesktopConfig.cpp

    src/apps/browser/Browser.hpp
    src/apps/cleaner/Cleaner.hpp
    src/apps/code_editor/CodeEditor.hpp
    src/apps/file_manager/FileManager.hpp
    src/apps/media_viewer/MediaViewer.hpp
    src/apps/settings/Settings.hpp
    src/apps/terminal/Terminal.hpp
    src/apps/task_manager/TaskManager.hpp
    src/apps/screen_recorder/ScreenRecorder.hpp
)

target_include_directories(cppos PRIVATE
    src
    src/core
    src/shell
    src/apps/browser
    src/apps/cleaner
    src/apps/code_editor
    src/apps/file_manager
    src/apps/installer
    src/apps/media_viewer
    src/apps/settings
    src/apps/task_manager
    src/apps/terminal
    src/apps/screen_recorder
    ${X11_INCLUDE_DIR}
)

include(CheckIncludeFile)
check_include_file("linux/landlock.h" TOS_HAVE_LANDLOCK_H)

target_compile_definitions(cppos PRIVATE CPPOS_HAS_MULTIMEDIA)
if(TOS_HAVE_LANDLOCK_H)
    target_compile_definitions(cppos PRIVATE TOS_HAS_LANDLOCK=1)
endif()

target_link_libraries(cppos PRIVATE
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    Threads::Threads
    ${X11_LIBRARIES}
    ${CMAKE_DL_LIBS}
)

if(TARGET X11::Xext)
    target_link_libraries(cppos PRIVATE X11::Xext)
elseif(X11_Xext_LIB)
    target_link_libraries(cppos PRIVATE ${X11_Xext_LIB})
else()
    target_link_libraries(cppos PRIVATE Xext)
endif()

if(TARGET Qt6::WebEngineWidgets)
    target_compile_definitions(cppos PRIVATE CPPOS_HAS_WEBENGINE)
    target_link_libraries(cppos PRIVATE
        Qt6::WebEngineCore
        Qt6::WebEngineWidgets
    )
endif()
