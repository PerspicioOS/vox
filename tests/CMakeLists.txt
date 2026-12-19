# Testes automáticos do Vox (QtTest). Rodar: cd build && ctest --output-on-failure
find_package(Qt6 REQUIRED COMPONENTS Test Qml)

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
