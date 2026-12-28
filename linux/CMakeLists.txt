cmake_minimum_required(VERSION 3.22)
project(condemned2_linux LANGUAGES C CXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    message(FATAL_ERROR "Native Linux targets currently require Linux x86-64.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(C2_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
include("${C2_ROOT}/tools/embed_cacao.cmake")
c2_embed_cacao("${C2_ROOT}")
set(C2_SDK "${C2_ROOT}/sdk")

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN ON CACHE BOOL "" FORCE)
set(SDL_ASSERTIONS release CACHE STRING "" FORCE)
set(C2_SDL_SOURCE "${C2_ROOT}/out/build/release/_deps/sdl3-src" CACHE PATH "SDL 3.4.16 source checkout")
add_subdirectory("${C2_SDL_SOURCE}" "${CMAKE_BINARY_DIR}/sdl3")

add_executable(apply-title-update
    "${C2_ROOT}/tools/title_update/apply.cpp"
    "${C2_ROOT}/tools/title_update/mspack/lzxd.c"
    "${C2_SDK}/runtime/xex/lzx.cpp"
    "${C2_SDK}/runtime/kernel/crypto.cpp")
target_include_directories(apply-title-update PRIVATE
    "${C2_SDK}/runtime" "${C2_ROOT}/tools/title_update/mspack")
target_compile_options(apply-title-update PRIVATE -march=x86-64-v2)

file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS "${C2_SDK}/tools/recomp/*.cpp" "${C2_SDK}/runtime/xex/*.cpp")
add_executable(xex_recomp ${RECOMP_SOURCES})
target_include_directories(xex_recomp PRIVATE "${C2_SDK}/runtime" "${C2_SDK}/tools/recomp"
    "${C2_ROOT}/.deps/tomlplusplus/include")
target_compile_options(xex_recomp PRIVATE -march=x86-64-v2)

install(TARGETS apply-title-update RUNTIME DESTINATION payload/tools)
install(TARGETS xex_recomp RUNTIME DESTINATION compiler)

find_library(FAUDIO_LIBRARY FAudio REQUIRED)
enable_testing()
foreach(probe test_audio_output verify_audio_reverb probe_audio_output)
    add_executable(${probe} "${C2_ROOT}/tools/${probe}.cpp")
    target_include_directories(${probe} PRIVATE "${C2_SDK}/runtime")
    target_compile_options(${probe} PRIVATE -UNDEBUG)
    target_link_libraries(${probe} PRIVATE ${FAUDIO_LIBRARY})
    add_test(NAME ${probe} COMMAND ${probe})
endforeach()

add_executable(probe_audio_sdl3 "${C2_ROOT}/tools/probe_audio_output.cpp")
target_include_directories(probe_audio_sdl3 PRIVATE "${C2_SDK}/runtime")
target_compile_definitions(probe_audio_sdl3 PRIVATE C2_AUDIO_WITH_SDL3)
target_link_libraries(probe_audio_sdl3 PRIVATE ${FAUDIO_LIBRARY} SDL3::SDL3-static)
target_link_options(probe_audio_sdl3 PRIVATE -rdynamic -Wl,--exclude-libs,libSDL3.a)
add_test(NAME probe_audio_sdl3 COMMAND probe_audio_sdl3)

add_executable(test_save_history_linux "${C2_ROOT}/tools/test_save_history_linux.cpp"
    "${C2_ROOT}/src/common/save_history.cpp" "${C2_SDK}/runtime/kernel/crypto.cpp")
target_include_directories(test_save_history_linux PRIVATE "${C2_SDK}/runtime" "${C2_ROOT}/src"
    "${C2_ROOT}/.deps/tomlplusplus/include")
add_test(NAME test_save_history_linux COMMAND test_save_history_linux)

add_executable(test_pc_save_linux "${C2_ROOT}/tools/test_pc_save_linux.cpp"
    "${C2_ROOT}/src/common/pc_save.cpp")
target_include_directories(test_pc_save_linux PRIVATE "${C2_SDK}/runtime" "${C2_ROOT}/src")
target_link_options(test_pc_save_linux PRIVATE -Wl,--wrap=syscall)
add_test(NAME test_pc_save_linux COMMAND test_pc_save_linux)

