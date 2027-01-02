cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(MikuMikuWorld VERSION 5.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Configure macOS bundle
if(APPLE)
    set(MACOSX_BUNDLE TRUE)
endif()

# GLFW Dependency
include(FetchContent)
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
)
set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "")
set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "")
set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "")
set(GLFW_INSTALL OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(glfw)

# Portable File Dialogs Dependency
FetchContent_Declare(
    portable-file-dialogs
    GIT_REPOSITORY https://github.com/samhocevar/portable-file-dialogs.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(portable-file-dialogs)

# Ogg, Opus, Opusfile dependencies for Opus support
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OP_DISABLE_HTTP ON CACHE BOOL "" FORCE)
set(OP_DISABLE_EXAMPLES ON CACHE BOOL "" FORCE)
set(OP_DISABLE_DOCS ON CACHE BOOL "" FORCE)

FetchContent_Declare(
    ogg
    GIT_REPOSITORY https://github.com/xiph/ogg.git
    GIT_TAG        v1.3.5
)
FetchContent_Declare(
    opus
    GIT_REPOSITORY https://github.com/xiph/opus.git
    GIT_TAG        v1.5.2
)
FetchContent_Declare(
    opusfile
    GIT_REPOSITORY https://github.com/xiph/opusfile.git
    GIT_TAG        master
)
FetchContent_MakeAvailable(ogg opus opusfile)

# Brotli decoder for ML tempo detection model bundle
set(BROTLI_DISABLE_TESTS ON CACHE BOOL "" FORCE)
set(BROTLI_BUNDLED_MODE ON CACHE BOOL "" FORCE)
set(BROTLI_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    brotli
    GIT_REPOSITORY https://github.com/google/brotli.git
    GIT_TAG        v1.1.0
)
FetchContent_MakeAvailable(brotli)

# WebRTC, to hand songs directly from one person to the other when editing together
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL OFF CACHE BOOL "" FORCE)
set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(NO_WEBSOCKET ON CACHE BOOL "" FORCE)
set(NO_MEDIA ON CACHE BOOL "" FORCE)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    mbedtls
    GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
    GIT_TAG        v3.6.8
    GIT_SHALLOW    TRUE
)
FetchContent_Declare(
    libdatachannel
    GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
    GIT_TAG        v0.25.1
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES deps/plog deps/usrsctp deps/libjuice
)
FetchContent_MakeAvailable(mbedtls)
# Off by default, but libdatachannel doesn't compile without it
target_compile_definitions(mbedcrypto PUBLIC MBEDTLS_SSL_DTLS_SRTP)
# The name under which libdatachannel looks for it
if(NOT TARGET MbedTLS::MbedTLS)
    add_library(MbedTLS::MbedTLS ALIAS mbedtls)
endif()
FetchContent_MakeAvailable(libdatachannel)
# It is always linked statically, so the other variant needn't be built
set_target_properties(datachannel PROPERTIES EXCLUDE_FROM_ALL TRUE EXCLUDE_FROM_DEFAULT_BUILD TRUE)

# Source Files
set(SOURCES
    Depends/glad/src/glad.c
    Depends/ImGui/imgui.cpp
    Depends/ImGui/imgui_demo.cpp
    Depends/ImGui/imgui_draw.cpp
    Depends/ImGui/imgui_impl_glfw.cpp
    Depends/ImGui/imgui_impl_opengl3.cpp
    Depends/ImGui/imgui_stdlib.cpp
    Depends/ImGui/imgui_tables.cpp
    Depends/ImGui/imgui_widgets.cpp
    Depends/stb_vorbis/stb_vorbis.c
    MikuMikuWorld/Application.cpp
    MikuMikuWorld/ApplicationConfiguration.cpp
    MikuMikuWorld/Audio/Sound.cpp
    MikuMikuWorld/Audio/AudioManager.cpp
    MikuMikuWorld/Audio/Waveform.cpp
    MikuMikuWorld/Background.cpp
    MikuMikuWorld/File.cpp
    MikuMikuWorld/HistoryManager.cpp
    MikuMikuWorld/ImGuiManager.cpp
    MikuMikuWorld/InputBinding.cpp
    MikuMikuWorld/IO.cpp
    MikuMikuWorld/JsonIO.cpp
    MikuMikuWorld/Language.cpp
    MikuMikuWorld/Live/LiveConvert.cpp
    MikuMikuWorld/Live/LiveEditor.cpp
    MikuMikuWorld/Live/LiveModel.cpp
    MikuMikuWorld/Live/LiveSession.cpp
    MikuMikuWorld/Live/LiveWindow.cpp
    MikuMikuWorld/Live/SongPost.cpp
    MikuMikuWorld/Localization.cpp
    MikuMikuWorld/main.cpp
    MikuMikuWorld/Math.cpp
    MikuMikuWorld/Note.cpp
    MikuMikuWorld/OpenGlLoader.cpp
    MikuMikuWorld/NotesPreset.cpp
    MikuMikuWorld/Rendering/Camera.cpp
    MikuMikuWorld/Rendering/Framebuffer.cpp
    MikuMikuWorld/Rendering/Quad.cpp
    MikuMikuWorld/Rendering/Renderer.cpp
    MikuMikuWorld/Rendering/Shader.cpp
    MikuMikuWorld/Rendering/Sprite.cpp
    MikuMikuWorld/Rendering/Texture.cpp
    MikuMikuWorld/Rendering/VertexBuffer.cpp
    MikuMikuWorld/ResourceManager.cpp
    MikuMikuWorld/Score.cpp
    MikuMikuWorld/ScoreContext.cpp
    MikuMikuWorld/ScoreEditorTimeline.cpp
    MikuMikuWorld/ScoreEditorWindows.cpp
    MikuMikuWorld/ScoreStats.cpp
    MikuMikuWorld/Stopwatch.cpp
    MikuMikuWorld/Tempo.cpp
    MikuMikuWorld/ScoreEditor.cpp
    MikuMikuWorld/CopyHistory.cpp
    MikuMikuWorld/ScorePreviewWindow.cpp
    MikuMikuWorld/SonolusImporter.cpp
    MikuMikuWorld/TimingEditorWindow.cpp
    MikuMikuWorld/TempoDetect/TempoDetectAssets.cpp
    MikuMikuWorld/TempoDetect/TempoDetectMel.cpp
    MikuMikuWorld/TempoDetect/TempoDetectEngine.cpp
    MikuMikuWorld/TempoDetect/TempoDetectReader.cpp
    MikuMikuWorld/TempoDetect/TempoDetectAssist.cpp
    MikuMikuWorld/UI.cpp
    MikuMikuWorld/Utilities.cpp
)

