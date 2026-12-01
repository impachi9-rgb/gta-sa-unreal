# Executable oracles as build steps.
#
# A tools/prepare_<feature>_oracle.py script runs gta_sa.exe's own functions in Unicorn and
# writes a fixture that a comparison test replays. The fixture is produced by the build, not by
# the configure step: `cmake --build` reruns a script only when one of its inputs changed, and
# editing CMakeLists.txt reconfigures without running any oracle.
#
# sa_add_oracle(<name>
#     SCRIPT <tools/prepare_x_oracle.py>   the script, relative to the source directory
#     OUTPUT <fixture> [<more files>...]   what the script writes; the test reads the first one
#     [ARGS <arguments>...]                passed to the script as they are
#     [DEPENDS <files>...]                 the executable and the content files the script reads
#     [UPSTREAM]                           add --upstream ${SA_GTA_REVERSED_ROOT} when it is set
#     [FOR <targets>...])                  targets that must not run before the fixture exists
#
# The script runs in tools/. Its DEPENDS also get the script itself and every module of tools/
# that it imports, directly or through another module (read from its import lines when CMake
# configures). Content directories are not dependencies as a whole: name the files a script
# reads in DEPENDS, otherwise a content change needs the fixture removed (docs/bootstrap.md).
# Each oracle gets the target <name>_oracle_fixture; oracle_fixtures builds all of them.

if(NOT TARGET oracle_fixtures)
    add_custom_target(oracle_fixtures)
endif()

# The tools/ modules that <script> imports, transitively, as absolute paths.
function(_sa_oracle_python_modules script out_var)
    set(tools_dir "${PROJECT_SOURCE_DIR}/tools")
    set(pending "${script}")
    set(seen)
    while(pending)
        list(POP_FRONT pending current)
        if(current IN_LIST seen)
            continue()
        endif()
        list(APPEND seen "${current}")
        get_property(cached GLOBAL PROPERTY "SA_ORACLE_IMPORTS:${current}" SET)
        if(cached)
            get_property(modules GLOBAL PROPERTY "SA_ORACLE_IMPORTS:${current}")
        else()
            set(modules)
            file(STRINGS "${current}" import_lines REGEX "^[ \t]*(from|import)[ \t]+[A-Za-z_]")
            foreach(line IN LISTS import_lines)
                set(names)
                if(line MATCHES "^[ \t]*from[ \t]+([A-Za-z_][A-Za-z0-9_]*)")
                    set(names "${CMAKE_MATCH_1}")
                elseif(line MATCHES "^[ \t]*import[ \t]+([A-Za-z0-9_., \t]+)")
                    string(REGEX REPLACE "[ \t]+as[ \t]+[A-Za-z0-9_]+" "" names "${CMAKE_MATCH_1}")
                    string(REGEX REPLACE "[ \t]" "" names "${names}")
                    string(REPLACE "," ";" names "${names}")
                endif()
                foreach(name IN LISTS names)
                    string(REGEX REPLACE "\\..*$" "" name "${name}")
                    if(name AND EXISTS "${tools_dir}/${name}.py")
                        list(APPEND modules "${tools_dir}/${name}.py")
                    endif()
                endforeach()
            endforeach()
            list(REMOVE_DUPLICATES modules)
            set_property(GLOBAL PROPERTY "SA_ORACLE_IMPORTS:${current}" "${modules}")
        endif()
        list(APPEND pending ${modules})
    endwhile()
    list(REMOVE_ITEM seen "${script}")
    set(${out_var} "${seen}" PARENT_SCOPE)
endfunction()

function(sa_add_oracle name)
    cmake_parse_arguments(PARSE_ARGV 1 ORACLE "UPSTREAM" "SCRIPT" "OUTPUT;ARGS;DEPENDS;FOR")
    if(NOT ORACLE_SCRIPT OR NOT ORACLE_OUTPUT)
        message(FATAL_ERROR "sa_add_oracle(${name}) needs SCRIPT and OUTPUT")
    endif()
    if(NOT Python3_EXECUTABLE)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    endif()
    cmake_path(ABSOLUTE_PATH ORACLE_SCRIPT BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE script)
    _sa_oracle_python_modules("${script}" modules)
    set(arguments ${ORACLE_ARGS})
    if(ORACLE_UPSTREAM AND SA_GTA_REVERSED_ROOT)
        list(APPEND arguments --upstream "${SA_GTA_REVERSED_ROOT}")
    endif()
    set(directories)
    foreach(output IN LISTS ORACLE_OUTPUT)
        get_filename_component(directory "${output}" DIRECTORY)
        list(APPEND directories "${directory}")
    endforeach()
    list(REMOVE_DUPLICATES directories)
    list(GET ORACLE_OUTPUT 0 fixture)
    add_custom_command(OUTPUT ${ORACLE_OUTPUT}
        COMMAND "${CMAKE_COMMAND}" -E make_directory ${directories}
        COMMAND "${Python3_EXECUTABLE}" "${script}" ${arguments}
        DEPENDS "${script}" ${modules} ${ORACLE_DEPENDS}
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/tools"
        COMMENT "Oracle ${name}: ${fixture}"
        VERBATIM)
    add_custom_target(${name}_oracle_fixture DEPENDS ${ORACLE_OUTPUT})
    add_dependencies(oracle_fixtures ${name}_oracle_fixture)
    foreach(target IN LISTS ORACLE_FOR)
        add_dependencies(${target} ${name}_oracle_fixture)
    endforeach()
endfunction()
