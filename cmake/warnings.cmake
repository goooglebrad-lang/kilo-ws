# Warning policy for project code.
#
# The strictest flags are applied only to the portable core and controller
# libraries, never to vendored sources such as Unity or (later) FreeRTOS, the
# Pico SDK and STM32 LL drivers. Test executables use the base set so that
# vendor assertion macros do not trip conversion warnings.

function(irr_set_project_warnings target)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    endif()
endfunction()

function(irr_set_strict_warnings target)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE
            -Wconversion
            -Wshadow
            -Wundef
            -Wformat=2
            -Wnull-dereference
        )
    endif()
endfunction()

function(irr_maybe_warnings_as_errors target)
    if(IRR_WARNINGS_AS_ERRORS)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${target} PRIVATE -Werror)
        elseif(MSVC)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    endif()
endfunction()
