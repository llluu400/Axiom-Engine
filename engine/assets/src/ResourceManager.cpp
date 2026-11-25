#include "ax/assets/ResourceManager.h"

namespace ax::assets {

ResourceManager& ResourceManager::Instance() {
    static ResourceManager instance;
    return instance;
}

void ResourceManager::UnloadAll() {
    for (auto& [key, cache] : caches_) {
        cache->UnloadAll();
    }
}

} // namespace ax::assets
