# 构建期着色器预编译（A1）：
# 用 Windows SDK 的 fxc 把 HLSL 编译成 DXBC，再生成两份 C++ 片段：
#   EmbeddedShaderBytecode.inl —— 字节数组（发布构建使用，不再依赖 d3dcompiler_47.dll）
#   EmbeddedShaderSources.inl  —— HLSL 原文（仅开发期运行时编译使用）
# 由 engine/render_d3d11/CMakeLists.txt 通过 `cmake -P` 调用。
#
# 必填变量：AX_FXC（fxc.exe 路径）、AX_SHADER_DIR（HLSL 目录）、AX_GEN_DIR（生成目录）

cmake_minimum_required(VERSION 3.28)

foreach(_var AX_FXC AX_SHADER_DIR AX_GEN_DIR)
    if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
        message(FATAL_ERROR "EmbedShaders.cmake: 缺少 -D${_var}")
    endif()
endforeach()

set(_work_dir "${AX_GEN_DIR}/cso")
file(MAKE_DIRECTORY "${_work_dir}")

# 名称|源文件|入口|profile
set(_specs
    "kBlinnPhongVS|BlinnPhong.vs.hlsl|VS_main|vs_5_0"
    "kBlinnPhongPS|BlinnPhong.ps.hlsl|PS_main|ps_5_0"
    "kOutlineVS|Outline.vs.hlsl|VS_main|vs_5_0"
    "kOutlinePS|Outline.ps.hlsl|PS_main|ps_5_0"
)

set(_bytecode_out "${AX_GEN_DIR}/EmbeddedShaderBytecode.inl")
set(_source_out   "${AX_GEN_DIR}/EmbeddedShaderSources.inl")

file(WRITE "${_bytecode_out}" "// 自动生成，请勿手改：构建期 fxc 输出的 DXBC 字节码。\n")
file(WRITE "${_source_out}"   "// 自动生成，请勿手改：HLSL 源码（仅运行时编译模式使用）。\n")

foreach(_spec IN LISTS _specs)
    string(REPLACE "|" ";" _parts "${_spec}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _file)
    list(GET _parts 2 _entry)
    list(GET _parts 3 _profile)

    set(_hlsl "${AX_SHADER_DIR}/${_file}")
    set(_cso  "${_work_dir}/${_name}.cso")
    if(NOT EXISTS "${_hlsl}")
        message(FATAL_ERROR "找不到着色器源文件: ${_hlsl}")
    endif()

    execute_process(
        COMMAND "${AX_FXC}" /nologo /O3 /T "${_profile}" /E "${_entry}"
                /Fo "${_cso}" "${_hlsl}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE  _err)
    if(NOT _rc EQUAL 0 OR NOT EXISTS "${_cso}")
        message(FATAL_ERROR "fxc 编译失败 (${_name}):\n${_out}\n${_err}")
    endif()

    # 二进制 → 0xAB,0xCD,... 并按每行 16 字节（80 字符）换行。
    # 注意：CMake 正则不支持 {n} 定长量词，这里用 SUBSTRING 切块。
    file(READ "${_cso}" _hex HEX)
    if("${_hex}" STREQUAL "")
        message(FATAL_ERROR "fxc 输出为空: ${_cso}")
    endif()
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(REGEX REPLACE ",$" "" _bytes "${_bytes}")

    string(LENGTH "${_bytes}" _bytes_len)
    set(_wrapped "")
    set(_pos 0)
    while(_pos LESS _bytes_len)
        string(SUBSTRING "${_bytes}" ${_pos} 80 _chunk)
        string(APPEND _wrapped "    ${_chunk}\n")
        math(EXPR _pos "${_pos} + 80")
    endwhile()
    file(APPEND "${_bytecode_out}"
        "inline constexpr unsigned char ${_name}[] = {\n${_wrapped}};\n")

    file(READ "${_hlsl}" _text)
    string(FIND "${_text}" ")AXSHADER" _guard_hit)
    if(NOT _guard_hit EQUAL -1)
        message(FATAL_ERROR "${_file} 含有与原始字符串分隔符冲突的 )AXSHADER")
    endif()
    file(APPEND "${_source_out}"
        "inline constexpr const char* ${_name}Source = R\"AXSHADER(${_text})AXSHADER\";\n")
endforeach()
