cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED OUASIM_SOURCE_ROOT OR NOT DEFINED FIXTURE_ROOT)
    message(FATAL_ERROR "OUASIM_SOURCE_ROOT and FIXTURE_ROOT are required")
endif()

include("${OUASIM_SOURCE_ROOT}/src/cmake/project_version.cmake")
find_package(Git REQUIRED)

set(repo "${FIXTURE_ROOT}/version-repo")
file(MAKE_DIRECTORY "${repo}")

macro(run_git)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${repo}" ${ARGN}
        RESULT_VARIABLE git_result
        OUTPUT_VARIABLE git_output
        ERROR_VARIABLE git_error
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT git_result EQUAL 0)
        message(FATAL_ERROR "git ${ARGN} failed (${git_result}): ${git_error}\n${git_output}")
    endif()
endmacro()

macro(expect_version source_dir prerelease expected)
    ouasim_apply_project_version("1.0.1" "${prerelease}" "${source_dir}" actual_version)
    if(NOT actual_version STREQUAL "${expected}")
        message(FATAL_ERROR
            "Expected '${expected}' from '${source_dir}' prerelease '${prerelease}', got '${actual_version}'")
    endif()
endmacro()

run_git(init)
run_git(config user.email "ouasim-test@example.com")
run_git(config user.name "OpenUaSim Test")
file(WRITE "${repo}/README" "test\n")
run_git(add README)
run_git(-c commit.gpgsign=false commit -m init)
run_git(branch -M main)
run_git(rev-parse --short HEAD)
set(main_commit "${git_output}")

expect_version("${repo}" "" "1.0.1+${main_commit}")

run_git(-c tag.gpgSign=false tag v1.0.1)
expect_version("${repo}" "" "1.0.1")
expect_version("${repo}" "rc1" "1.0.1-rc1")

run_git(-c commit.gpgsign=false commit --allow-empty -m next)
run_git(rev-parse --short HEAD)
set(next_commit "${git_output}")
expect_version("${repo}" "" "1.0.1+${next_commit}")
expect_version("${repo}" "rc1" "1.0.1-rc1+${next_commit}")

run_git(checkout -b feature)
expect_version("${repo}" "" "1.0.1")
expect_version("${repo}" "beta1" "1.0.1-beta1")

run_git(checkout --detach v1.0.1)
expect_version("${repo}" "" "1.0.1")
expect_version("${repo}" "rc1" "1.0.1-rc1")

set(archive "${FIXTURE_ROOT}/not-a-repo")
file(MAKE_DIRECTORY "${archive}")
expect_version("${archive}" "" "1.0.1")
expect_version("${archive}" "rc1" "1.0.1-rc1")

run_git(checkout main)
expect_version("${repo}" "" "1.0.1+${next_commit}")

set(CMAKE_DISABLE_FIND_PACKAGE_Git TRUE)
unset(GIT_FOUND)
expect_version("${repo}" "" "1.0.1")
