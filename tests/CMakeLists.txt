# Testes automáticos do Vox (QtTest). Rodar: cd build && ctest --output-on-failure
find_package(Qt6 REQUIRED COMPONENTS Test Qml DBus Quick)

function(vox_test name)
    qt_add_executable(${name} ${name}.cpp ${ARGN})
    target_link_libraries(${name} PRIVATE voxcore Qt6::Test Qt6::Qml)
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_ALL=C.UTF-8")
endfunction()

vox_test(tst_emulator)
vox_test(tst_input)
vox_test(tst_pty)
vox_test(tst_screen_oracle)
target_link_libraries(tst_screen_oracle PRIVATE PkgConfig::VTERM)
vox_test(tst_settings ${PROJECT_SOURCE_DIR}/src/app/settings.h ${PROJECT_SOURCE_DIR}/src/app/settings.cpp)

vox_test(tst_links ${PROJECT_SOURCE_DIR}/src/core/terminalsession.h ${PROJECT_SOURCE_DIR}/src/core/terminalsession.cpp)

# Avisos: num barramento D-Bus particular, quando dá (dbus-run-session); senão o teste se pula
qt_add_executable(tst_notifier tst_notifier.cpp
    ${PROJECT_SOURCE_DIR}/src/app/notifier.h ${PROJECT_SOURCE_DIR}/src/app/notifier.cpp)
target_link_libraries(tst_notifier PRIVATE voxcore Qt6::Test Qt6::DBus)
target_include_directories(tst_notifier PRIVATE ${PROJECT_SOURCE_DIR}/src)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_notifier COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_notifier>)
else()
    add_test(NAME tst_notifier COMMAND tst_notifier)
endif()
set_tests_properties(tst_notifier PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_ALL=C.UTF-8")

# A área do terminal de verdade (janela fora da tela): teclas, Ctrl+clique e arrastar
vox_test(tst_view
    ${PROJECT_SOURCE_DIR}/src/ui/terminalview.h ${PROJECT_SOURCE_DIR}/src/ui/terminalview.cpp
    ${PROJECT_SOURCE_DIR}/src/core/terminalsession.h ${PROJECT_SOURCE_DIR}/src/core/terminalsession.cpp)
target_link_libraries(tst_view PRIVATE Qt6::Quick Qt6::Gui)
