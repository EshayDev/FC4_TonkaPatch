cmake_minimum_required(VERSION 3.28)

# spdlog's cmake_minimum_required(VERSION 3.10) is the binding constraint
set(CMAKE_POLICY_VERSION_MINIMUM 3.10)

project(FC4_TonkaPatch
    LANGUAGES CXX RC
    VERSION 0.1.0
)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "FC4_TonkaPatch is x64 only")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(TONKAPATCH_WERROR "Treat warnings as errors" OFF)

include(cmake/deps/safetyhook.cmake)

include(cmake/deps/mINI.cmake)
include(cmake/deps/spdlog.cmake)
include(cmake/deps/dlss.cmake)
include(cmake/deps/streamline.cmake)

# ---- Generated version info -------------------------------------------------

set(GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
configure_file(src/resources/plugin_info.hpp.in "${GENERATED_DIR}/plugin_info.hpp" @ONLY)
set(PLUGIN_NAME "${PROJECT_NAME}")
configure_file(src/resources/version.rc.in "${GENERATED_DIR}/${PLUGIN_NAME}.rc" @ONLY)

# ---- Plugin -----------------------------------------------------------------

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
add_library(${PROJECT_NAME} SHARED ${SOURCES} "${GENERATED_DIR}/${PROJECT_NAME}.rc")
set_target_properties(${PROJECT_NAME} PROPERTIES
    CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF PREFIX "" SUFFIX ".asi")
target_include_directories(${PROJECT_NAME} PRIVATE src "${GENERATED_DIR}")
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX SPDLOG_WCHAR_FILENAMES UNICODE _UNICODE)
target_compile_options(${PROJECT_NAME} PRIVATE /W4 $<$<BOOL:${TONKAPATCH_WERROR}>:/WX>)
target_link_options(${PROJECT_NAME} PRIVATE /ENTRY:patch_dll_entry)
target_link_libraries(${PROJECT_NAME} PRIVATE safetyhook mINI spdlog::spdlog_header_only dxgi d3d11 user32 advapi32)

target_link_libraries(${PROJECT_NAME} PRIVATE comctl32 gdi32)
include(cmake/deps/fc4_rendering.cmake)
include(cmake/deps/fidelityfx.cmake)
include(cmake/deps/antilag.cmake)
include(cmake/deps/xess.cmake)
target_link_libraries(${PROJECT_NAME} PRIVATE FidelityFX::Headers AntiLag2::Headers)

set(config "${PROJECT_NAME}.ini")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/${config}"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>/${PROJECT_NAME}.ini")
install(FILES "$<TARGET_FILE:${PROJECT_NAME}>" DESTINATION .)
install(FILES "${config}" DESTINATION . RENAME "${PROJECT_NAME}.ini")
install(DIRECTORY licenses DESTINATION .)
install(FILES "${DLSS_RUNTIME_DLL}" DESTINATION .)
install(FILES "${FFX_RUNTIME_DLL}" "${XESS_DIR}/bin/libxess.dll"
    "${XESS_DIR}/bin/libxell.dll" "${XESS_DIR}/bin/libxess_fg.dll" DESTINATION .)
set(FC4_FRAMEGEN_RUNTIME "" CACHE PATH "Streamline SDK bin/x64 folder for optional Frame Generation")
if(FC4_FRAMEGEN_RUNTIME)
    foreach(dll sl.interposer sl.common sl.dlss_g sl.reflex sl.pcl nvngx_dlssg)
        install(FILES "${FC4_FRAMEGEN_RUNTIME}/${dll}.dll" DESTINATION streamline)
    endforeach()
endif()
