#pragma once

#include <string>

namespace stringra::scene {

// 逻辑模块引用（文档 02 §13）。moduleName 对应项目 modules 列表中的模块名；
// propertiesJson 原样传给模块 createInstance（模块负责拷贝）。
struct LogicModuleComponent {
    std::string moduleName      = "sample_game_module";
    std::string propertiesJson  = "{}";
    bool        enabled         = true;
};

} // namespace stringra::scene
