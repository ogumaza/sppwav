# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)
# sppwav --version reports this version. The file properties of the Windows program and the Info.plist of the macOS app
# show it too.
project(sppwav VERSION 0.4.0 LANGUAGES CXX)

# xsflib contains the common code (bytes, files, WAV files, the tests' checks) and the CMake helpers. Its
# XsflibProject.cmake sets the C++ standard, a release build by default, the static C runtime and the compiler options
# that keep the output the same on every platform.
if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/externals/xsflib/CMakeLists.txt")
    message(FATAL_ERROR "externals/xsflib is missing. Run: git submodule update --init --recursive")
endif()
include(externals/xsflib/cmake/XsflibProject.cmake)
xsflib_project(WARNINGS_ON_EVERY_TARGET LIBRARIES xsflib)

# The codec: the encoder and the decoder of ITU-T G.722.1 Annex C in the mode and the arithmetic of the two games.
xsflib_add_project_library(sppwav g7221 src/g7221/decoder.cpp src/g7221/encoder.cpp src/g7221/mode.cpp
                           src/g7221/steps.cpp src/g7221/tables.cpp src/g7221/transform.cpp)
target_link_libraries(sppwav_g7221 PUBLIC xsflib::common)

# The voice pack: its index, its settings, its lip-sync file, and the decode and the encode of a clip.
xsflib_add_project_library(sppwav spp src/spp/lip_sync.cpp src/spp/pack.cpp)
target_link_libraries(sppwav_spp PUBLIC sppwav::g7221 xsflib::common)

# The scripts of New Love Plus+: their files, the lines that play clips, the list of the clips with their lines, and the
# texts that an edited list sets.
xsflib_add_project_library(sppwav script src/script/clip_list.cpp src/script/file.cpp src/script/lines.cpp)
target_link_libraries(sppwav_script PUBLIC xsflib::common PRIVATE sppwav::spp)

# The export of a pack to WAV files and the import of WAV files back (src/tool.h). The program and its tests link it.
add_library(sppwav_tool STATIC src/tool.cpp)
target_include_directories(sppwav_tool PUBLIC src)
target_link_libraries(sppwav_tool PUBLIC sppwav::spp sppwav::script xsflib::common)
xsflib_set_flags(sppwav_tool)

add_executable(sppwav src/main.cpp)
target_link_libraries(sppwav PRIVATE sppwav_tool xsflib::console)
xsflib_set_flags(sppwav)
xsflib_add_version(sppwav VERSION ${PROJECT_VERSION} DEFINE SPPWAV_VERSION DESCRIPTION "DS and 3DS voice pack converter"
                   PRODUCT sppwav COPYRIGHT "Copyright (c) 2026 the sppwav authors. MIT licence.")

# Windows: UTF-8 as the code page. A pack or a folder whose name the system's code page can't represent then opens.
xsflib_add_utf8_manifest(sppwav)

# Finder cannot drop files onto a command-line executable. Package it in a macOS droplet app, with the version in its
# Info.plist. A pack dropped on the app exports, and a folder imports.
xsflib_add_droplet_tool(sppwav APP_NAME Sppwav VERSION ${PROJECT_VERSION} ITEMS clips
                        DESCRIPTION "Drop DS and 3DS voice packs (.spp) here to export their clips to WAV files, or folders of WAV files to import them back. Output goes in a folder beside each one."
                        PROMPT "Choose DS or 3DS voice packs (.spp) to export:")

