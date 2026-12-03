# EmbedShaders.cmake —— 构建期用 fxc 预编译 HLSL 为 DXBC，并生成内嵌 C++ 片段。
#
# 用法：在目标创建后调用
#   stringra_embed_shaders(<target>)
#
# 会在 ${CMAKE_CURRENT_BINARY_DIR}/generated 下生成：
#   BlinnPhongVS.cso / BlinnPhongPS.cso / OutlineVS.cso / OutlinePS.cso
#   EmbeddedShaderBytecode.inl / EmbeddedShaderSources.inl
# 并把 generated 目录加入目标的 include 路径与源文件列表。

# 定位 fxc：STRINGRA_FXC_EXECUTABLE → PATH 中的 fxc → WindowsSdkVerBinPath
# → ProgramFiles(x86)/Windows Kits/10/bin/<version>/x64/fxc.exe（版本自然序取最高）。
function(_stringra_locate_fxc out_var)
    if(DEFINED STRINGRA_FXC_EXECUTABLE AND NOT "${STRINGRA_FXC_EXECUTABLE}" STREQUAL "")
        if(EXISTS "${STRINGRA_FXC_EXECUTABLE}")
            set(${out_var} "${STRINGRA_FXC_EXECUTABLE}" PARENT_SCOPE)
            return()
        endif()
        message(FATAL_ERROR "STRINGRA_FXC_EXECUTABLE 指向的文件不存在: ${STRINGRA_FXC_EXECUTABLE}")
    endif()

    find_program(_stringra_fxc_program NAMES fxc fxc.exe)
    if(_stringra_fxc_program)
        set(${out_var} "${_stringra_fxc_program}" PARENT_SCOPE)
        return()
    endif()

    if(DEFINED ENV{WindowsSdkVerBinPath} AND NOT "$ENV{WindowsSdkVerBinPath}" STREQUAL "")
        set(_sdk_fxc "$ENV{WindowsSdkVerBinPath}/x64/fxc.exe")
        if(EXISTS "${_sdk_fxc}")
            set(${out_var} "${_sdk_fxc}" PARENT_SCOPE)
            return()
        endif()
    endif()

    # ProgramFiles(x86) 含括号，CMake 无法用 $ENV{} 直接解析，借 cmd 读取。
    set(_kit_bin "")
    if(WIN32)
        execute_process(
            COMMAND cmd /c "echo %ProgramFiles(x86)%"
            OUTPUT_VARIABLE _pf86
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        if(_pf86 AND NOT _pf86 STREQUAL "%ProgramFiles(x86)%")
            set(_kit_bin "${_pf86}/Windows Kits/10/bin")
        endif()
    endif()
    if(_kit_bin AND EXISTS "${_kit_bin}")
        file(GLOB _kit_versions LIST_DIRECTORIES true "${_kit_bin}/*")
        list(SORT _kit_versions COMPARE NATURAL ORDER DESCENDING)
        foreach(_version_dir IN LISTS _kit_versions)
            set(_kit_fxc "${_version_dir}/x64/fxc.exe")
            if(EXISTS "${_kit_fxc}")
                set(${out_var} "${_kit_fxc}" PARENT_SCOPE)
                return()
            endif()
        endforeach()
    endif()

    message(FATAL_ERROR
        "未找到 fxc.exe。请设置 -DSTRINGRA_FXC_EXECUTABLE=<path>，"
        "或安装 Windows 10/11 SDK（含 fxc）。")
endfunction()

function(stringra_embed_shaders target)
    _stringra_locate_fxc(_stringra_fxc)

    set(_shader_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders")
    set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${_gen_dir}")

    # name|profile|entry|file|symbol
    set(_shaders
        "BlinnPhongVS|vs_5_0|VS_main|BlinnPhong.vs.hlsl|kBlinnPhongVS"
        "BlinnPhongPS|ps_5_0|PS_main|BlinnPhong.ps.hlsl|kBlinnPhongPS"
        "OutlineVS|vs_5_0|VS_main|Outline.vs.hlsl|kOutlineVS"
        "OutlinePS|ps_5_0|PS_main|Outline.ps.hlsl|kOutlinePS"
    )

    set(_cso_files)
    set(_hlsl_files)
    set(_bc_names)
    set(_bc_files)
    set(_src_names)
    set(_src_files)

    foreach(_entry IN LISTS _shaders)
        string(REPLACE "|" ";" _parts "${_entry}")
        list(GET _parts 0 _name)
        list(GET _parts 1 _profile)
        list(GET _parts 2 _entry_point)
        list(GET _parts 3 _hlsl_name)
        list(GET _parts 4 _symbol)

        set(_hlsl "${_shader_dir}/${_hlsl_name}")
        set(_cso "${_gen_dir}/${_name}.cso")

        add_custom_command(
            OUTPUT "${_cso}"
            COMMAND "${_stringra_fxc}" /nologo /T ${_profile} /E ${_entry_point}
                    /Fo "${_cso}" "${_hlsl}"
            DEPENDS "${_hlsl}"
            COMMENT "fxc: ${_hlsl_name} -> ${_name}.cso"
            VERBATIM)

        list(APPEND _cso_files "${_cso}")
        list(APPEND _hlsl_files "${_hlsl}")
        list(APPEND _bc_names "${_symbol}")
        list(APPEND _bc_files "${_cso}")
        list(APPEND _src_names "${_symbol}")
        list(APPEND _src_files "${_hlsl}")
    endforeach()

    string(JOIN "|" _bc_names_arg ${_bc_names})
    string(JOIN "|" _bc_files_arg ${_bc_files})
    string(JOIN "|" _src_names_arg ${_src_names})
    string(JOIN "|" _src_files_arg ${_src_files})

    set(_bytecode_inl "${_gen_dir}/EmbeddedShaderBytecode.inl")
    set(_sources_inl "${_gen_dir}/EmbeddedShaderSources.inl")
    set(_hex_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/HexToCpp.cmake")

    add_custom_command(
        OUTPUT "${_bytecode_inl}" "${_sources_inl}"
        COMMAND "${CMAKE_COMMAND}"
                "-DMODE=bytecode" "-DOUTPUT=${_bytecode_inl}"
                "-DNAMES=${_bc_names_arg}" "-DFILES=${_bc_files_arg}"
                -P "${_hex_script}"
        COMMAND "${CMAKE_COMMAND}"
                "-DMODE=source" "-DOUTPUT=${_sources_inl}"
                "-DNAMES=${_src_names_arg}" "-DFILES=${_src_files_arg}"
                -P "${_hex_script}"
        DEPENDS ${_cso_files} ${_hlsl_files}
        COMMENT "生成内嵌着色器字节码/源码片段"
        VERBATIM)

    target_sources(${target} PRIVATE "${_bytecode_inl}" "${_sources_inl}")
    target_include_directories(${target} PRIVATE "${_gen_dir}")
endfunction()
