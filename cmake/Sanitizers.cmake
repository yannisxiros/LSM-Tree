# LSM_SANITIZER is a list of sanitizers, e.g. "address;undefined" or "thread".
# ThreadSanitizer cannot be combined with AddressSanitizer.
set(LSM_SANITIZER "" CACHE STRING "Sanitizers to enable: empty, 'address;undefined' or 'thread'")

if(LSM_SANITIZER)
    if("thread" IN_LIST LSM_SANITIZER AND "address" IN_LIST LSM_SANITIZER)
        message(FATAL_ERROR "ThreadSanitizer and AddressSanitizer cannot be enabled together")
    endif()
    list(JOIN LSM_SANITIZER "," _lsm_sanitizers)
    message(STATUS "Sanitizers: ${_lsm_sanitizers}")
    add_compile_options(-fsanitize=${_lsm_sanitizers} -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=${_lsm_sanitizers})
endif()
