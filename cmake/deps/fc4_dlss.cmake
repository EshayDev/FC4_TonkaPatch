# The project source glob already includes src/dlss. Streamline is loaded at
# runtime so a missing streamline folder doesn't prevent the ASI from loading.
target_link_libraries(${PROJECT_NAME} PRIVATE
    NGX::SDK Streamline::Headers
    d3dcompiler dxguid shell32 ole32 wintrust crypt32)
set_source_files_properties(src/dlss/frame_generation.cpp src/dlss/upscaler.cpp
    PROPERTIES COMPILE_OPTIONS "/wd4324")
