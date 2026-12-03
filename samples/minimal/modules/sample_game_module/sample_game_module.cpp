#include "stringra/logic/ModuleApi.h"

#include <cmath>
#include <cstdlib>

namespace {

struct Instance {
    const StringraHostApi* host = nullptr;
    uint64_t         entity = 0;
    float            time = 0.0f;
    StringraVec3           basePosition{0.0f, 0.0f, 0.0f};
    float            radius = 1.0f;
};

// 极简属性解析：只支持 {"radius": 1.5} 这类单字段，避免引入 JSON 依赖。
float ParseRadius(const char* json) {
    if (json == nullptr) return 1.0f;
    const char* found = json;
    while (*found != '\0' && *found != ':') ++found;
    if (*found == '\0') return 1.0f;
    const float value = static_cast<float>(std::atof(found + 1));
    return value > 0.0f ? value : 1.0f;
}

void* CreateInstance(const StringraHostApi* host, uint64_t entity, const char* propertiesJson) {
    Instance* instance = static_cast<Instance*>(std::malloc(sizeof(Instance)));
    if (instance == nullptr) return nullptr;
    instance->host = host;
    instance->entity = entity;
    instance->radius = ParseRadius(propertiesJson);

    if (host != nullptr && host->getTransform != nullptr) {
        StringraTransform transform{};
        if (host->getTransform(host->user, entity, &transform) == 1) {
            instance->basePosition = transform.position;
        }
    }
    if (host != nullptr && host->log != nullptr) {
        host->log(host->user, STRINGRA_LOG_INFO, "sample_game_module instance created");
    }
    return instance;
}

void DestroyInstance(void* opaque) {
    std::free(opaque);
}

void UpdateInstance(void* opaque, float deltaSeconds) {
    if (opaque == nullptr) return;
    Instance* instance = static_cast<Instance*>(opaque);
    if (instance->host == nullptr) return;

    instance->time += deltaSeconds;
    if (instance->host->getTransform == nullptr ||
        instance->host->setTransform == nullptr) {
        return;
    }

    StringraTransform transform{};
    if (instance->host->getTransform(instance->host->user, instance->entity,
                                     &transform) != 1) {
        return;
    }
    // 在 XZ 平面绕出生点做圆周运动（逻辑系统驱动 Transform）。
    transform.position.x = instance->basePosition.x +
                           std::sin(instance->time) * instance->radius;
    transform.position.z = instance->basePosition.z +
                           std::cos(instance->time) * instance->radius;
    instance->host->setTransform(instance->host->user, instance->entity, &transform);
}

const StringraModuleDesc kDesc = {
    STRINGRA_MODULE_ABI_VERSION,
    sizeof(StringraModuleDesc),
    "sample_game_module",
    &CreateInstance,
    &DestroyInstance,
    &UpdateInstance,
};

} // namespace

extern "C" STRINGRA_MODULE_EXPORT const StringraModuleDesc* StringraGetModuleDesc() {
    return &kDesc;
}
