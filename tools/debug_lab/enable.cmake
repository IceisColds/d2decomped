# SPDX-License-Identifier: GPL-3.0-or-later
# Opt in with -DCMAKE_PROJECT_D2Decomp_INCLUDE=/absolute/path/to/enable.cmake
function(d2d_lab_targets)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(gen "${CMAKE_BINARY_DIR}/debug-lab")
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${dir}/prepare.py" "${dir}/../../tests/game/test_autopilot_play.cpp"
        "${dir}/../../tests/game/test_offline_act5.cpp" "${dir}/../../tests/game/test_offline_party.cpp")
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${dir}/prepare.py" "${gen}" COMMAND_ERROR_IS_FATAL ANY)
    foreach(kind solo party act5)
        add_executable(lab_${kind} EXCLUDE_FROM_ALL "${gen}/lab_${kind}.cpp")
        target_link_libraries(lab_${kind} PRIVATE autopilot)
        target_include_directories(lab_${kind} PRIVATE "${dir}" "${dir}/../../tests")
        target_compile_definitions(lab_${kind} PRIVATE D2D_TEST_SKIPPED=77)
        set_target_properties(lab_${kind} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${gen}/bin/$<0:>")
    endforeach()
    add_executable(lab_fixture EXCLUDE_FROM_ALL "${dir}/fixture.cpp")
    target_link_libraries(lab_fixture PRIVATE autopilot)
    set_target_properties(lab_fixture PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${gen}/bin/$<0:>")
    add_custom_target(debug_lab DEPENDS lab_solo lab_party lab_act5 lab_fixture)
endfunction()
cmake_language(DEFER CALL d2d_lab_targets)