if(WIN32)
    list(APPEND SOURCES MikuMikuWorld/MikuMikuWorld.rc)
endif()

# Executable creation
add_executable(MikuMikuWorld ${MACOSX_BUNDLE} ${SOURCES})

# Compile stb_vorbis as C++ (required on MSVC due to STL header inclusions)
set_source_files_properties(Depends/stb_vorbis/stb_vorbis.c PROPERTIES LANGUAGE CXX)

# Target Include Directories
target_include_directories(MikuMikuWorld PRIVATE
    Depends/DirectXMath/Inc
    Depends/glad/include
    Depends/GLFW/include
    Depends/stb_image
    Depends/miniaudio
    Depends/json
    Depends/stb_vorbis
    Depends/ImGui
    Depends
)

# Compile Definitions
target_compile_definitions(MikuMikuWorld PRIVATE
    _CRT_SECURE_NO_WARNINGS
    _ENABLE_EXTENDED_ALIGNED_STORAGE
    NOMINMAX
    MMW_VERSION="5.2.0.0"
    MMW_SONG_TRANSFER
)

# OpenGL Find & Link
find_package(OpenGL REQUIRED)
target_link_libraries(MikuMikuWorld PRIVATE OpenGL::GL)

# ZLIB Find & Link (Fallback to precompiled for MSVC on Windows)
if(WIN32)
    find_package(ZLIB)
    if(NOT ZLIB_FOUND)
        add_library(ZLIB::ZLIB STATIC IMPORTED)
        set_target_properties(ZLIB::ZLIB PROPERTIES
            IMPORTED_LOCATION "${CMAKE_SOURCE_DIR}/Depends/zlib/lib/zlibstatic.lib"
            INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/Depends/zlib/include"
        )
        target_link_libraries(MikuMikuWorld PRIVATE ZLIB::ZLIB)
    else()
        target_link_libraries(MikuMikuWorld PRIVATE ZLIB::ZLIB)
    endif()
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(MikuMikuWorld PRIVATE ZLIB::ZLIB)
endif()

# Link other libraries
target_link_libraries(MikuMikuWorld PRIVATE
    glfw
    portable_file_dialogs
    ogg
    opus
    opusfile
    brotlidec
    datachannel-static
)

# Platform Specific Link Libraries
if(WIN32)
    target_link_libraries(MikuMikuWorld PRIVATE Version winhttp)
    if(MSVC)
        # GUI App without console window in Release
        set_target_properties(MikuMikuWorld PROPERTIES
            LINK_FLAGS_RELEASE "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /MAP"
            LINK_FLAGS_MINSIZEREL "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /MAP"
        )
    endif()
endif()

# Post-build: Copy resources folder and readme HTML next to the binary
if(APPLE AND MACOSX_BUNDLE)
    # On macOS bundles, place inside the bundle Contents/Resources/res
    add_custom_command(TARGET MikuMikuWorld POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/MikuMikuWorld/res"
            "$<TARGET_FILE_DIR:MikuMikuWorld>/../Resources/res"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/readme.html"
            "$<TARGET_FILE_DIR:MikuMikuWorld>/../Resources/readme.html"
        COMMENT "Copying resources folder and readme HTML into macOS app bundle..."
    )
else()
    # On Windows and Linux, copy to the executable folder directly
    add_custom_command(TARGET MikuMikuWorld POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/MikuMikuWorld/res"
            "$<TARGET_FILE_DIR:MikuMikuWorld>/res"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/readme.html"
            "$<TARGET_FILE_DIR:MikuMikuWorld>/readme.html"
        COMMENT "Copying resources folder and readme HTML next to executable..."
    )
endif()
