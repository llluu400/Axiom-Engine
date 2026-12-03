#pragma once

#include "stringra/assets/AssetHandle.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>

namespace stringra::assets {

// 资源缓存基类（非模板，用于 type-index 容器）。
class IResourceCache {
public:
    virtual ~IResourceCache() = default;
    virtual void UnloadAll() = 0;
    virtual std::size_t Size() const = 0;
};

// 类型安全的资源缓存。T 必须可缺省构造（空资源作加载失败返回）。
template <typename T>
class ResourceCache : public IResourceCache {
public:
    T* Get(stringra::EntityId uuid) {
        auto it = items_.find(uuid);
        return it != items_.end() ? &it->second : nullptr;
    }

    const T* Get(stringra::EntityId uuid) const {
        auto it = items_.find(uuid);
        return it != items_.end() ? &it->second : nullptr;
    }

    T& Emplace(stringra::EntityId uuid, T value) {
        items_[uuid] = std::move(value);
        return items_[uuid];
    }

    void Erase(stringra::EntityId uuid) { items_.erase(uuid); }
    void UnloadAll() override { items_.clear(); }
    std::size_t Size() const override { return items_.size(); }

private:
    std::unordered_map<stringra::EntityId, T> items_;
};

// 全局 ResourceManager（单例，M0 不变量 P-04 例外——和 Log 类似，受控单例）。
class ResourceManager {
public:
    static ResourceManager& Instance();

    // 注册/查询类型缓存。stringra_assets 内部用，外部模块通过 Get<T>() 用。
    template <typename T>
    ResourceCache<T>& Cache() {
        auto key = std::type_index(typeid(T));
        auto it = caches_.find(key);
        if (it == caches_.end()) {
            auto cache = std::make_unique<ResourceCache<T>>();
            auto& ref  = *cache;
            caches_[key] = std::move(cache);
            return ref;
        }
        return static_cast<ResourceCache<T>&>(*it->second);
    }

    template <typename T>
    T* Get(stringra::EntityId uuid) { return Cache<T>().Get(uuid); }

    template <typename T>
    const T* Get(stringra::EntityId uuid) const {
        auto it = caches_.find(std::type_index(typeid(T)));
        if (it == caches_.end()) return nullptr;
        return static_cast<const ResourceCache<T>&>(*it->second).Get(uuid);
    }

    template <typename T>
    T& Set(stringra::EntityId uuid, T value) { return Cache<T>().Emplace(uuid, std::move(value)); }

    void UnloadAll();

private:
    ResourceManager() = default;
    std::unordered_map<std::type_index, std::unique_ptr<IResourceCache>> caches_;
};

} // namespace stringra::assets
