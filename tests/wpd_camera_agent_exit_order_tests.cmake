# Order check of the end of the production WPD Camera Agent. Reads the Agent's main source only and runs nothing.
#
# The lease of the camera control is held by wmain and is released by its destructor. It must not be released before the session is known
# to be closed: a starter or a Live worker that the ending gave up on may still hold a body. So when the serve function sees that the
# session was not confirmed closed (the serve result says so, or the pipe loop threw and a second Shutdown still says so), the process
# ends at once with its exit code, through a function that does not return and runs no destructor. This check fixes that in the source:
#   - the two exit codes (session not closed, serve failed) are never returned on those paths: the first is only the argument of the ending
#     function, the second is returned only after a guard that calls the ending function when the session is not closed;
#   - the guard of the serve result comes before every other return of the serve function;
#   - the ending function is [[noreturn]], calls TerminateProcess on the current process, and does not release or return;
#   - the lease is never reset or released by hand before the serve function.
# The check is not blind: it also runs on copies of the source with one change made on purpose, and each copy must be reported.
#
# -DAGENT_MAIN=<the Agent's main source>
if(NOT DEFINED AGENT_MAIN OR "${AGENT_MAIN}" STREQUAL "")
    message(FATAL_ERROR "wpd camera agent exit order check: AGENT_MAIN is not given")
endif()
if(NOT EXISTS "${AGENT_MAIN}")
    message(FATAL_ERROR "wpd camera agent exit order check: AGENT_MAIN does not exist (${AGENT_MAIN})")
endif()

function(a0_strip_comments text out)
    string(REPLACE "\r" "" text "${text}")
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" text "${text}")
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(a0_exit_order_violations text out)
    set(violations "")
    set(ws "[ \t\n]*")
    # The ending function.
    if(NOT "${text}" MATCHES "[[][[]noreturn[]][]][ \t\n]+void[ \t\n]+EndWithoutReleasingLease[(]int[ \t\n]+exit_code[)][ \t\n]+noexcept[ \t\n]*[{]")
        list(APPEND violations "the ending function EndWithoutReleasingLease is not [[noreturn]] void ...(int exit_code) noexcept")
    else()
        string(FIND "${text}" "EndWithoutReleasingLease(int exit_code)" start)
        string(SUBSTRING "${text}" ${start} 600 body)
        if(NOT "${body}" MATCHES "TerminateProcess[(]GetCurrentProcess[(][)],")
            list(APPEND violations "the ending function does not call TerminateProcess on the current process")
        endif()
        string(FIND "${body}" "std::abort();" abort_at)
        if(abort_at EQUAL -1)
            list(APPEND violations "the ending function has no std::abort after TerminateProcess")
        endif()
        string(FIND "${body}" "\n}\n" close_at)
        if(NOT close_at EQUAL -1)
            string(SUBSTRING "${body}" 0 ${close_at} body)
        endif()
        if("${body}" MATCHES "ReleaseMutex|return[ \t\n;]|CloseHandle")
            list(APPEND violations "the ending function releases something or returns")
        endif()
    endif()
    # Serve result: the guard.
    string(REGEX MATCHALL "return[ \t\n]+kExitSessionNotClosed" returned_not_closed "${text}")
    if(returned_not_closed)
        list(APPEND violations "kExitSessionNotClosed is returned (the lease would be released before the process ends)")
    endif()
    if(NOT "${text}" MATCHES "if${ws}[(]${ws}![ \t\n]*result[.]session_closed${ws}[)]${ws}EndWithoutReleasingLease[(]kExitSessionNotClosed[)];")
        list(APPEND violations "the serve result is not guarded by EndWithoutReleasingLease(kExitSessionNotClosed)")
    endif()
    # The guard of the serve result comes before the other returns of the serve function.
    string(FIND "${text}" "EndWithoutReleasingLease(kExitSessionNotClosed)" guard_at)
    string(FIND "${text}" "return kExitPipeCut" pipe_cut_at)
    if(guard_at EQUAL -1 OR pipe_cut_at EQUAL -1 OR NOT guard_at LESS pipe_cut_at)
        list(APPEND violations "the guard of the serve result does not come before the return of the serve function")
    endif()
    # The failed serve: a second Shutdown decides, and only a closed session may return.
    string(REGEX MATCHALL "return[ \t\n]+kExitServeFailed" returned_serve_failed "${text}")
    list(LENGTH returned_serve_failed serve_failed_returns)
    if(NOT serve_failed_returns EQUAL 1)
        list(APPEND violations "kExitServeFailed is returned ${serve_failed_returns} times (expected once, after the guard)")
    endif()
    if(NOT "${text}" MATCHES "if${ws}[(]${ws}![ \t\n]*dispatcher[.]Shutdown[(][)]${ws}[)]${ws}EndWithoutReleasingLease[(]kExitServeFailed[)];[ \t\n]*return[ \t\n]+kExitServeFailed;")
        list(APPEND violations "a failed serve does not check Shutdown and end without releasing the lease before it returns")
    endif()
    # Nothing releases the lease by hand.
    if("${text}" MATCHES "lease[.]reset[ \t\n]*[(]|lease[ \t\n]*=[ \t\n]*std::nullopt|ReleaseMutex")
        list(APPEND violations "the lease is released by hand")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

