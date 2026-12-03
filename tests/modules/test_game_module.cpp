#include "stringra/logic/ModuleApi.h"

#include <cstdlib>

namespace {

int gCreateCount = 0;
int gDestroyCount = 0;
int gUpdateCount = 0;
int gTransformApplied = 0;

struct Instance {
    const StringraHostApi* host = nullptr;
    uint64_t entity = 0;
};

void* CreateInstance(const StringraHostApi* host, uint64_t entity, const char* propertiesJson) {
    (void)propertiesJson;
    Instance* instance = static_cast<Instance*>(std::malloc(sizeof(Instance)));
    if (instance == nullptr) return nullptr;
    instance->host = host;
    instance->entity = entity;
    ++gCreateCount;
    if (host != nullptr && host->log != nullptr) {
        host->log(host->user, STRINGRA_LOG_INFO, "test module instance created");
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
        StringraTransform transform{};
        if (instance->host->getTransform(instance->host->user, instance->entity, &transform) == 1) {
            transform.position.x += 1.0f;
            if (instance->host->setTransform != nullptr) {
                instance->host->setTransform(instance->host->user, instance->entity, &transform);
            }
            ++gTransformApplied;
        }
    }
}

const StringraModuleDesc kDesc = {
#if defined(STRINGRA_TEST_BAD_ABI)
    999u,
#else
    STRINGRA_MODULE_ABI_VERSION,
#endif
    sizeof(StringraModuleDesc),
    "test_game_module",
    &CreateInstance,
    &DestroyInstance,
    &UpdateInstance,
};

} // namespace

extern "C" STRINGRA_MODULE_EXPORT const StringraModuleDesc* StringraGetModuleDesc() { return &kDesc; }

extern "C" STRINGRA_MODULE_EXPORT int StringraTestCreateCount() { return gCreateCount; }
extern "C" STRINGRA_MODULE_EXPORT int StringraTestDestroyCount() { return gDestroyCount; }
extern "C" STRINGRA_MODULE_EXPORT int StringraTestUpdateCount() { return gUpdateCount; }
extern "C" STRINGRA_MODULE_EXPORT int StringraTestTransformApplied() { return gTransformApplied; }
