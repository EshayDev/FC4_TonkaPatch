include_guard(GLOBAL)
include(FetchContent)

# FarCry4.exe loads FC64.dll at startup, which directly imports WINMM.dll.
# Use the Windows trust store even with MinGW distributions of CMake.
set(archive "${CMAKE_BINARY_DIR}/_deps/ual-10.0.5-x64-full.zip")
if(NOT EXISTS "${archive}")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/_deps")
    execute_process(COMMAND "$ENV{SystemRoot}/System32/curl.exe" -fsSL
        https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/download/v10.0.5/Ultimate-ASI-Loader_x64.zip
        -o "${archive}.tmp" COMMAND_ERROR_IS_FATAL ANY)
    file(RENAME "${archive}.tmp" "${archive}")
endif()
FetchContent_Declare(ual
    URL "${archive}"
    URL_HASH SHA256=0da70825976f4b051e45de10adffcea35e952b8ac58bfda4f5b9e4bef1d9ba4b
)
FetchContent_MakeAvailable(ual)
install(FILES "${ual_SOURCE_DIR}/dinput8.dll" DESTINATION . RENAME winmm.dll)
