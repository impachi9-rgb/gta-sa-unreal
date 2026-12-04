# Feature modules that register themselves, so parallel pull requests do not all add a line to
# the same place of CMakeLists.txt (ADR 0212, docs/notes/quick-path-tooling.ru.md).
#
# A module cmake/<Feature>.cmake registers itself with a marker line among its first comments:
#
#   # sa-feature
#   # sa-feature after Weapons Police
#
# "after" names the modules whose targets, options or variables this one uses: other registered
# modules, or modules CMakeLists.txt includes before this file. Nothing else is read: a module
# without the marker is not included from here (the older modules keep their explicit include()
# lines in CMakeLists.txt). The order is the order the dependencies require, and among modules
# free to go next, the alphabetical order of their names, so it is the same on every machine and
# does not change when an unrelated module is added. An unknown dependency, a cycle, or a module
# that is both registered and included by hand stops the configure.
#
# tools/new_oracle.py writes the marker into the modules it generates.

set(SA_FEATURE_MARKER "^# sa-feature( after( [A-Za-z0-9_]+)+)?[ \t]*$")

# The registered modules of <directory> in include order, as names (file stems), into <out_var>.
# <explicit> lists modules included before this file; they may be named in "after".
# Script-mode callers may not have set a project policy version. Capture IN_LIST support
# in the function definition without changing the caller's policies (CMake 3.x as well as 4.x).
cmake_policy(PUSH)
cmake_policy(SET CMP0057 NEW)
function(sa_feature_order out_var directory explicit)
    file(GLOB candidates LIST_DIRECTORIES false "${directory}/*.cmake")
    list(SORT candidates)
    set(names)
    foreach(path IN LISTS candidates)
        file(STRINGS "${path}" marker LIMIT_COUNT 1 REGEX "${SA_FEATURE_MARKER}")
        if(NOT marker)
            continue()
        endif()
        get_filename_component(name "${path}" NAME_WE)
        list(APPEND names "${name}")
        string(REGEX REPLACE "^# sa-feature( after)?" "" after "${marker}")
        string(STRIP "${after}" after)
        string(REPLACE " " ";" after "${after}")
        set("deps_${name}" "${after}")
    endforeach()
    foreach(name IN LISTS names)
        set(pending)
        foreach(dep IN LISTS "deps_${name}")
            if(dep IN_LIST names)
                list(APPEND pending "${dep}")
            elseif(NOT dep IN_LIST explicit)
                message(FATAL_ERROR "cmake/${name}.cmake: 'after ${dep}' names neither a registered "
                    "module nor one CMakeLists.txt includes before cmake/Features.cmake")
            endif()
        endforeach()
        set("pending_${name}" "${pending}")
    endforeach()
    set(order)
    set(left "${names}")
    while(left)
        set(next "")
        foreach(name IN LISTS left)   # alphabetical: the first one whose dependencies are placed
            if(NOT "${pending_${name}}" STREQUAL "")
                continue()
            endif()
            set(next "${name}")
            break()
        endforeach()
        if(next STREQUAL "")
            message(FATAL_ERROR "cmake feature modules depend on each other in a cycle: ${left}")
        endif()
        list(APPEND order "${next}")
        list(REMOVE_ITEM left "${next}")
        foreach(name IN LISTS left)
            if(DEFINED "pending_${name}")
                list(REMOVE_ITEM "pending_${name}" "${next}")
            endif()
        endforeach()
    endwhile()
    set(${out_var} "${order}" PARENT_SCOPE)
endfunction()
cmake_policy(POP)

# Script mode (tests/cmake/feature_order_check.cmake) only needs the function above.
if(CMAKE_SCRIPT_MODE_FILE)
    return()
endif()

# The modules CMakeLists.txt includes by hand before this file.
file(READ "${PROJECT_SOURCE_DIR}/CMakeLists.txt" _sa_lists)
string(FIND "${_sa_lists}" "include(cmake/Features.cmake)" _sa_here)
string(SUBSTRING "${_sa_lists}" 0 ${_sa_here} _sa_before)
string(REGEX MATCHALL "include\\(cmake/[A-Za-z0-9_]+\\.cmake\\)" _sa_explicit "${_sa_before}")
list(TRANSFORM _sa_explicit REPLACE "include\\(cmake/([A-Za-z0-9_]+)\\.cmake\\)" "\\1")
string(REGEX MATCHALL "include\\(cmake/[A-Za-z0-9_]+\\.cmake\\)" _sa_all_includes "${_sa_lists}")
list(TRANSFORM _sa_all_includes REPLACE "include\\(cmake/([A-Za-z0-9_]+)\\.cmake\\)" "\\1")

# Rerun the configure when a module is added or removed.
file(GLOB _sa_modules CONFIGURE_DEPENDS LIST_DIRECTORIES false "${PROJECT_SOURCE_DIR}/cmake/*.cmake")
sa_feature_order(SA_FEATURE_MODULES "${PROJECT_SOURCE_DIR}/cmake" "${_sa_explicit}")
foreach(_sa_module IN LISTS SA_FEATURE_MODULES)
    if(_sa_module IN_LIST _sa_all_includes)
        message(FATAL_ERROR "cmake/${_sa_module}.cmake is registered (# sa-feature) and also included "
            "from CMakeLists.txt: keep one")
    endif()
    include("${PROJECT_SOURCE_DIR}/cmake/${_sa_module}.cmake")
endforeach()
list(LENGTH SA_FEATURE_MODULES _sa_count)
message(STATUS "Registered feature modules: ${_sa_count}")

add_test(NAME cmake_feature_order COMMAND "${CMAKE_COMMAND}"
    -DSA_SOURCE_DIR=${PROJECT_SOURCE_DIR} -DSA_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/feature_order_check
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/feature_order_check.cmake")
if(Python3_FOUND)
    add_test(NAME quick_path_tools_behavior COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/quick_path_tools_behavior.py")
endif()
unset(_sa_lists)
unset(_sa_here)
unset(_sa_before)
unset(_sa_explicit)
unset(_sa_all_includes)
unset(_sa_modules)
unset(_sa_count)