add_executable(test_settings_persistence "${C2_ROOT}/tools/test_settings_persistence.cpp")
target_include_directories(test_settings_persistence PRIVATE "${C2_SDK}/runtime"
    "${C2_ROOT}/.deps/tomlplusplus/include")
target_link_libraries(test_settings_persistence PRIVATE SDL3::SDL3-static)
add_test(NAME test_settings_persistence COMMAND test_settings_persistence)

add_executable(test_content_metadata "${C2_ROOT}/tools/test_content_metadata.cpp")
target_include_directories(test_content_metadata PRIVATE "${C2_SDK}/runtime")
target_compile_options(test_content_metadata PRIVATE -ffunction-sections -fdata-sections)
target_link_options(test_content_metadata PRIVATE -Wl,--gc-sections)
add_test(NAME test_content_metadata COMMAND test_content_metadata)

set(C2_VKD3D "${C2_ROOT}/.deps/native-linux/vkd3d-proton-3.0.1")
set(C2_VKD3D_LIB "${C2_ROOT}/.deps/native-linux/vkd3d-3.0.1-install/lib/x86_64-linux-gnu")
add_executable(test_native_hdr_swapchain "${C2_ROOT}/tools/test_native_hdr_swapchain.cpp")
target_include_directories(test_native_hdr_swapchain PRIVATE "${C2_SDK}/runtime"
    "${C2_SDL_SOURCE}/include" "${C2_VKD3D}/include" "${C2_VKD3D}/build-native/include"
    "${C2_VKD3D}/khronos/Vulkan-Headers/include")
add_test(NAME test_native_hdr_swapchain COMMAND test_native_hdr_swapchain)
set(C2_DXC "${C2_ROOT}/.deps/native-linux/dxc-1.8.2505.1")
set(C2_FFMPEG "${C2_ROOT}/.deps/native-linux/ffmpeg")
set(C2_IMGUI "${C2_ROOT}/out/build/release/_deps/imgui-src")
set(C2_GEN "${CMAKE_BINARY_DIR}/generated/game")
file(GLOB C2_CONFIGS CONFIGURE_DEPENDS "${C2_ROOT}/config/*.toml" "${C2_SDK}/xdk/*/*.toml")
set(C2_CODE_SOURCES "${C2_GEN}/ppc_func_mapping.cpp")
foreach(part RANGE 0 63)
    list(APPEND C2_CODE_SOURCES "${C2_GEN}/ppc_recomp.${part}.cpp")
endforeach()
add_custom_command(OUTPUT "${C2_GEN}/codegen.stamp"
    BYPRODUCTS ${C2_CODE_SOURCES} "${C2_GEN}/host_bodies.cpp" "${C2_GEN}/ppc_recomp_shared.h"
        "${C2_GEN}/image_symbols.h" "${C2_GEN}/hook_exports.h" "${C2_GEN}/overrides.txt"
    COMMAND xex_recomp "${C2_ROOT}/config/game.toml" "${C2_ROOT}/assets/default.xex" "${C2_GEN}" --xdk "${C2_SDK}/xdk"
    COMMAND ${CMAKE_COMMAND} -E touch "${C2_GEN}/codegen.stamp"
    DEPENDS xex_recomp ${C2_CONFIGS} "${C2_ROOT}/assets/default.xex"
    WORKING_DIRECTORY "${C2_ROOT}" VERBATIM)
add_custom_target(recompile_linux DEPENDS "${C2_GEN}/codegen.stamp")
file(GLOB C2_RUNTIME_SOURCES CONFIGURE_DEPENDS "${C2_SDK}/runtime/*/*.cpp")
list(FILTER C2_RUNTIME_SOURCES EXCLUDE REGEX "/app/(main|game_code|focus_pause|system_info|splash|handover)\\.cpp$")
list(FILTER C2_RUNTIME_SOURCES EXCLUDE REGEX "/app/main_linux\\.cpp$")
file(GLOB C2_TITLE_SOURCES CONFIGURE_DEPENDS "${C2_ROOT}/src/common/*.cpp" "${C2_ROOT}/src/game/*.cpp")
file(SHA1 "${C2_ROOT}/assets/default.xex" C2_IMAGE_SHA1)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/image_hash.cpp"
    CONTENT "extern const char kImageSha1[] = \"${C2_IMAGE_SHA1}\";\n")
