# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)
# sppwav --version reports this version. The file properties of the Windows program and the Info.plist of the macOS app
# show it too.
project(sppwav VERSION 0.1.0 LANGUAGES CXX)

# xsflib contains the common code (bytes, files, WAV files, the tests' checks) and the CMake helpers. Its
# XsflibProject.cmake sets the C++ standard, a release build by default, the static C runtime and the compiler options
# that keep the output the same on every platform.
if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/externals/xsflib/CMakeLists.txt")
    message(FATAL_ERROR "externals/xsflib is missing. Run: git submodule update --init --recursive")
endif()
include(externals/xsflib/cmake/XsflibProject.cmake)
xsflib_project(WARNINGS_ON_EVERY_TARGET LIBRARIES xsflib)

# The codec: the encoder and the decoder of ITU-T G.722.1 Annex C in the mode of New Love Plus+.
xsflib_add_project_library(sppwav g7221 src/g7221/decoder.cpp src/g7221/encoder.cpp src/g7221/steps.cpp
                           src/g7221/tables.cpp src/g7221/transform.cpp)
target_link_libraries(sppwav_g7221 PUBLIC xsflib::common)

# The voice pack: its index, its settings, its lip-sync file, and the decode and the encode of a clip.
xsflib_add_project_library(sppwav spp src/spp/lip_sync.cpp src/spp/pack.cpp)
target_link_libraries(sppwav_spp PUBLIC sppwav::g7221 xsflib::common)

# The export of a pack to WAV files and the import of WAV files back (src/tool.h). The program and its tests link it.
add_library(sppwav_tool STATIC src/tool.cpp)
target_include_directories(sppwav_tool PUBLIC src)
target_link_libraries(sppwav_tool PUBLIC sppwav::spp xsflib::common)
xsflib_set_flags(sppwav_tool)

add_executable(sppwav src/main.cpp)
target_link_libraries(sppwav PRIVATE sppwav_tool xsflib::console)
xsflib_set_flags(sppwav)
xsflib_add_version(sppwav VERSION ${PROJECT_VERSION} DEFINE SPPWAV_VERSION DESCRIPTION "3DS voice pack converter"
                   PRODUCT sppwav COPYRIGHT "Copyright (c) 2026 the sppwav authors. MIT licence.")

# Windows: UTF-8 as the code page. A pack or a folder whose name the system's code page can't represent then opens.
xsflib_add_utf8_manifest(sppwav)

# Finder cannot drop files onto a command-line executable. Package it in a macOS droplet app, with the version in its
# Info.plist. A pack dropped on the app exports, and a folder imports.
xsflib_add_droplet_tool(sppwav APP_NAME Sppwav VERSION ${PROJECT_VERSION} ITEMS clips
                        DESCRIPTION "Drop 3DS voice packs (.spp) here to export their clips to WAV files, or folders of WAV files to import them back. Output goes in a folder beside each one."
                        PROMPT "Choose 3DS voice packs (.spp) to export:")

