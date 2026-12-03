#pragma once

#include "stringra/core/Result.h"
#include "stringra/scene/World.h"

#include <nlohmann/json.hpp>

#include <string>

namespace stringra::scene {

// ---------------------------------------------------------------------------
// World ↔ nlohmann::json 转换（内存级）
// ---------------------------------------------------------------------------
Result<void> WorldToJSON(const World& world, nlohmann::json& out);
Result<void> WorldFromJSON(const nlohmann::json& in, World& out);

// ---------------------------------------------------------------------------
// M6：子树快照（追加式恢复，用于撤销/重做）。
// roots 为子树根实体 UUID；输出只包含这些根及其后代。
// EntitiesFromJSON 不清空世界，而是把快照中的实体追加到现有世界；
// 父引用优先在本快照内解析，其次在现有世界中解析。
// ---------------------------------------------------------------------------
Result<void> EntitiesToJSON(const World& world,
                            const std::vector<stringra::EntityId>& roots,
                            nlohmann::json& out);
Result<void> EntitiesFromJSON(const nlohmann::json& in, World& world,
                              std::vector<stringra::EntityId>* outRoots = nullptr);

// ---------------------------------------------------------------------------
// 文件级入口
// ---------------------------------------------------------------------------
Result<void> SaveScene(const World& world, std::string_view path);
Result<void> LoadScene(World& world, std::string_view path);

} // namespace stringra::scene
