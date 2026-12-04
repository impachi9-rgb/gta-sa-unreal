# Checks sa_feature_order (cmake/Features.cmake): dependencies first, then alphabetical, modules
# without the marker left out, and the same order whatever modules are added around them.
#   cmake -DSA_SOURCE_DIR=<repo> -DSA_WORK_DIR=<scratch> -P tests/cmake/feature_order_check.cmake
include("${SA_SOURCE_DIR}/cmake/Features.cmake")

function(write_module directory name marker)
    file(WRITE "${directory}/${name}.cmake" "${marker}\n# ${name}\n")
endfunction()

function(expect_order directory explicit expected)
    sa_feature_order(order "${directory}" "${explicit}")
    if(NOT order STREQUAL expected)
        message(FATAL_ERROR "order in ${directory}: '${order}', expected '${expected}'")
    endif()
endfunction()

set(work "${SA_WORK_DIR}")
file(REMOVE_RECURSE "${work}")

# Dependencies before dependants, the rest alphabetical; unmarked modules ignored.
set(a "${work}/a")
file(MAKE_DIRECTORY "${a}")
write_module("${a}" Zebra "# sa-feature")
write_module("${a}" Apple "# sa-feature after Zebra Money")
write_module("${a}" Mango "# sa-feature")
write_module("${a}" Banana "# sa-feature after Apple")
write_module("${a}" Plain "# an older module included by hand")
write_module("${a}" Wrong "# sa-feature: not the marker")
expect_order("${a}" "Money;Oracles" "Mango;Zebra;Apple;Banana")

# Adding an unrelated module does not move the others relative to each other.
write_module("${a}" Aardvark "# sa-feature")
expect_order("${a}" "Money;Oracles" "Aardvark;Mango;Zebra;Apple;Banana")

# The registered modules of the source tree order without error; they may name the modules
# CMakeLists.txt includes by hand before cmake/Features.cmake.
file(STRINGS "${SA_SOURCE_DIR}/CMakeLists.txt" included REGEX "^include\\(cmake/[A-Za-z0-9_]+\\.cmake\\)")
list(TRANSFORM included REPLACE "^include\\(cmake/([A-Za-z0-9_]+)\\.cmake\\).*" "\\1")
sa_feature_order(order "${SA_SOURCE_DIR}/cmake" "${included}")
message(STATUS "source tree: ${order}")

# A cycle and an unknown dependency stop the configure.
foreach(case cycle unknown)
    set(dir "${work}/${case}")
    file(MAKE_DIRECTORY "${dir}")
    if(case STREQUAL "cycle")
        write_module("${dir}" One "# sa-feature after Two")
        write_module("${dir}" Two "# sa-feature after One")
    else()
        write_module("${dir}" One "# sa-feature after Missing")
    endif()
    file(WRITE "${dir}/run.cmake"
        "include(\"${SA_SOURCE_DIR}/cmake/Features.cmake\")\nsa_feature_order(order \"${dir}\" \"\")\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -P "${dir}/run.cmake" RESULT_VARIABLE result
        OUTPUT_QUIET ERROR_VARIABLE error)
    if(result EQUAL 0)
        message(FATAL_ERROR "the ${case} case configured without an error")
    endif()
    if(case STREQUAL "cycle")
        set(expected_error "depend on each other in a cycle")
    else()
        set(expected_error "names neither a registered")
    endif()
    if(NOT error MATCHES "${expected_error}")
        message(FATAL_ERROR "the ${case} case failed for the wrong reason: ${error}")
    endif()
endforeach()

file(REMOVE_RECURSE "${work}")
message(STATUS "feature order: ok")