include(CTest)
if (BUILD_TESTING)
    xsflib_add_project_test(sppwav g7221 sppwav::g7221)
    xsflib_add_project_test(sppwav encoder sppwav::g7221)
    xsflib_add_project_test(sppwav spp sppwav::spp)
    xsflib_add_project_test(sppwav tool sppwav_tool)
    xsflib_add_version_test(sppwav VERSION ${PROJECT_VERSION})

    # Adds two tests of a command line that sppwav refuses. sppwav_cli_<name> passes when the program prints <message>.
    # CTest ignores the exit status of a test with PASS_REGULAR_EXPRESSION. sppwav_cli_<name>_status runs the command
    # line again and passes when the program exits with an error.
    function(sppwav_add_refused_test name message)
        add_test(NAME sppwav_cli_${name} COMMAND sppwav ${ARGN})
        set_tests_properties(sppwav_cli_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${message}")
        add_test(NAME sppwav_cli_${name}_status COMMAND sppwav ${ARGN})
        set_tests_properties(sppwav_cli_${name}_status PROPERTIES WILL_FAIL TRUE)
    endfunction()

    # The program on a small pack that sppwav_tool_test writes: the export, the import of the unchanged export, and the
    # comparison of the imported pack, index, settings and lip-sync file with those written. A run that exports the pack
    # and imports its folder at once is refused, and so are --output with two inputs, a --jobs that isn't a count of
    # threads and an option that sppwav doesn't have. The last test exports a copy of the pack from a folder whose name
    # has a character that the Western code page of Windows (1252) can't represent: the program reads its arguments as
    # UTF-8.
    set(cli ${CMAKE_CURRENT_BINARY_DIR}/cli)
    add_test(NAME sppwav_cli_files COMMAND sppwav_tool_test --write ${cli})
    add_test(NAME sppwav_cli_export COMMAND sppwav ${cli}/Voice.spp)
    add_test(NAME sppwav_cli_import COMMAND sppwav ${cli}/Voice_sppwav)
    sppwav_add_refused_test(export_over_input "Voice\\.spp exports into Voice_sppwav, another input"
                            ${cli}/Voice.spp ${cli}/Voice_sppwav)
    set_tests_properties(sppwav_cli_export_over_input sppwav_cli_export_over_input_status
                         PROPERTIES FIXTURES_REQUIRED sppwav_cli_export)
    foreach (file Voice.spp voice.bin Voice.dpb Voice.lip)
        add_test(NAME sppwav_cli_compare_${file}
                 COMMAND ${CMAKE_COMMAND} -E compare_files ${cli}/${file} ${cli}/Voice_sppwav_pack/${file})
        set_tests_properties(sppwav_cli_compare_${file} PROPERTIES FIXTURES_REQUIRED sppwav_cli_import)
    endforeach()
    set_tests_properties(sppwav_cli_files PROPERTIES FIXTURES_SETUP sppwav_cli_files)
    set_tests_properties(sppwav_cli_export PROPERTIES FIXTURES_REQUIRED sppwav_cli_files
                         FIXTURES_SETUP sppwav_cli_export
                         PASS_REGULAR_EXPRESSION "Voice\\.spp: 3 clips -> .*Voice_sppwav\n.*done: 3 exported, 0 failed")
    set_tests_properties(sppwav_cli_import PROPERTIES FIXTURES_REQUIRED sppwav_cli_export
                         FIXTURES_SETUP sppwav_cli_import
                         PASS_REGULAR_EXPRESSION "Voice_sppwav: 3 clips -> .*Voice_sppwav_pack\n.*done: 0 encoded, 3 kept, 0 failed")
    sppwav_add_refused_test(jobs "--jobs takes a number of threads from 1 to 1024, not '0'"
                            --jobs 0 ${cli}/Voice.spp)
    sppwav_add_refused_test(jobs_missing "--jobs takes a number of threads from 1 to 1024, not ''"
                            ${cli}/Voice.spp --jobs)
    sppwav_add_refused_test(unknown_option "unknown option --no-such-option" --no-such-option ${cli}/Voice.spp)
    sppwav_add_refused_test(output_two_inputs "--output names one output folder"
                            -o ${cli}/out ${cli}/Voice.spp ${cli}/Voice_sppwav)
    set(cli_utf8 "${CMAKE_CURRENT_BINARY_DIR}/cli 声")
    add_test(NAME sppwav_cli_utf8_files COMMAND ${CMAKE_COMMAND} -E copy_directory ${cli} ${cli_utf8})
    add_test(NAME sppwav_cli_utf8_export COMMAND sppwav ${cli_utf8}/Voice.spp)
    set_tests_properties(sppwav_cli_utf8_files PROPERTIES FIXTURES_REQUIRED sppwav_cli_import
                         FIXTURES_SETUP sppwav_cli_utf8_files)
    set_tests_properties(sppwav_cli_utf8_export PROPERTIES FIXTURES_REQUIRED sppwav_cli_utf8_files
                         PASS_REGULAR_EXPRESSION "Voice\\.spp: 3 clips -> .*Voice_sppwav\n.*done: 3 exported, 0 failed")

    # Load local_tests.cmake from each immediate subdirectory to register tests that use locally supplied files.
    xsflib_include_local_tests()
endif()
