# 构建期着色器内嵌：用 Windows SDK 的 fxc.exe 预编译 HLSL 为 DXBC，
# 再用纯 CMake 脚本生成 C++ 头（EmbeddedShaderBytecode.inl / EmbeddedShaderSources.inl）。
#
# 用法：ax_embed_shaders(<target>)
# 要求 <target> 的源码目录下存在 src/shaders/{BlinnPhong,Outline}.{vs,ps}.hlsl。

set(_AX_EMBED_SHADERS_DIR "${CMAKE_CURRENT_LIST_DIR}")

# 定位 fxc.exe：优先显式传入（AX_FXC_EXECUTABLE），其次 PATH /
# $ENV{WindowsSdkVerBinPath} / Program Files (x86)/Windows Kits/10（取最高版本）。
function(_ax_find_fxc out_var)
    if(AX_FXC_EXECUTABLE)
        set(${out_var} "${AX_FXC_EXECUTABLE}" PARENT_SCOPE)
        return()
    endif()

    find_program(_ax_fxc_path NAMES fxc fxc.exe)
    if(_ax_fxc_path)
        set(${out_var} "${_ax_fxc_path}" PARENT_SCOPE)
        return()
    endif()

    if(DEFINED ENV{WindowsSdkVerBinPath})
        file(GLOB _ax_sdk_fxc "$ENV{WindowsSdkVerBinPath}/x64/fxc.exe")
        if(_ax_sdk_fxc)
            list(GET _ax_sdk_fxc 0 _ax_first)
            set(${out_var} "${_ax_first}" PARENT_SCOPE)
            return()
        endif()
    endif()

    # Windows Kits 版本目录按自然序取最高
    file(GLOB _ax_kits "$ENV{ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/fxc.exe")
    if(NOT _ax_kits)
        file(GLOB _ax_kits "C:/Program Files (x86)/Windows Kits/10/bin/*/x64/fxc.exe")
    endif()
    if(_ax_kits)
        list(SORT _ax_kits COMPARE NATURAL ORDER DESCENDING)
        list(GET _ax_kits 0 _ax_first)
        set(${out_var} "${_ax_first}" PARENT_SCOPE)
        return()
    endif()

    message(FATAL_ERROR
        "未找到 fxc.exe。请安装 Windows SDK（含 DirectX 着色器编译器），"
        "或将 fxc.exe 加入 PATH / 通过 -DAX_FXC_EXECUTABLE=<path> 指定。")
endfunction()

function(ax_embed_shaders target)
    _ax_find_fxc(_ax_fxc)
    get_filename_component(_ax_fxc "${_ax_fxc}" ABSOLUTE)

    set(_ax_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(_ax_hlsl_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders")
    file(MAKE_DIRECTORY "${_ax_gen_dir}")

    set(_ax_hex_script "${_AX_EMBED_SHADERS_DIR}/HexToCpp.cmake")
    set(_ax_bc_inl "${_ax_gen_dir}/EmbeddedShaderBytecode.inl")
    set(_ax_src_inl "${_ax_gen_dir}/EmbeddedShaderSources.inl")

    set(_ax_cso_files "")
    set(_ax_hlsl_files "")
    set(_ax_bc_names "")
    set(_ax_src_names "")

    # 单个 shader：hlsl 文件名 / 入口 / profile / cso 基础名 / DXBC 数组名 / 源码变量名
    macro(_ax_embed_one hlsl entry profile stem array srcvar)
        set(_ax_cso "${_ax_gen_dir}/${stem}.cso")
        add_custom_command(
            OUTPUT "${_ax_cso}"
            COMMAND "${_ax_fxc}" /nologo /T ${profile} /E ${entry}
                    /Fo "${_ax_cso}" "${_ax_hlsl_dir}/${hlsl}"
            DEPENDS "${_ax_hlsl_dir}/${hlsl}"
            COMMENT "fxc ${hlsl} (${entry}, ${profile})"
            VERBATIM
        )
        list(APPEND _ax_cso_files "${_ax_cso}")
        list(APPEND _ax_hlsl_files "${_ax_hlsl_dir}/${hlsl}")
        list(APPEND _ax_bc_names "${array}")
        list(APPEND _ax_src_names "${srcvar}")
    endmacro()

    _ax_embed_one(BlinnPhong.vs.hlsl VS_main vs_5_0 BlinnPhongVS   kBlinnPhongVS kBlinnPhongVSSource)
    _ax_embed_one(BlinnPhong.ps.hlsl PS_main ps_5_0 BlinnPhongPS   kBlinnPhongPS kBlinnPhongPSSource)
    _ax_embed_one(Outline.vs.hlsl    VS_main vs_5_0 OutlineVS      kOutlineVS    kOutlineVSSource)
    _ax_embed_one(Outline.ps.hlsl    PS_main ps_5_0 OutlinePS      kOutlinePS    kOutlinePSSource)

    add_custom_command(
        OUTPUT "${_ax_bc_inl}" "${_ax_src_inl}"
        COMMAND ${CMAKE_COMMAND}
            -DMODE=bytecode
            "-DOUTPUT=${_ax_bc_inl}"
            "-DNAMES=${_ax_bc_names}"
            "-DFILES=${_ax_cso_files}"
            -P "${_ax_hex_script}"
        COMMAND ${CMAKE_COMMAND}
            -DMODE=source
            "-DOUTPUT=${_ax_src_inl}"
            "-DNAMES=${_ax_src_names}"
            "-DFILES=${_ax_hlsl_files}"
            -P "${_ax_hex_script}"
        DEPENDS ${_ax_cso_files} "${_ax_hex_script}"
        COMMENT "生成内嵌着色器 .inl（DXBC + 源码）"
        VERBATIM
    )

    target_sources(${target} PRIVATE "${_ax_bc_inl}" "${_ax_src_inl}")
    target_include_directories(${target} PRIVATE "${_ax_gen_dir}")
endfunction()
