# Sources are listed explicitly (no globbing).
le_add_extension(opto
    # The core: no Tcl dependency. include/opto/ is the public C++ API
    # (#include "opto/simplify.hpp").
    CORE_SOURCES
        src/cells.cpp
        src/equivalence.cpp
        src/extension.cpp
        src/meter.cpp
        src/module.cpp
        src/physical.cpp
        src/references.cpp
        src/simplify.cpp
        src/simplify_plan.cpp
    CORE_INCLUDE  include
    TESTS
        tests/unit/constraints_test.cpp
        tests/unit/equivalence_test.cpp
        tests/unit/physical_test.cpp
        tests/unit/random_test.cpp
        tests/unit/simplify_test.cpp
    # Tcl commands: SWIG declarations, and their C++ (linked into le_tcl only).
    TCL_SWIG      tcl/opto.i
    TCL_SOURCES   tcl/opto_tcl.cpp
)

get_target_property(opto_liberty_data liberty_core LIBERTY_TEST_DATA_DIR)
if(TARGET opto_tests)
    target_include_directories(opto_tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
    target_compile_definitions(opto_tests PRIVATE
        # The liberty extension's synthetic libraries and cells.v.
        LIBERTY_TEST_DATA_DIR="${opto_liberty_data}"
        # constraints_test.cpp compares its lists with every class of the schema.
        OPTO_EDIT_TYPES="${PROJECT_BINARY_DIR}/generated/api/edit_types.hpp")
endif()

# Warning-free under -Wall -Wextra. Layout Engine's headers are included as
# system headers, so their warnings don't drown ours.
get_target_property(opto_le_includes le::extension_sdk INTERFACE_INCLUDE_DIRECTORIES)
foreach(target opto_core opto_tests opto_tcl)
    if(TARGET ${target})
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
        if(opto_le_includes)
            target_include_directories(${target} SYSTEM PRIVATE ${opto_le_includes})
        endif()
    endif()
endforeach()
