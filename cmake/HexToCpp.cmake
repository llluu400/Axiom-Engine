# HexToCpp.cmake —— 纯 CMake 脚本：把字节码或 HLSL 文本转成 C++ 内嵌片段。
#
# 用法（script 模式）：
#   cmake -DMODE=bytecode|source -DOUTPUT=<out.inl> \
#         -DNAMES="kBlinnPhongVS|kBlinnPhongPS" \
#         -DFILES="<a.cso>|<b.cso>" -P HexToCpp.cmake
#
# MODE=bytecode：alignas(16) const unsigned char <NAME>[] = {0x44,0x58,...};
# MODE=source  ：inline constexpr const char* <NAME>Source = R"STRINGRA(<原文>)STRINGRA";
#
# NAMES/FILES 使用 '|' 分隔，避免 CMake 把 ';' 当作列表分隔符。

if(NOT DEFINED MODE OR NOT DEFINED OUTPUT OR NOT DEFINED NAMES OR NOT DEFINED FILES)
    message(FATAL_ERROR "HexToCpp: 需要 -DMODE、-DOUTPUT、-DNAMES、-DFILES")
endif()

string(REPLACE "|" ";" _names "${NAMES}")
string(REPLACE "|" ";" _files "${FILES}")

list(LENGTH _names _nameCount)
list(LENGTH _files _fileCount)
if(NOT _nameCount EQUAL _fileCount)
    message(FATAL_ERROR "HexToCpp: NAMES(${_nameCount}) 与 FILES(${_fileCount}) 数量不一致")
endif()

set(_content "// 本文件由 cmake/HexToCpp.cmake 自动生成，请勿手动编辑。\n\n")

if(MODE STREQUAL "bytecode")
    math(EXPR _lastIndex "${_nameCount} - 1")
    foreach(_index RANGE ${_lastIndex})
        list(GET _names ${_index} _name)
        list(GET _files ${_index} _file)
        if(NOT EXISTS "${_file}")
            message(FATAL_ERROR "HexToCpp: 字节码文件不存在: ${_file}")
        endif()

        file(READ "${_file}" _hex HEX)
        string(LENGTH "${_hex}" _hexLength)
        if(_hexLength EQUAL 0)
            message(FATAL_ERROR "HexToCpp: 字节码为空: ${_file}")
        endif()

        string(REGEX MATCHALL "([0-9a-f][0-9a-f])" _bytes "${_hex}")
        set(_body "")
        set(_column 0)
        foreach(_byte IN LISTS _bytes)
            if(_column EQUAL 0)
                string(APPEND _body "    ")
            endif()
            string(APPEND _body "0x${_byte},")
            math(EXPR _column "${_column} + 1")
            if(_column EQUAL 16)
                string(APPEND _body "\n")
                set(_column 0)
            endif()
        endforeach()
        if(NOT _column EQUAL 0)
            string(APPEND _body "\n")
        endif()

        string(APPEND _content
            "alignas(16) const unsigned char ${_name}[] = {\n${_body}};\n\n")
    endforeach()
elseif(MODE STREQUAL "source")
    math(EXPR _lastIndex "${_nameCount} - 1")
    foreach(_index RANGE ${_lastIndex})
        list(GET _names ${_index} _name)
        list(GET _files ${_index} _file)
        if(NOT EXISTS "${_file}")
            message(FATAL_ERROR "HexToCpp: 源码文件不存在: ${_file}")
        endif()

        file(READ "${_file}" _source)
        string(APPEND _content
            "inline constexpr const char* ${_name}Source = R\"STRINGRA(${_source})STRINGRA\";\n\n")
    endforeach()
else()
    message(FATAL_ERROR "HexToCpp: 未知 MODE: ${MODE}（期望 bytecode 或 source）")
endif()

get_filename_component(_outputDir "${OUTPUT}" DIRECTORY)
if(_outputDir)
    file(MAKE_DIRECTORY "${_outputDir}")
endif()
file(WRITE "${OUTPUT}" "${_content}")
