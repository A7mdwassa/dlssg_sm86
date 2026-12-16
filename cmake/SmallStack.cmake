# Small-stack / loader-lock test hook records the guard labels described in
# docs/ARCHITECTURE.md. Running the 64 KiB thread fixture requires Windows and
# is intentionally not registered on GPU-less Linux hosts.
function(dlssg_add_small_stack_test target_name command)
    if(WIN32 AND TARGET ${target_name})
        add_test(NAME proxy_small_stack COMMAND ${command})
        set_tests_properties(proxy_small_stack PROPERTIES LABELS "windows;loader-lock")
    endif()
endfunction()
