# The setters of the still review writer's own hooks are not in the objects of the libraries a product program would link (the writer,
# its file tools and the folder reservation), and are in the test-only hook library. Read with dumpbin /SYMBOLS from the built static
# libraries: the camera agent does not link the writer yet, so there is no map of it to read; these libraries are what it will link.
# A setter counts as present when its symbol is defined in a section of the library (not UNDEF). Runs no program of the project.
# -DDUMPBIN=<dumpbin.exe> -DPRODUCT_LIBRARIES=<lib>|<lib>|... -DTEST_HOOK_LIBRARY=<lib>
foreach(a0_argument DUMPBIN PRODUCT_LIBRARIES TEST_HOOK_LIBRARY)
    if(NOT DEFINED ${a0_argument} OR "${${a0_argument}}" STREQUAL "")
        message(FATAL_ERROR "still review symbol check: ${a0_argument} is not given")
    endif()
endforeach()
if(NOT EXISTS "${DUMPBIN}")
    message(FATAL_ERROR "still review symbol check: dumpbin is not found (${DUMPBIN})")
endif()
set(a0_setters SetAfterReviewJpegTestHook SetBeforeReviewReturnTestHook SetReviewDeadlineExpiresAtCheckTestHook SetBeforeReviewJpegRasterTestHook)

# The number of setters defined in <library> goes to <out>.
function(a0_defined_setters library out)
    if(NOT EXISTS "${library}")
        message(FATAL_ERROR "still review symbol check: ${library} is not built")
    endif()
    execute_process(COMMAND "${DUMPBIN}" /NOLOGO /SYMBOLS "${library}"
        RESULT_VARIABLE a0_result OUTPUT_VARIABLE a0_output ERROR_VARIABLE a0_error)
    if(NOT a0_result EQUAL 0)
        message(FATAL_ERROR "still review symbol check: dumpbin failed on ${library} (${a0_result}): ${a0_error}")
    endif()
    string(REPLACE "\r\n" "\n" a0_output "${a0_output}")
    string(REPLACE ";" "@SC@" a0_output "${a0_output}")
    string(REPLACE "\n" ";" a0_lines "${a0_output}")
    set(a0_n 0)
    foreach(a0_line IN LISTS a0_lines)
        if(a0_line MATCHES "SECT[0-9A-F]+ .* External .*Set(AfterReviewJpeg|BeforeReviewReturn|ReviewDeadlineExpiresAtCheck|BeforeReviewJpegRaster)TestHook")
            math(EXPR a0_n "${a0_n} + 1")
        endif()
    endforeach()
    set(${out} ${a0_n} PARENT_SCOPE)
endfunction()

string(REPLACE "|" ";" a0_products "${PRODUCT_LIBRARIES}")
foreach(a0_library IN LISTS a0_products)
    a0_defined_setters("${a0_library}" a0_n)
    if(NOT a0_n EQUAL 0)
        message(FATAL_ERROR "still review symbol check: ${a0_n} hook setter symbol(s) defined in ${a0_library}")
    endif()
endforeach()
# Not blind: the same reading finds the four setters in the test-only library.
a0_defined_setters("${TEST_HOOK_LIBRARY}" a0_n)
list(LENGTH a0_setters a0_expected)
if(a0_n LESS a0_expected)
    message(FATAL_ERROR "still review symbol check: only ${a0_n} of ${a0_expected} setters found in ${TEST_HOOK_LIBRARY}; the reading is blind")
endif()
message(STATUS "still review symbol check: no setter in the product libraries, ${a0_n} in the test hook library")