file(READ "${AGENT_MAIN}" raw)
a0_strip_comments("${raw}" text)
string(LENGTH "${text}" length)
set(failures "")
if(length LESS 2000)
    list(APPEND failures "the Agent's main source is too short (${length} characters): the check may be blind")
endif()
a0_exit_order_violations("${text}" real_violations)
foreach(violation IN LISTS real_violations)
    list(APPEND failures "${violation}")
endforeach()

# Blindness: each of these copies must be reported.
function(a0_expect_reported label changed_text needle)
    a0_exit_order_violations("${changed_text}" copy_violations)
    list(JOIN copy_violations "\n" joined)
    if(NOT joined MATCHES "${needle}")
        set(blind "blind: the check does not see a copy where ${label}")
        set(blind_failures "${blind_failures};${blind}" PARENT_SCOPE)
    endif()
endfunction()
set(blind_failures "")
string(REPLACE "EndWithoutReleasingLease(kExitSessionNotClosed);" "return kExitSessionNotClosed;" copy1 "${text}")
a0_expect_reported("the serve result returns the exit code" "${copy1}" "kExitSessionNotClosed is returned")
string(REPLACE "if (!dispatcher.Shutdown()) EndWithoutReleasingLease(kExitServeFailed);" "" copy2 "${text}")
a0_expect_reported("the failed serve returns without the guard" "${copy2}" "failed serve does not check Shutdown")
string(REPLACE "return Serve(" "lease.reset(); return Serve(" copy3 "${text}")
a0_expect_reported("the lease is reset before the serve" "${copy3}" "released by hand")
string(REPLACE "TerminateProcess(GetCurrentProcess()," "ExitProcessLater(GetCurrentProcess()," copy4 "${text}")
a0_expect_reported("the ending function does not terminate the process" "${copy4}" "does not call TerminateProcess")
string(REPLACE "std::abort();" "return;" copy5 "${text}")
a0_expect_reported("the ending function returns" "${copy5}" "std::abort|releases something or returns")
string(REPLACE "if (!result.session_closed) EndWithoutReleasingLease(kExitSessionNotClosed);" "" copy6 "${text}")
a0_expect_reported("the guard of the serve result is missing" "${copy6}" "not guarded")
foreach(blind IN LISTS blind_failures)
    if(NOT "${blind}" STREQUAL "")
        list(APPEND failures "${blind}")
    endif()
endforeach()

if(failures)
    list(REMOVE_DUPLICATES failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent exit order check failed:\n  ${shown}")
endif()
message(STATUS "wpd camera agent exit order check: the session result and a failed serve end the process without releasing the lease; the check also saw six changed copies")
