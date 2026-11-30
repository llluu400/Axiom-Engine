# 纯 CMake 脚本：把二进制 .cso / 文本 .hlsl 转成 C++ 内嵌声明。
# 通过 -D 传参，由 cmake/EmbedShaders.cmake 在构建期调用。
#
# 用法：
#   cmake -DMODE=bytecode -DOUTPUT=<inl> \
#         -DNAMES="kA;kB" -DFILES="a.cso;b.cso" -P HexToCpp.cmake
#   cmake -DMODE=source -DOUTPUT=<inl> \
#         -DNAMES="kASource;kBSource" -DFILES="a.hlsl;b.hlsl" -P HexToCpp.cmake

if(NOT DEFINED MODE OR NOT DEFINED OUTPUT OR NOT DEFINED NAMES OR NOT DEFINED FILES)
    message(FATAL_ERROR "HexToCpp: 需要 -DMODE / -DOUTPUT / -DNAMES / -DFILES")
endif()

set(_content "")
list(LENGTH NAMES _count)
list(LENGTH FILES _file_count)
if(NOT _count EQUAL _file_count)
    message(FATAL_ERROR "HexToCpp: NAMES(${_count}) 与 FILES(${_file_count}) 数量不一致")
endif()

set(_idx 0)
while(_idx LESS _count)
    list(GET NAMES ${_idx} _name)
    list(GET FILES ${_idx} _file)

    if(MODE STREQUAL "bytecode")
        file(READ "${_file}" _hex HEX)
        string(TOLOWER "${_hex}" _hex)
        string(REGEX MATCHALL ".." _bytes "${_hex}")
        list(TRANSFORM _bytes PREPEND "0x")
        # 每行 16 字节：避免单行过长导致 MSVC 行长度/编译性能问题。
        list(LENGTH _bytes _byte_count)
        string(APPEND _content "alignas(16) const unsigned char ${_name}[] = {\n")
        set(_start 0)
        while(_start LESS _byte_count)
            math(EXPR _end "${_start} + 16")
            if(_end GREATER _byte_count)
                set(_end ${_byte_count})
            endif()
            math(EXPR _span "${_end} - ${_start}")
            list(SUBLIST _bytes ${_start} ${_span} _chunk)
            string(REPLACE ";" ", " _chunk_text "${_chunk}")
            string(APPEND _content "    ${_chunk_text},\n")
            set(_start ${_end})
        endwhile()
        string(APPEND _content "};\n")
    elseif(MODE STREQUAL "source")
        file(READ "${_file}" _src)
        string(APPEND _content
            "inline constexpr const char* ${_name} = R\"AXSHADER(${_src})AXSHADER\";\n")
    else()
        message(FATAL_ERROR "HexToCpp: 未知 MODE='${MODE}'")
    endif()

    math(EXPR _idx "${_idx} + 1")
endwhile()

file(WRITE "${OUTPUT}" "${_content}")