set_source_files_properties("${C2_GEN}/host_bodies.cpp" ${C2_CODE_SOURCES} PROPERTIES GENERATED TRUE)
add_library(c2_runtime OBJECT ${C2_RUNTIME_SOURCES} ${C2_TITLE_SOURCES}
    "${CMAKE_BINARY_DIR}/image_hash.cpp" "${C2_GEN}/host_bodies.cpp"
    "${C2_IMGUI}/imgui.cpp" "${C2_IMGUI}/imgui_draw.cpp"
    "${C2_IMGUI}/imgui_tables.cpp" "${C2_IMGUI}/imgui_widgets.cpp")
include("${C2_ROOT}/third_party/rexliveless/CMakeLists.txt")
rexglue_guide_attach(c2_runtime)
include("${C2_ROOT}/tools/rexliveless_tests.cmake")
c2_rexliveless_tests("${C2_ROOT}" "${C2_SDK}" "${C2_IMGUI}")
add_executable(test_codegen_io EXCLUDE_FROM_ALL "${C2_ROOT}/tools/test_codegen_io.cpp")
target_include_directories(test_codegen_io PRIVATE "${C2_SDK}/tools/recomp")
target_compile_options(test_codegen_io PRIVATE -UNDEBUG)
target_compile_definitions(test_codegen_io PRIVATE _CRT_SECURE_NO_WARNINGS)
add_test(NAME codegen_io COMMAND test_codegen_io)
add_dependencies(c2_runtime recompile_linux)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND ${Python3_EXECUTABLE} "${C2_ROOT}/tools/prepare_imgui_linux.py"
    --source "${C2_IMGUI}/backends/imgui_impl_dx12.cpp"
    --output "${CMAKE_BINARY_DIR}/native_imgui/backends/imgui_impl_dx12.cpp"
    COMMAND_ERROR_IS_FATAL ANY)
target_sources(c2_runtime PRIVATE "${CMAKE_BINARY_DIR}/native_imgui/backends/imgui_impl_dx12.cpp")
target_include_directories(c2_runtime BEFORE PUBLIC "${CMAKE_BINARY_DIR}/native_imgui")
target_include_directories(c2_runtime PUBLIC "${C2_SDK}/runtime" "${C2_SDK}" "${C2_ROOT}/src" "${C2_GEN}"
    "${C2_ROOT}/.deps/tomlplusplus/include" "${C2_IMGUI}" "${C2_IMGUI}/backends"
    "${C2_VKD3D}/include" "${C2_VKD3D}/build-native/include"
    "${C2_VKD3D}/khronos/Vulkan-Headers/include" "${C2_FFMPEG}/include")
target_compile_definitions(c2_runtime PUBLIC PPC_DYNAMIC_CODE)
target_compile_options(c2_runtime PRIVATE -march=x86-64-v2 -fno-strict-aliasing -ffp-contract=off)
find_package(OpenSSL REQUIRED)
find_package(PNG REQUIRED)
target_link_libraries(c2_runtime PUBLIC SDL3::SDL3-static OpenSSL::Crypto PNG::PNG ${FAUDIO_LIBRARY} dl pthread)
set_source_files_properties("${C2_SDK}/runtime/gpu/compiler.cpp" PROPERTIES INCLUDE_DIRECTORIES "${C2_DXC}/include/dxc")