include(CTest)
if (BUILD_TESTING)
    xsflib_add_project_test(sppwav g7221 sppwav::g7221)
    xsflib_add_project_test(sppwav encoder sppwav::g7221)
    xsflib_add_project_test(sppwav script sppwav::script)
    xsflib_add_project_test(sppwav script_file sppwav::script)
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

    # The program on two small packs that sppwav_tool_test writes, one of each form: the export, the import of the
    # unchanged export, and the comparison of the imported files with those written. A run that exports the pack
    # and imports its folder at once is refused, and so are --output with two inputs, a --jobs that isn't a count of
    # threads and an option that sppwav doesn't have. An import with every option in its long form follows. Then the
    # messages for a WAV file at 32,000 Hz, the rate of the files that sppwav 0.1.0 exported, and for a pack whose
    # every clip fails. The last test exports a copy of the pack from a folder whose name has a character that the
    # Western code page of Windows (1252) can't represent: the program reads its arguments as UTF-8.
    set(cli ${CMAKE_CURRENT_BINARY_DIR}/cli)
    add_test(NAME sppwav_cli_files COMMAND sppwav_tool_test --write ${cli})
    set_tests_properties(sppwav_cli_files PROPERTIES FIXTURES_SETUP sppwav_cli_files)

    # Adds the tests of the round trip of <pack>.spp: sppwav_<name>_export, sppwav_<name>_import, and
    # sppwav_<name>_compare_<file> for each of the pack's files.
    function(sppwav_add_round_trip_tests name pack)
        add_test(NAME sppwav_${name}_export COMMAND sppwav ${cli}/${pack}.spp)
        set_tests_properties(sppwav_${name}_export PROPERTIES FIXTURES_REQUIRED sppwav_cli_files
                             FIXTURES_SETUP sppwav_${name}_export
                             PASS_REGULAR_EXPRESSION "${pack}\\.spp: 3 clips -> .*${pack}_sppwav\n.*done: 3 exported, 0 failed")
        add_test(NAME sppwav_${name}_import COMMAND sppwav ${cli}/${pack}_sppwav)
        set_tests_properties(sppwav_${name}_import PROPERTIES FIXTURES_REQUIRED sppwav_${name}_export
                             FIXTURES_SETUP sppwav_${name}_import
                             PASS_REGULAR_EXPRESSION "${pack}_sppwav: 3 clips -> .*${pack}_sppwav_pack\n.*done: 0 encoded, 3 kept, 0 failed")
        foreach (file IN LISTS ARGN)
            add_test(NAME sppwav_${name}_compare_${file}
                     COMMAND ${CMAKE_COMMAND} -E compare_files ${cli}/${file} ${cli}/${pack}_sppwav_pack/${file})
            set_tests_properties(sppwav_${name}_compare_${file} PROPERTIES FIXTURES_REQUIRED sppwav_${name}_import)
        endforeach()
    endfunction()

    sppwav_add_round_trip_tests(cli Voice Voice.spp voice.bin Voice.dpb Voice.lip)
    sppwav_add_round_trip_tests(cli_ds DsVoice DsVoice.spp dsvoice.vtb)
    sppwav_add_refused_test(export_over_input "Voice\\.spp exports into Voice_sppwav, another input"
                            ${cli}/Voice.spp ${cli}/Voice_sppwav)
    set_tests_properties(sppwav_cli_export_over_input sppwav_cli_export_over_input_status
                         PROPERTIES FIXTURES_REQUIRED sppwav_cli_export)

    # The import with --pack, --lip and --output.
    add_test(NAME sppwav_cli_import_options
             COMMAND sppwav --pack ${cli}/Voice.spp --lip ${cli}/Voice.lip --output ${cli}/out_options
                     ${cli}/Voice_sppwav)
    set_tests_properties(sppwav_cli_import_options PROPERTIES FIXTURES_REQUIRED sppwav_cli_export
                         PASS_REGULAR_EXPRESSION "3 clips -> .*out_options\n.*done: 0 encoded, 3 kept, 0 failed")
    sppwav_add_refused_test(jobs "--jobs takes a number of threads from 1 to 1024, not '0'"
                            --jobs 0 ${cli}/Voice.spp)
    sppwav_add_refused_test(jobs_missing "--jobs takes a number of threads from 1 to 1024, not ''"
                            ${cli}/Voice.spp --jobs)
    sppwav_add_refused_test(unknown_option "unknown option --no-such-option" --no-such-option ${cli}/Voice.spp)
    sppwav_add_refused_test(output_two_inputs "--output names one output folder"
                            -o ${cli}/out ${cli}/Voice.spp ${cli}/Voice_sppwav)

    # The export with --scripts, and with scripts of which one can't be read.
    add_test(NAME sppwav_cli_scripts
             COMMAND sppwav --scripts ${cli}/scripts --output ${cli}/out_scripts ${cli}/Voice.spp)
    set(listed "clips\\.tsv: 2 of 3 clips have a line in 2 scripts\r?\ndone: 3 exported, 0 failed")
    set_tests_properties(sppwav_cli_scripts PROPERTIES PASS_REGULAR_EXPRESSION "${listed}")
    set(bad_script "bad\\.dbin2: not a script of New Love Plus\\+: DBN2 is missing")
    sppwav_add_refused_test(broken_scripts "${bad_script}\r?\nerror: Voice\\.spp: clips\\.tsv not written"
                            --scripts ${cli}/broken_scripts --output ${cli}/out_broken_scripts ${cli}/Voice.spp)

    # The import of a list's text: an edited list writes the one script with a changed line. The script must be the one
    # that sppwav_tool_test expects. An unchanged list writes nothing, and --output names the folder. A list without
    # --scripts, an output folder in the folder of the scripts, a first row that isn't the names of the columns and a row
    # of five columns are refused. The import of a folder that contains clips.tsv says that the list isn't imported.
    set(lists ${cli}/lists)
    add_test(NAME sppwav_cli_list COMMAND sppwav --scripts ${cli}/scripts ${lists}/edited.tsv)
    set_tests_properties(sppwav_cli_list PROPERTIES FIXTURES_SETUP sppwav_cli_list PASS_REGULAR_EXPRESSION
                         "edited\\.tsv: 1 line in 1 script -> .*edited_scripts\n.*done: 1 line changed, 0 failed")
    add_test(NAME sppwav_cli_list_compare
             COMMAND ${CMAKE_COMMAND} -E compare_files ${lists}/expected/a/one.dbin2 ${lists}/edited_scripts/a/one.dbin2)
    set_tests_properties(sppwav_cli_list_compare PROPERTIES FIXTURES_REQUIRED sppwav_cli_list)
    add_test(NAME sppwav_cli_list_unchanged COMMAND sppwav --scripts ${cli}/scripts ${lists}/unchanged.tsv)
    set_tests_properties(sppwav_cli_list_unchanged PROPERTIES PASS_REGULAR_EXPRESSION
                         "unchanged\\.tsv: no line differs from the scripts\\. Nothing written\\.")
    add_test(NAME sppwav_cli_list_output
             COMMAND sppwav --scripts ${cli}/scripts --output ${cli}/out_list ${lists}/edited.tsv)
    set_tests_properties(sppwav_cli_list_output PROPERTIES PASS_REGULAR_EXPRESSION
                         "1 line in 1 script -> .*out_list\n")
    # An import into a copy of the scripts notes the scripts that it doesn't write.
    add_test(NAME sppwav_cli_list_other_scripts
             COMMAND sppwav --scripts ${cli}/scripts --output ${lists}/layered ${lists}/edited.tsv)
    set_tests_properties(sppwav_cli_list_other_scripts PROPERTIES PASS_REGULAR_EXPRESSION
                         "note: .*layered also has 1 script that this import doesn't write, such as TWO\\.DBIN2\\. They stay as they are, with any edits of an earlier import\\.\n.*1 line in 1 script -> .*layered\n")
    sppwav_add_refused_test(list_no_scripts
                            "error: edited\\.tsv: a list imports its text into the scripts of New Love Plus\\+\\. Name"
                            ${lists}/edited.tsv)
    sppwav_add_refused_test(list_output_in_scripts "out_list is in the folder of the scripts\\."
                            --scripts ${cli}/scripts --output ${cli}/scripts/out_list ${lists}/edited.tsv)
    sppwav_add_refused_test(list_bad_header "error: bad_header\\.tsv: the first row isn't the names of the columns"
                            --scripts ${cli}/scripts ${lists}/bad_header.tsv)
    sppwav_add_refused_test(list_bad_row
                            "error: bad_row\\.tsv: row 2: it has 5 columns, not 4\r?\ndone: 0 lines changed, 1 failed"
                            --scripts ${cli}/scripts ${lists}/bad_row.tsv)
    add_test(NAME sppwav_cli_folder_list_note
             COMMAND sppwav --pack ${cli}/Voice.spp --output ${cli}/out_scripts_pack ${cli}/out_scripts)
    set_tests_properties(sppwav_cli_folder_list_note PROPERTIES FIXTURES_REQUIRED sppwav_cli_scripts
                         PASS_REGULAR_EXPRESSION
                         "note: clips\\.tsv isn't imported with the folder\\. To import its text, give clips\\.tsv itself, with --scripts\\.\n")

    # A 16-bit mono WAV file at 32,000 Hz gets the advice for a file of sppwav 0.1.0 in an import into a 3DS pack. The
    # advice is left out for a file with another fault, and for a DS pack: 0.1.0 read no DS pack. The folder also has
    # a file whose name starts with a dot. That file gets no note. An import that fails names no output folder.
    set(reads_only "sppwav reads only 16-bit mono WAV files at 32728 Hz\\.")
    set(advice "If sppwav 0\\.1\\.0 exported the file, set its sample rate to 32728 Hz without resampling, or export")
    string(APPEND advice " the pack again\\. An export writes over the WAV files in its folder\\. Resample a new")
    string(APPEND advice " recording to 32728 Hz\\.")
    sppwav_add_refused_test(old_rate "1\\.wav: the file is 32000 Hz\\. ${reads_only} ${advice}"
                            --pack ${cli}/Voice.spp ${cli}/old_rate)
    sppwav_add_refused_test(old_rate_ds "1\\.wav: the file is 32000 Hz\\. ${reads_only}"
                            --pack ${cli}/DsVoice.spp ${cli}/old_rate)
    sppwav_add_refused_test(old_rate_stereo "1\\.wav: the file is 2 channels and 32000 Hz\\. ${reads_only}"
                            --pack ${cli}/Voice.spp ${cli}/old_rate_stereo)
    set_tests_properties(sppwav_cli_old_rate PROPERTIES FAIL_REGULAR_EXPRESSION "note: skipped;clips ->")
    set_tests_properties(sppwav_cli_old_rate_ds sppwav_cli_old_rate_stereo
                         PROPERTIES FAIL_REGULAR_EXPRESSION "sppwav 0\\.1\\.0 exported")

    # The first 20 errors of an input are printed, and the rest are counted. Each of the 24 clips of Broken.spp fails,
    # and each of the 20 of Broken20.spp. On one thread, the clips fail in their order.
    sppwav_add_refused_test(many_errors "clip 19: [^\n]*\nerror: Broken\\.spp: errors not shown: 4\r?\n"
                            --jobs 1 ${cli}/Broken.spp)
    add_test(NAME sppwav_cli_many_errors_count COMMAND sppwav ${cli}/Broken.spp)
    add_test(NAME sppwav_cli_twenty_errors COMMAND sppwav ${cli}/Broken20.spp)
    set_tests_properties(sppwav_cli_many_errors PROPERTIES FAIL_REGULAR_EXPRESSION "clip 20:")
    set_tests_properties(sppwav_cli_many_errors_count
                         PROPERTIES PASS_REGULAR_EXPRESSION "done: 0 exported, 24 failed")
    set_tests_properties(sppwav_cli_twenty_errors PROPERTIES PASS_REGULAR_EXPRESSION "done: 0 exported, 20 failed"
                         FAIL_REGULAR_EXPRESSION "errors not shown")

    # The report of each input after the first follows a blank line. The macOS app splits the reports there. An input
    # that fails doesn't stop the others.
    sppwav_add_refused_test(
        blank_lines
        "failed, [^\n]*\n\r?\nerror: missing\\.spp: no such file or folder\r?\n\r?\nBroken20\\.spp: 20 clips"
        ${cli}/Broken.spp ${cli}/missing.spp ${cli}/Broken20.spp)
    set_tests_properties(sppwav_cli_old_rate sppwav_cli_old_rate_status sppwav_cli_old_rate_ds
                         sppwav_cli_old_rate_ds_status sppwav_cli_old_rate_stereo sppwav_cli_old_rate_stereo_status
                         sppwav_cli_many_errors sppwav_cli_many_errors_status sppwav_cli_many_errors_count
                         sppwav_cli_twenty_errors sppwav_cli_blank_lines sppwav_cli_blank_lines_status
                         sppwav_cli_scripts sppwav_cli_broken_scripts sppwav_cli_broken_scripts_status
                         sppwav_cli_list sppwav_cli_list_unchanged sppwav_cli_list_output sppwav_cli_list_other_scripts
                         sppwav_cli_list_no_scripts
                         sppwav_cli_list_no_scripts_status sppwav_cli_list_output_in_scripts
                         sppwav_cli_list_output_in_scripts_status sppwav_cli_list_bad_header
                         sppwav_cli_list_bad_header_status sppwav_cli_list_bad_row sppwav_cli_list_bad_row_status
                         PROPERTIES FIXTURES_REQUIRED sppwav_cli_files)
    set_tests_properties(sppwav_cli_scripts PROPERTIES FIXTURES_SETUP sppwav_cli_scripts)

    set(cli_utf8 "${CMAKE_CURRENT_BINARY_DIR}/cli 声")
    add_test(NAME sppwav_cli_utf8_files COMMAND ${CMAKE_COMMAND} -E copy_directory ${cli} ${cli_utf8})
    add_test(NAME sppwav_cli_utf8_export COMMAND sppwav ${cli_utf8}/Voice.spp)
    set_tests_properties(sppwav_cli_utf8_files PROPERTIES
                         FIXTURES_REQUIRED "sppwav_cli_import;sppwav_cli_ds_import"
                         FIXTURES_SETUP sppwav_cli_utf8_files)
    set_tests_properties(sppwav_cli_utf8_export PROPERTIES FIXTURES_REQUIRED sppwav_cli_utf8_files
                         PASS_REGULAR_EXPRESSION "Voice\\.spp: 3 clips -> .*Voice_sppwav\n.*done: 3 exported, 0 failed")

    # An input that fails sets the exit status, whatever the inputs after it do: a file that isn't there, and a pack
    # whose clips fail, each before a pack that exports.
    add_test(NAME sppwav_cli_missing_first_status COMMAND sppwav ${cli}/missing.spp ${cli_utf8}/DsVoice.spp)
    add_test(NAME sppwav_cli_failed_first_status COMMAND sppwav ${cli}/Broken.spp ${cli_utf8}/DsVoice.spp)
    set_tests_properties(sppwav_cli_missing_first_status sppwav_cli_failed_first_status
                         PROPERTIES WILL_FAIL TRUE FIXTURES_REQUIRED sppwav_cli_utf8_files
                         RESOURCE_LOCK sppwav_cli_utf8_ds_export)

    # Load local_tests.cmake from each immediate subdirectory to register tests that use locally supplied files.
    xsflib_include_local_tests()
endif()
