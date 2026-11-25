#include "ax/logic/ModuleApi.h"

#include <cstdlib>

namespace {

int gCreateCount = 0;
int gDestroyCount = 0;
int gUpdateCount = 0;
int gTransformApplied = 0;

struct Instance {
    const AxHostApi* host = nullptr;
    uint64_t entity = 0;
};

void* CreateInstance(const AxHostApi* host, uint64_t entity, const char* propertiesJson) {
    (void)propertiesJson;
    Instance* instance = static_cast<Instance*>(std::malloc(sizeof(Instance)));
    if (instance == nullptr) return nullptr;
    instance->host = host;
    instance->entity = entity;
    ++gCreateCount;
    if (host != nullptr && host->log != nullptr) {
        host->log(host->user, AX_LOG_INFO, "test module instance created");
    }
    return instance;
}

void DestroyInstance(void* opaque) {
    if (opaque == nullptr) return;
    std::free(opaque);
    ++gDestroyCount;
}

void UpdateInstance(void* opaque, float deltaSeconds) {
    (void)deltaSeconds;
    if (opaque == nullptr) return;
    Instance* instance = static_cast<Instance*>(opaque);
    ++gUpdateCount;
    if (instance->host != nullptr && instance->host->getTransform != nullptr) {
        AxTransform transform{};
        if (instance->host->getTransform(instance->host->user, instance->entity, &transform) == 1) {
            transform.position.x += 1.0f;
            if (instance->host->setTransform != nullptr) {
                instance->host->setTransform(instance->host->user, instance->entity, &transform);
            }
            ++gTransformApplied;
        }
    }
}

const AxModuleDesc kDesc = {
#if defined(AX_TEST_BAD_ABI)
    999u,
#else
    AX_MODULE_ABI_VERSION,
#endif
    sizeof(AxModuleDesc),
    "test_game_module",
    &CreateInstance,
    &DestroyInstance,
    &UpdateInstance,
};

} // namespace

extern "C" AX_MODULE_EXPORT const AxModuleDesc* AxGetModuleDesc() { return &kDesc; }

extern "C" AX_MODULE_EXPORT int AxTestCreateCount() { return gCreateCount; }
extern "C" AX_MODULE_EXPORT int AxTestDestroyCount() { return gDestroyCount; }
extern "C" AX_MODULE_EXPORT int AxTestUpdateCount() { return gUpdateCount; }
extern "C" AX_MODULE_EXPORT int AxTestTransformApplied() { return gTransformApplied; }
