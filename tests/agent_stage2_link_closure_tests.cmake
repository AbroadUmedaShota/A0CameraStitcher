# Runs the program of agent_stage2_link_closure and reads the map of its link (-DEXE=<exe> -DMAP=<map file>).
# The program is linked without a0_m2_content_registration, a0_m2_seam_gate and a0_m2_capture_registration (the estimator and the capture's decision) and without
# a0_m2_fixed_composite_condition_writer (the camera program reads conditions and writes none); the map must hold no object of those libraries and no
# name of a writer. The objects that must be in it are the control: they show that the map was read and that the libraries the closure is made of
# were linked. The check must also fail on copies of the map with such an object or name added.
if(NOT EXISTS "${EXE}")
    message(FATAL_ERROR "the program is missing: ${EXE}")
endif()
if(NOT EXISTS "${MAP}")
    message(FATAL_ERROR "the map of the link is missing: ${MAP}")
endif()
execute_process(COMMAND "${EXE}" RESULT_VARIABLE a0_run_result OUTPUT_QUIET ERROR_QUIET)
if(NOT a0_run_result EQUAL 0)
    message(FATAL_ERROR "the program returned ${a0_run_result}")
endif()

# The violations of one map text.
function(a0_check_stage2_closure_map a0_map out_var)
    set(a0_violations "")
    foreach(a0_object registration_components confirmed_position_check fixed_composite_creation_v3 registration_pose)
        if(NOT a0_map MATCHES "[ :\\/]${a0_object}([.]cpp)?[.]obj")
            list(APPEND a0_violations "the map has no object ${a0_object}.obj: the closure is not what this test expects")
        endif()
    endforeach()
    foreach(a0_object content_registration capture_registration seam_gate seam_gate_decision)
        if(a0_map MATCHES "[ :\\/]${a0_object}([.]cpp)?[.]obj")
            list(APPEND a0_violations "the map has an object of ${a0_object}: the closure reaches the estimator or the capture's decision")
        endif()
    endforeach()
    if(a0_map MATCHES "[ :\\/]fixed_composite_condition_write[a-z0-9_]*([.]cpp)?[.]obj")
        list(APPEND a0_violations "the map has an object of the condition writers")
    endif()
    foreach(a0_name WriteFixedCompositeCondition CopyFixedCompositeProfile)
        if(a0_map MATCHES "${a0_name}")
            list(APPEND a0_violations "the map has the name of a writer: ${a0_name}")
        endif()
    endforeach()
    set(${out_var} "${a0_violations}" PARENT_SCOPE)
endfunction()

file(READ "${MAP}" a0_map)
a0_check_stage2_closure_map("${a0_map}" a0_failures)
if(a0_failures)
    string(REPLACE ";" "\n  " a0_shown "${a0_failures}")
    message(FATAL_ERROR "link closure:\n  ${a0_shown}")
endif()

# Blindness: copies of the map with one thing added must be reported.
foreach(a0_case
        "content_registration.obj|an object of content_registration"
        "capture_registration.obj|an object of capture_registration"
        "a0_m2_seam_gate:seam_gate.obj|an object of seam_gate"
        "a0_m2_fixed_composite_condition_writer:fixed_composite_condition_write_v3.obj|an object of the condition writers")
    string(REPLACE "|" ";" a0_parts "${a0_case}")
    list(GET a0_parts 0 a0_object)
    list(GET a0_parts 1 a0_expected)
    a0_check_stage2_closure_map("${a0_map}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   ${a0_object}\n" a0_copy_failures)
    if(NOT a0_copy_failures MATCHES "${a0_expected}")
        message(FATAL_ERROR "link closure: blind, a copy of the map with ${a0_object} added is not reported")
    endif()
endforeach()
foreach(a0_name WriteFixedCompositeConditionV3 CopyFixedCompositeProfile)
    a0_check_stage2_closure_map("${a0_map}\n 0001:00000000       ?${a0_name}@experimental@m2@a0@@YAXXZ 0000000140000000 f   other.obj\n" a0_copy_failures)
    if(NOT a0_copy_failures MATCHES "name of a writer")
        message(FATAL_ERROR "link closure: blind, a copy of the map with ${a0_name} added is not reported")
    endif()
endforeach()
message(STATUS "link closure: no object of content_registration, seam_gate, capture_registration or a condition writer and no name of a writer in the map")
