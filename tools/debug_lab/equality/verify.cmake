# SPDX-License-Identifier: GPL-3.0-or-later
function(d2d_equality_targets)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(gen "${CMAKE_BINARY_DIR}/verify")
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(probe "${PROJECT_SOURCE_DIR}/tools/save_trials/probe.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${dir}/generate.py" "${PROJECT_SOURCE_DIR}/tools/debug_lab/prepare.py"
        "${PROJECT_SOURCE_DIR}/tests/game/test_autopilot_play.cpp"
        "${PROJECT_SOURCE_DIR}/tests/game/test_offline_party.cpp"
        "${PROJECT_SOURCE_DIR}/tests/game/test_offline_act5.cpp")
    set(kinds solo act5 party)
    if(EXISTS "${probe}")
        list(APPEND kinds save)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${probe}")
    endif()
    execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${dir}/generate.py"
        "${PROJECT_SOURCE_DIR}" "${gen}" COMMAND_ERROR_IS_FATAL ANY)
    add_custom_target(debug_verify)
    foreach(kind IN LISTS kinds)
        add_executable(verify_${kind} EXCLUDE_FROM_ALL "${gen}/verify_${kind}.cpp")
        target_link_libraries(verify_${kind} PRIVATE autopilot)
        target_include_directories(verify_${kind} PRIVATE "${dir}" "${dir}/.." "${PROJECT_SOURCE_DIR}/tests")
        target_compile_definitions(verify_${kind} PRIVATE D2D_TEST_SKIPPED=77)
        set_target_properties(verify_${kind} PROPERTIES OUTPUT_NAME "lab_${kind}"
            RUNTIME_OUTPUT_DIRECTORY "${gen}/bin/$<0:>")
        add_dependencies(debug_verify verify_${kind})
    endforeach()
endfunction()
cmake_language(DEFER CALL d2d_equality_targets)

function(d2d_equality_fixture)
    add_executable(verify_fixture EXCLUDE_FROM_ALL "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/fixture.cpp")
    target_link_libraries(verify_fixture PRIVATE autopilot)
    set_target_properties(verify_fixture PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/verify/bin/$<0:>")
endfunction()
cmake_language(DEFER CALL d2d_equality_fixture)
