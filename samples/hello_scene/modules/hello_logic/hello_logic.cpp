#include "stringra/logic/ModuleApi.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

struct Instance {
    const StringraHostApi* host = nullptr;
    uint64_t         entity = 0;
    float            time = 0.0f;
    float            radius = 1.0f;
    float            speed = 1.0f;
    StringraVec3           origin{0.0f, 0.0f, 0.0f};
};

// 极简属性解析：只读取 {"radius": 2.0, "speed": 1.0} 中的数值字段。
float ParseFloat(const char* json, const char* key, float fallback) {
    if (json == nullptr || key == nullptr) return fallback;
    const char* found = std::strstr(json, key);
    if (found == nullptr) return fallback;
    const char* colon = std::strchr(found, ':');
    if (colon == nullptr) return fallback;
    return static_cast<float>(std::atof(colon + 1));
}

void* CreateInstance(const StringraHostApi* host, uint64_t entity, const char* propertiesJson) {
    Instance* instance = static_cast<Instance*>(std::malloc(sizeof(Instance)));
    if (instance == nullptr) return nullptr;
    instance->host = host;
    instance->entity = entity;
    instance->radius = ParseFloat(propertiesJson, "radius", 2.0f);
    instance->speed = ParseFloat(propertiesJson, "speed", 1.0f);

    if (host != nullptr && host->getTransform != nullptr) {
        StringraTransform transform{};
        if (host->getTransform(host->user, entity, &transform) == 1) {
            instance->origin = transform.position;
        }
    }
    if (host != nullptr && host->log != nullptr) {
        host->log(host->user, STRINGRA_LOG_INFO, "hello_logic instance created");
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
    if (instance->host->getTransform == nullptr ||
        instance->host->setTransform == nullptr) {
        return;
    }

    instance->time += deltaSeconds * instance->speed;

    StringraTransform transform{};
    if (instance->host->getTransform(instance->host->user, instance->entity,
                                     &transform) != 1) {
        return;
    }

    // 绕出生点做圆周运动 + 绕 Y 轴自转，用于演示宿主 Transform 读写。
    transform.position.x = instance->origin.x + std::sin(instance->time) * instance->radius;
    transform.position.z = instance->origin.z + std::cos(instance->time) * instance->radius;

    const float halfAngle = instance->time * 0.5f;
    transform.rotation[0] = 0.0f;
    transform.rotation[1] = std::sin(halfAngle);
    transform.rotation[2] = 0.0f;
    transform.rotation[3] = std::cos(halfAngle);

    instance->host->setTransform(instance->host->user, instance->entity, &transform);
}

const StringraModuleDesc kDesc = {
    STRINGRA_MODULE_ABI_VERSION,
    sizeof(StringraModuleDesc),
    "hello_logic",
    &CreateInstance,
    &DestroyInstance,
    &UpdateInstance,
};

} // namespace

extern "C" STRINGRA_MODULE_EXPORT const StringraModuleDesc* StringraGetModuleDesc() {
    return &kDesc;
}
