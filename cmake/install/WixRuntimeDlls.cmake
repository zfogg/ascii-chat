# A combined MSI can only have one component per installed file. The SDK and
# runtime archives are staged separately and can each ship these DLLs.
foreach(dll IN ITEMS asciichat.dll asciichat-vterm.dll)
    set(runtime_dll "${CPACK_TEMPORARY_DIRECTORY}/Runtime/bin/${dll}")
    set(sdk_dll "${CPACK_TEMPORARY_DIRECTORY}/Development/bin/${dll}")
    if(EXISTS "${runtime_dll}" AND EXISTS "${sdk_dll}")
        file(REMOVE "${sdk_dll}")
    endif()
endforeach()
