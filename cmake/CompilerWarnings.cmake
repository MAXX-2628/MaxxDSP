function(set_project_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} INTERFACE
            /W4
            /permissive-
            /utf-8
            /EHsc
        )
    else()
        target_compile_options(${target_name} INTERFACE
            -Wall
            -Wextra
            -Wpedantic
        )
    endif()
endfunction()
