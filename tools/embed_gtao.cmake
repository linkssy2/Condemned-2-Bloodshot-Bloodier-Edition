# Embed upstream source at configure time; installed builds need no shader source files.
function(c2_embed_gtao project_root)
    set(shader_dir "${project_root}/src/common/shaders/xegtao")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${shader_dir}/XeGTAO.h" "${shader_dir}/XeGTAO.hlsli" "${shader_dir}/condemned2.hlsl")
    file(READ "${shader_dir}/XeGTAO.h" types)
    file(READ "${shader_dir}/XeGTAO.hlsli" core)
    file(READ "${shader_dir}/condemned2.hlsl" wrapper)
    string(REPLACE "#include \"XeGTAO.h\"" "${types}" core "${core}")
    string(REPLACE "#include \"XeGTAO.hlsli\"" "${core}" source "${wrapper}")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/xegtao_shader.h"
        CONTENT "// Generated; do not edit.\n#pragma once\nnamespace condemned2 { inline constexpr char kGtaoShader[] = R\"C2GTAO(\n${source}\n)C2GTAO\"; }\n")
    set_source_files_properties("${project_root}/src/common/ambient_occlusion_shader.cpp"
        PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
endfunction()
