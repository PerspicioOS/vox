cmake_minimum_required(VERSION 3.21)
project(Vox VERSION 0.1.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(VOX_BUILD_TESTS "Compilar os testes automáticos" ON)
option(VOX_BUILD_BENCH "Compilar o voxbench (medições de desempenho)" OFF)

find_package(Qt6 6.7 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus)
find_package(PkgConfig REQUIRED)
# Motor de emulação: libvterm (licença MIT), pacote libvterm-dev no Debian
pkg_check_modules(VTERM REQUIRED IMPORTED_TARGET vterm>=0.3)
include(GNUInstallDirs)

qt_standard_project_setup(REQUIRES 6.7)

# ---------- Núcleo (sem interface): PTY, emulador, cores, teclado, preferências ----------
# Biblioteca estática usada pelo aplicativo e pelos testes.
add_library(voxcore STATIC
    src/core/ptyprocess.h src/core/ptyprocess.cpp
    src/core/terminalemulator.h src/core/terminalemulator.cpp
    src/core/links.h src/core/links.cpp
    src/core/commandtracker.h src/core/commandtracker.cpp
    src/core/colorscheme.h src/core/colorscheme.cpp
    src/ui/inputmapping.h src/ui/inputmapping.cpp
    src/ui/boxdrawing.h src/ui/boxdrawing.cpp
)
target_include_directories(voxcore PUBLIC src)
target_link_libraries(voxcore PUBLIC Qt6::Core Qt6::Gui PkgConfig::VTERM)
target_compile_definitions(voxcore PUBLIC VOX_VERSION="${PROJECT_VERSION}")

# ---------- Aplicativo ----------
qt_add_executable(vox src/main.cpp)

qt_add_qml_module(vox
    URI Vox
    VERSION 1.0
    DEPENDENCIES QtQuick
    SOURCES
        src/core/terminalsession.h src/core/terminalsession.cpp
        src/ui/terminalview.h src/ui/terminalview.cpp
        src/ui/iconprovider.h src/ui/iconprovider.cpp
        src/app/settings.h src/app/settings.cpp
        src/app/application.h src/app/application.cpp
        src/app/notifier.h src/app/notifier.cpp
    QML_FILES
        qml/Main.qml
        qml/TerminalTab.qml
        qml/TabStrip.qml
        qml/SearchBar.qml
        qml/SettingsWindow.qml
        qml/controls/SettingSwitch.qml
        qml/controls/OptionSelector.qml
        qml/controls/NumberStepper.qml
        qml/controls/SettingRow.qml
        qml/controls/ShortcutButton.qml
)

qt_add_resources(vox icons
    PREFIX "/vox/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons"
    FILES assets/icons/vox.svg
)

# O registro de tipos QML gerado inclui os cabeçalhos pelo nome simples
target_include_directories(vox PRIVATE src src/app src/core src/ui)

target_link_libraries(vox PRIVATE
    voxcore Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)

# A aparência (tema, janela Liquid Glass com desfoque do KWin, barra de título, botões, menus,
# diálogos, avisos, barra lateral) vem do módulo QML Perspicio.UI (pacote
# qml6-module-perspicio-ui), instalado no sistema. O Vox não leva cópia da biblioteca.

# ---------- Instalação ----------
install(TARGETS vox RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/vox.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/org.perspicioos.vox.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES docs/vox.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES assets/icons/vox.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
foreach(size 16 22 24 32 48 64 128 256)
    if(EXISTS ${CMAKE_SOURCE_DIR}/assets/icons/vox-${size}.png)
        install(FILES assets/icons/vox-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME vox.png)
    endif()
endforeach()

# ---------- Medições de desempenho (voxbench) ----------
if(VOX_BUILD_BENCH)
    qt_add_executable(voxbench bench/voxbench.cpp
        src/ui/terminalview.h src/ui/terminalview.cpp
        src/core/terminalsession.h src/core/terminalsession.cpp)
    target_include_directories(voxbench PRIVATE src)
    target_link_libraries(voxbench PRIVATE voxcore Qt6::Gui Qt6::Qml Qt6::Quick)
endif()

# ---------- Testes ----------
if(VOX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
