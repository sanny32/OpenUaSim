# Application version.
#
# PROJECT_PRERELEASE is an explicit suffix such as rc1. A build whose current
# branch is main also gets +<short commit>, unless HEAD is an exact tag.
# Tag checkouts keep the project version and the explicit suffix only.

function(ouasim_version_with_commit source_dir version output_variable)
    set(display "${version}")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --abbrev-ref HEAD
            RESULT_VARIABLE branch_result OUTPUT_VARIABLE branch
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" describe --exact-match --tags HEAD
            RESULT_VARIABLE tag_result OUTPUT_QUIET ERROR_QUIET)
        if(branch_result EQUAL 0 AND branch STREQUAL "main" AND NOT tag_result EQUAL 0)
            execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --short HEAD
                RESULT_VARIABLE commit_result OUTPUT_VARIABLE commit
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
            string(LENGTH "${commit}" commit_length)
            if(commit_result EQUAL 0 AND commit_length GREATER_EQUAL 7 AND commit MATCHES "^[0-9A-Fa-f]+$")
                set(display "${version}+${commit}")
            endif()
        endif()
    endif()
    set(${output_variable} "${display}" PARENT_SCOPE)
endfunction()

function(ouasim_apply_project_version version prerelease source_dir output_variable)
    set(display "${version}")
    if(NOT prerelease STREQUAL "")
        set(display "${display}-${prerelease}")
    endif()
    ouasim_version_with_commit("${source_dir}" "${display}" display)
    set(${output_variable} "${display}" PARENT_SCOPE)
endfunction()

function(ouasim_watch_git_head source_dir)
    if(CMAKE_SCRIPT_MODE_FILE)
        return()
    endif()
    find_package(Git QUIET)
    if(NOT GIT_FOUND)
        return()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --git-path HEAD
        WORKING_DIRECTORY "${source_dir}"
        RESULT_VARIABLE result OUTPUT_VARIABLE head_path
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT result EQUAL 0 OR head_path STREQUAL "")
        return()
    endif()
    cmake_path(ABSOLUTE_PATH head_path BASE_DIRECTORY "${source_dir}")
    if(NOT EXISTS "${head_path}")
        return()
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${head_path}")
    file(READ "${head_path}" head_contents)
    string(STRIP "${head_contents}" head_contents)
    if(NOT head_contents MATCHES "^ref: (.+)$")
        return()
    endif()
    foreach(git_path IN ITEMS "${CMAKE_MATCH_1}" packed-refs)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --git-path "${git_path}"
            WORKING_DIRECTORY "${source_dir}"
            RESULT_VARIABLE result OUTPUT_VARIABLE ref_path
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT result EQUAL 0 OR ref_path STREQUAL "")
            continue()
        endif()
        cmake_path(ABSOLUTE_PATH ref_path BASE_DIRECTORY "${source_dir}")
        if(EXISTS "${ref_path}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ref_path}")
        endif()
    endforeach()
endfunction()

string(TIMESTAMP CURRENT_YEAR "%Y")

if(DEFINED PROJECT_VERSION AND NOT CMAKE_SCRIPT_MODE_FILE)
    set(PROJECT_PRERELEASE "" CACHE STRING "pre-release suffix, e.g. beta1, rc1")
    ouasim_apply_project_version("${PROJECT_VERSION}" "${PROJECT_PRERELEASE}"
        "${PROJECT_SOURCE_DIR}" PROJECT_VERSION)
    ouasim_watch_git_head("${PROJECT_SOURCE_DIR}")
endif()