add_library(Condemned2_code SHARED EXCLUDE_FROM_ALL ${C2_CODE_SOURCES})
set_target_properties(Condemned2_code PROPERTIES PREFIX "" OUTPUT_NAME "Condemned2")
add_dependencies(Condemned2_code recompile_linux)
target_include_directories(Condemned2_code PRIVATE "${C2_SDK}/runtime" "${C2_GEN}")
target_include_directories(Condemned2_code SYSTEM PRIVATE "${C2_SDK}/runtime/cpu/freestanding")
target_compile_definitions(Condemned2_code PRIVATE PPC_GAME_CODE)
target_compile_options(Condemned2_code PRIVATE -O2 -march=x86-64-v2 -ffp-contract=off
    -fno-math-errno -fno-strict-aliasing -nostdinc -nostdinc++ -w "SHELL:-mllvm -inline-threshold=500")
target_link_options(Condemned2_code PRIVATE -fuse-ld=lld-22 -nostdlib)

find_library(C2_D3D12_LIBRARY NAMES vkd3d-proton-d3d12 PATHS "${C2_VKD3D_LIB}" NO_DEFAULT_PATH REQUIRED)
add_executable(Condemned2 "${C2_SDK}/runtime/app/main_linux.cpp")
target_link_libraries(Condemned2 PRIVATE c2_runtime ${C2_D3D12_LIBRARY})
# Guest code needs host exports, but FAudio's shared SDL2 must never bind to
# our statically linked SDL3 functions with the same names and different ABI.
target_link_options(Condemned2 PRIVATE -fuse-ld=lld-22 -rdynamic -Wl,--disable-new-dtags
    -Wl,--exclude-libs,libSDL3.a)
set_target_properties(Condemned2 PROPERTIES ENABLE_EXPORTS ON
    BUILD_RPATH "${C2_VKD3D_LIB};${C2_DXC}/lib;${C2_FFMPEG}/lib"
    INSTALL_RPATH "$ORIGIN/lib")
add_custom_command(TARGET Condemned2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Condemned2>/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${C2_ROOT}/resources/fonts/MiramontePro.ttf"
        "${C2_ROOT}/resources/fonts/MiramonteProBold.ttf" "$<TARGET_FILE_DIR:Condemned2>/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${C2_ROOT}/resources/dead-crow-cursor.png"
        "$<TARGET_FILE_DIR:Condemned2>" VERBATIM)

add_library(Arch02 SHARED "${C2_ROOT}/tools/arch02_decode.cpp" "${C2_SDK}/runtime/xex/lzx.cpp")
target_include_directories(Arch02 PRIVATE "${C2_SDK}/runtime" "${C2_ROOT}/src")
install(TARGETS Arch02 LIBRARY DESTINATION payload/tools)
add_executable(Condemned2ShaderPrep "${C2_ROOT}/tools/shader_prep.cpp"
    "${C2_SDK}/runtime/gpu/compiler.cpp" "${C2_SDK}/runtime/gpu/shaders.cpp"
    "${C2_SDK}/runtime/gpu/xenos_format.cpp" "${C2_SDK}/runtime/xex/xex.cpp"
    "${C2_SDK}/runtime/xex/lzx.cpp" "${C2_ROOT}/src/common/afterimage_shader.cpp"
    "${C2_ROOT}/src/common/hdr_scene.cpp"
    "${C2_ROOT}/src/common/gps_prompt_shader.cpp" "${C2_ROOT}/src/common/key_names.cpp"
    "${C2_ROOT}/src/common/controller_prompt_art.cpp"
    "${C2_ROOT}/src/common/ambient_occlusion.cpp" "${C2_ROOT}/src/common/ambient_occlusion_shader.cpp"
    "${C2_ROOT}/src/common/cacao_constants.cpp"
    "${C2_SDK}/runtime/app/host_keys_linux.cpp")
target_include_directories(Condemned2ShaderPrep PRIVATE "${C2_SDK}/runtime" "${C2_ROOT}/src"
    "${C2_VKD3D}/include" "${C2_VKD3D}/build-native/include")
target_link_libraries(Condemned2ShaderPrep PRIVATE dl SDL3::SDL3-static)
set_target_properties(Condemned2ShaderPrep PROPERTIES BUILD_RPATH "${C2_DXC}/lib" INSTALL_RPATH "$ORIGIN/lib")
install(TARGETS Condemned2 Condemned2ShaderPrep RUNTIME DESTINATION .)
