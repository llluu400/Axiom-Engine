add_library(ax_math INTERFACE)

target_include_directories(ax_math INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(ax_math INTERFACE glm::glm)
target_compile_features(ax_math INTERFACE cxx_std_20)

# 注意：INTERFACE 目标无法使用 ax_apply_warnings 的 PRIVATE 选项；
# 数学头文件以 inline 实现为主，警告由使用方目标的编译选项覆盖。
