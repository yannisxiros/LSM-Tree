function(set_warnings TARGET)
    target_compile_options(${TARGET} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Woverloaded-virtual
        -Wimplicit-fallthrough
    )
    if(LSM_WARNINGS_AS_ERRORS)
        target_compile_options(${TARGET} PRIVATE -Werror)
    endif()
endfunction()
