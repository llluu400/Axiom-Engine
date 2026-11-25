#pragma once

// 逻辑模块 C ABI（文档 02 §13.1）。只允许基础 C 类型与 POD，
// 字符串为临时 UTF-8，模块必须在 createInstance 内拷贝需要长期保存的内容。

#include <stdint.h>

#if defined(_WIN32)
#  define AX_MODULE_EXPORT __declspec(dllexport)
#else
#  define AX_MODULE_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define AX_MODULE_ABI_VERSION 1u

typedef struct AxVec3 {
    float x;
    float y;
    float z;
} AxVec3;

typedef struct AxTransform {
    AxVec3 position;
    float  rotation[4];  // x, y, z, w
    AxVec3 scale;
} AxTransform;

enum AxLogLevel {
    AX_LOG_TRACE = 0,
    AX_LOG_DEBUG = 1,
    AX_LOG_INFO  = 2,
    AX_LOG_WARN  = 3,
    AX_LOG_ERROR = 4,
};

// 宿主服务表。structSize 用于尺寸校验；新增字段只能追加到末尾。
typedef struct AxHostApi {
    uint32_t structSize;
    void*    user;

    void (*log)(void* user, int level, const char* message);

    int (*getTransform)(void* user, uint64_t entity, AxTransform* outTransform);
    int (*setTransform)(void* user, uint64_t entity, const AxTransform* transform);

    int (*isKeyDown)(void* user, int key);
    int (*playAudio)(void* user, uint64_t entity);
    void (*stopAudio)(void* user, uint64_t entity);

    uint64_t (*spawnEntity)(void* user, const char* name);
    int (*destroyEntity)(void* user, uint64_t entity);

    float (*getDeltaTime)(void* user);

    // M9：网络。逻辑模块只能通过宿主 API 收发消息，不直接链接网络库。
    // netSend: 客户端发往服务器 / 服务端广播；entity 为目标实体 UUID。
    //          返回 0 成功，<0 失败。
    // netReceive: 取出一条发往 entity 的消息；返回字节数，0 表示无消息；
    //             缓冲区不足时返回所需字节数且不弹出消息。
    // netIsConnected: 客户端已握手 / 服务端已监听时返回 1。
    // netIsServer: 当前进程为服务端返回 1。
    int32_t  (*netSend)(void* user, uint64_t entity, uint16_t messageId,
                        const void* data, uint32_t size);
    uint32_t (*netReceive)(void* user, uint64_t entity, uint16_t* outMessageId,
                           void* buffer, uint32_t capacity);
    int      (*netIsConnected)(void* user);
    int      (*netIsServer)(void* user);
} AxHostApi;

// 模块描述符：唯一导出符号 AxGetModuleDesc。
typedef struct AxModuleDesc {
    uint32_t abiVersion;
    uint32_t structSize;
    const char* name;

    void* (*createInstance)(const AxHostApi* host, uint64_t entity,
                            const char* propertiesJson);
    void (*destroyInstance)(void* instance);
    void (*updateInstance)(void* instance, float deltaSeconds);
} AxModuleDesc;

typedef const AxModuleDesc* (*AxGetModuleDescFn)(void);

#ifdef __cplusplus
} // extern "C"
#endif
