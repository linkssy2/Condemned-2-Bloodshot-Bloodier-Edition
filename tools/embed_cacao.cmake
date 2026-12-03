# Embed pinned upstream HLSL; installed builds need no loose shader sources.
function(c2_embed_cacao project_root)
    set(shader_dir "${project_root}/src/common/shaders/cacao")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${shader_dir}/ffx_cacao_defines.h" "${shader_dir}/ffx_cacao_bindings.hlsl"
        "${shader_dir}/ffx_cacao.hlsl" "${shader_dir}/condemned2.hlsl")
    file(READ "${shader_dir}/ffx_cacao_defines.h" defines)
    file(READ "${shader_dir}/ffx_cacao_bindings.hlsl" bindings)
    file(READ "${shader_dir}/ffx_cacao.hlsl" core)
    file(READ "${shader_dir}/condemned2.hlsl" wrapper)
    string(REPLACE "#include \"ffx_cacao_defines.h\"" "${defines}" core "${core}")
    string(REPLACE "#include \"ffx_cacao_bindings.hlsl\"" "${bindings}" core "${core}")
    string(REPLACE "#include \"ffx_cacao.hlsl\"" "${core}" source "${wrapper}")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/cacao_shader.h"
        CONTENT "// Generated; do not edit.\n#pragma once\nnamespace condemned2 { inline constexpr char kCacaoShader[] = R\"C2CACAO(\n${source}\n)C2CACAO\"; }\n")
    set_source_files_properties("${project_root}/src/common/ambient_occlusion_shader.cpp"
        PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
endfunction()
