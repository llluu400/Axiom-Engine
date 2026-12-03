#include "stringra/assets/ResourceManager.h"

namespace stringra::assets {

ResourceManager& ResourceManager::Instance() {
    static ResourceManager instance;
    return instance;
}

void ResourceManager::UnloadAll() {
    for (auto& [key, cache] : caches_) {
        cache->UnloadAll();
    }
}

} // namespace stringra::assets
