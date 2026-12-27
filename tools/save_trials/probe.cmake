# SPDX-License-Identifier: GPL-3.0-or-later
function(d2d_save_probe)
    add_executable(save_probe EXCLUDE_FROM_ALL "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/probe.cpp")
    target_link_libraries(save_probe PRIVATE autopilot)
    set_target_properties(save_probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/save-trials/$<0:>")
endfunction()
cmake_language(DEFER CALL d2d_save_probe)
