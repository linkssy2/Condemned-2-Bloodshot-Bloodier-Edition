# Condemned 2: Bloodshot (Xbox 360), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(condemned2 LANGUAGES C CXX)
include(tools/embed_cacao.cmake)
c2_embed_cacao("${CMAKE_CURRENT_SOURCE_DIR}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XexRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XexRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../Xbox360XEX-Recomp/cmake/XexRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../Xbox360XEX-Recomp)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../Xbox360XEXRecomp/cmake/XexRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../Xbox360XEXRecomp)
else()
    include(FetchContent)
    FetchContent_Declare(xex_sdk GIT_REPOSITORY https://github.com/TGP482/Xbox360XEX-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xex_sdk)
    set(SDK ${xex_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XexRecomp.cmake)

file(GLOB XEX_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XEX_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# partitions as xex_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xex_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xex = GAME_XEX
add_xex_image(Condemned2 default.xex game.toml ${GAME_PARTITIONS} game)
include(third_party/rexliveless/CMakeLists.txt)
rexglue_guide_attach(Condemned2)
include(tools/rexliveless_tests.cmake)
enable_testing()
add_executable(test_codegen_io EXCLUDE_FROM_ALL tools/test_codegen_io.cpp)
target_include_directories(test_codegen_io PRIVATE "${SDK}/tools/recomp")
target_compile_options(test_codegen_io PRIVATE -UNDEBUG)
target_compile_definitions(test_codegen_io PRIVATE _CRT_SECURE_NO_WARNINGS)
add_test(NAME codegen_io COMMAND test_codegen_io)
c2_rexliveless_tests("${CMAKE_CURRENT_SOURCE_DIR}" "${SDK}" "${imgui_SOURCE_DIR}")
add_executable(Condemned2ShaderPrep
    tools/shader_prep.cpp
    ${SDK}/runtime/gpu/compiler.cpp ${SDK}/runtime/gpu/shaders.cpp ${SDK}/runtime/gpu/xenos_format.cpp
    ${SDK}/runtime/xex/xex.cpp ${SDK}/runtime/xex/lzx.cpp
    src/common/afterimage_shader.cpp src/common/hdr_scene.cpp src/common/gps_prompt_shader.cpp src/common/key_names.cpp
    src/common/controller_prompt_art.cpp
    src/common/ambient_occlusion.cpp src/common/ambient_occlusion_shader.cpp src/common/cacao_constants.cpp)
target_include_directories(Condemned2ShaderPrep PRIVATE ${SDK}/runtime src)
target_compile_definitions(Condemned2ShaderPrep PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(Condemned2ShaderPrep PRIVATE ole32 d3d12 dxgi user32)
add_custom_target(native_menu_fonts ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:Condemned2>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/MiramontePro.ttf
        ${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/MiramonteProBold.ttf
        $<TARGET_FILE_DIR:Condemned2>/fonts
    VERBATIM)
add_dependencies(Condemned2 native_menu_fonts)
# The settings UI uses the configured SDL player port as its single gamepad source.
target_compile_definitions(Condemned2 PRIVATE IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)

# Both executables need their own app-local CRT; a player's PC need not have Visual Studio installed.
if(WIN32)
    enable_language(RC)
    set(C2_PLAY_EXE "${CMAKE_CURRENT_BINARY_DIR}/Condemned2Play.exe")
    cmake_path(NATIVE_PATH CMAKE_CURRENT_SOURCE_DIR C2_PLAY_SRC)
    add_custom_command(OUTPUT "${C2_PLAY_EXE}"
        COMMAND "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
            /nologo /target:winexe /platform:x64 /optimize+ /warnaserror+ /codepage:65001
            "/win32icon:${C2_PLAY_SRC}\\resources\\condemned2.ico" /out:Condemned2Play.exe
            "${C2_PLAY_SRC}\\tools\\game_entry.cs"
        DEPENDS tools/game_entry.cs resources/condemned2.ico
        VERBATIM)
    add_custom_target(Condemned2Play ALL DEPENDS "${C2_PLAY_EXE}")
    add_executable(test_game_entry EXCLUDE_FROM_ALL tools/test_game_entry.cpp)
    add_dependencies(test_game_entry Condemned2Play)
    add_test(NAME game_entry COMMAND test_game_entry
        "${CMAKE_CURRENT_BINARY_DIR}/Direct play 日本語" "${C2_PLAY_EXE}")
    add_library(Arch02 SHARED EXCLUDE_FROM_ALL tools/arch02_decode.cpp ${SDK}/runtime/xex/lzx.cpp)
    target_include_directories(Arch02 PRIVATE ${SDK}/runtime src)
    set_property(TARGET Arch02 PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_sources(Condemned2 PRIVATE resources/cursors.rc)
    target_include_directories(Condemned2 PRIVATE resources)
    # Let the Release linker discard unused generated functions while keeping the private PDB.
    set_property(SOURCE generated/game/host_bodies.cpp APPEND PROPERTY
        COMPILE_OPTIONS "$<$<CONFIG:Release>:-ffunction-sections>")
    target_link_options(Condemned2 PRIVATE "$<$<CONFIG:Release>:-Wl,/OPT:REF>")
    target_link_libraries(Condemned2 PRIVATE windowscodecs ole32 gdi32 bcrypt shell32)
    # build_native.cmd initializes the matching Visual Studio toolchain and redist environment.
    file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" C2_REDIST_ROOT)
    file(GLOB C2_CRT_DIRS "${C2_REDIST_ROOT}/x64/Microsoft.VC*.CRT")
    list(LENGTH C2_CRT_DIRS C2_CRT_COUNT)
    if(NOT C2_CRT_COUNT EQUAL 1)
        message(FATAL_ERROR "The x64 Visual C++ redistributable was not found. Configure with tools/build_native.cmd or the Visual Studio x64 developer prompt.")
    endif()
    set(C2_RUNTIME_DLLS)
    foreach(dll msvcp140.dll vcruntime140.dll vcruntime140_1.dll)
        if(NOT EXISTS "${C2_CRT_DIRS}/${dll}")
            message(FATAL_ERROR "Required portable runtime file is missing: ${C2_CRT_DIRS}/${dll}")
        endif()
        list(APPEND C2_RUNTIME_DLLS "${C2_CRT_DIRS}/${dll}")
    endforeach()
    add_custom_target(portable_runtime ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:Condemned2> ${XEX_COMPILER_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${C2_RUNTIME_DLLS}
                ${CMAKE_CURRENT_SOURCE_DIR}/VC-RUNTIME.txt $<TARGET_FILE_DIR:Condemned2>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${C2_RUNTIME_DLLS}
                ${CMAKE_CURRENT_SOURCE_DIR}/VC-RUNTIME.txt ${XEX_COMPILER_DIR}
        VERBATIM)
    add_dependencies(Condemned2 portable_runtime)
    add_dependencies(xex_recomp portable_runtime)
endif()
