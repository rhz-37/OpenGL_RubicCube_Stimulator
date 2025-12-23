#define _USE_MATH_DEFINES
#include <math.h>
#include "core.h"
#include <linmath.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <ctype.h>

void vec3_normalize(vec3 r, const vec3 v) {
    float len = vec3_len(v);
    if (len > 1e-6f) {
        r[0] = v[0] / len;
        r[1] = v[1] / len;
        r[2] = v[2] / len;
    }
    else {
        r[0] = r[1] = r[2] = 0.0f;
    }
}

float vec3_dot(const vec3 a, const vec3 b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void vec3_cross(vec3 r, const vec3 a, const vec3 b) {
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
}

void vec3_copy(vec3 r, const vec3 v) {
    r[0] = v[0];
    r[1] = v[1];
    r[2] = v[2];
}


// 常量定义
static const char FACE_ORDER[6] = { 'U', 'R', 'F', 'D', 'L', 'B' };

// 动画状态结构体（内部使用）
typedef struct {
    bool active;
    float speedDeg;
    vec3f axis;           // linmath的vec3
    int layer;
    float targetAngle;
    float currentAngle;
} Animation;

// 贴纸结构体（内部使用）
typedef struct {
    vec3f color;          // linmath的vec3（float[3]）
    ivec3i cubePos;       // 整数三维向量（全局定义）
    ivec3i normal;        // 整数三维向量（全局定义）
    mat4x4f baseModel;    // linmath的mat4x4（float[4][4]）
} Sticker;

// 核心状态结构体（完整定义）
typedef struct Core{
    float cubieSize;
    float gap;
    float spacing;
    Animation anim;       // 动画状态
    Sticker* stickers;    // 贴纸数组
    size_t stickerCount;  // 贴纸数量
    char** moveQueue;     // 指令队列
    size_t queueSize;     // 队列当前长度
    size_t queueCapacity; // 队列容量
} Core;

// 内部函数声明
static void rebuildBaseModel(Core* core, Sticker* s);
static void faceToColor(char face, vec3f color);
static bool parseMove(const char* move, char* face, int* amount, bool* prime);
static void applyRotationDiscrete(Core* core, const vec3f* axis, int layer, float angleDeg);
static void quat_from_axis_angle(quat q, float angle, const vec3f axis);
static void vec3_rotate(vec3f out, const vec3f v, const quat q);

// 初始化核心
Core* Core_create(float cubieSize, float gap, float animSpeedDegPerSec) {
    Core* core = (Core*)malloc(sizeof(Core));
    if (!core) return NULL;

    // 初始化核心参数
    core->cubieSize = cubieSize;
    core->gap = gap;
    core->spacing = cubieSize + gap;
    core->anim.active = false;
    core->anim.speedDeg = animSpeedDegPerSec;
    core->stickers = NULL;
    core->stickerCount = 0;
    core->moveQueue = NULL;
    core->queueSize = 0;
    core->queueCapacity = 0;

    // 初始化54个贴纸（固定大小）
    core->stickerCount = 54;
    core->stickers = (Sticker*)malloc(54 * sizeof(Sticker));
    if (!core->stickers) {
        free(core);
        return NULL;
    }

    // 构建初始贴纸
    for (int fi = 0; fi < 6; ++fi) {
        char face = FACE_ORDER[fi];
        ivec3i normal = { 0, 0, 0 }; // 确保此处声明了normal
        int fixCoord = 0;

        // 设置面的法线和固定坐标
        if (face == 'U') { normal = (ivec3i){ 0, 1, 0 }; fixCoord = 1; }
        else if (face == 'D') { normal = (ivec3i){ 0, -1, 0 }; fixCoord = -1; }
        else if (face == 'F') { normal = (ivec3i){ 0, 0, 1 }; fixCoord = 1; }
        else if (face == 'B') { normal = (ivec3i){ 0, 0, -1 }; fixCoord = -1; }
        else if (face == 'R') { normal = (ivec3i){ 1, 0, 0 }; fixCoord = 1; }
        else if (face == 'L') { normal = (ivec3i){ -1, 0, 0 }; fixCoord = -1; }

        int idx = fi * 9;
        for (int a = -1; a <= 1; ++a) {
            for (int b = -1; b <= 1; ++b) {
                Sticker s;
                faceToColor(face, s.color);  // 设置贴纸颜色
                s.normal = normal;           // 设置贴纸法线

                // 设置贴纸的cubePos
                if (face == 'U' || face == 'D') {
                    s.cubePos = (ivec3i){ a, fixCoord, -b };
                }
                else if (face == 'F' || face == 'B') {
                    s.cubePos = (ivec3i){ a, -b, fixCoord };
                }
                else {
                    s.cubePos = (ivec3i){ fixCoord, -b, a };
                }

                rebuildBaseModel(core, &s);  // 构建贴纸模型矩阵
                core->stickers[idx++] = s;   // 存入核心的贴纸数组
            }
        }
    }

    return core;
}

// 释放核心资源
void Core_destroy(Core* core) {
    if (!core) return;

    // 释放贴纸数组
    if (core->stickers) {
        free(core->stickers);
        core->stickers = NULL;
    }

    // 释放指令队列
    if (core->moveQueue) {
        for (size_t i = 0; i < core->queueSize; ++i) {
            free(core->moveQueue[i]);  // 逐个释放队列元素
        }
        free(core->moveQueue);
        core->moveQueue = NULL;
    }

    // 释放核心本身
    free(core);
}

// 重建贴纸基础模型矩阵
static void rebuildBaseModel(Core* core, Sticker* s) {
    // 计算贴纸的世界位置
    vec3f pos;
    pos[0] = (float)s->cubePos.x * core->spacing;
    pos[1] = (float)s->cubePos.y * core->spacing;
    pos[2] = (float)s->cubePos.z * core->spacing;

    // 偏移贴纸位置（避免与其他块重叠）
    float offset = 0.5f * core->cubieSize + 0.001f;
    pos[0] += (float)s->normal.x * offset;
    pos[1] += (float)s->normal.y * offset;
    pos[2] += (float)s->normal.z * offset;

    // 计算旋转四元数（使贴纸法线对齐z轴）
    vec3f zDir = { 0.0f, 0.0f, 1.0f };
    vec3f n = { (float)s->normal.x, (float)s->normal.y, (float)s->normal.z };
    vec3_normalize(n, n);

    quat q;
    quat_identity(q);

    vec3f cross;
    vec3_cross(cross, zDir, n);
    if (vec3_len(cross) < 1e-4f) {
        // 法线与z轴平行，直接设置旋转
        if (vec3_dot(zDir, n) > 0.0f) {
            quat_identity(q);
        }
        else {
            vec3f axis = { 0.0f, 1.0f, 0.0f };
            quat_from_axis_angle(q, (float)M_PI, axis);
        }
    }
    else {
        // 法线与z轴不平行，计算旋转角
        float angle = acosf(fmaxf(fminf(vec3_dot(zDir, n), 1.0f), -1.0f));
        vec3f axis;
        vec3_cross(axis, zDir, n);
        vec3_normalize(axis, axis);
        quat_from_axis_angle(q, angle, axis);
    }

    // 构建模型矩阵：平移 * 旋转 * 缩放
    mat4x4f T, R, S, temp;
    mat4x4_translate(T, pos[0], pos[1], pos[2]);
    mat4x4_from_quat(R, q);
    mat4x4_identity(S);
    mat4x4_scale_aniso(S, S,
        core->cubieSize * 0.92f,
        core->cubieSize * 0.92f,
        core->cubieSize * 0.92f);

    mat4x4_mul(temp, T, R);
    mat4x4_mul(s->baseModel, temp, S);
}

// 面部到颜色的映射（传参输出）
static void faceToColor(char face, vec3f color) {
    switch (face) {
    case 'U': color[0] = 1.0f; color[1] = 1.0f; color[2] = 1.0f; break;
    case 'D': color[0] = 1.0f; color[1] = 1.0f; color[2] = 0.0f; break;
    case 'F': color[0] = 0.8f; color[1] = 0.05f; color[2] = 0.05f; break;
    case 'B': color[0] = 1.0f; color[1] = 0.5f; color[2] = 0.0f; break;
    case 'R': color[0] = 0.05f; color[1] = 0.7f; color[2] = 0.05f; break;
    case 'L': color[0] = 0.05f; color[1] = 0.15f; color[2] = 0.9f; break;
    default: color[0] = 0.2f; color[1] = 0.2f; color[2] = 0.2f; break;
    }
}

// 逐帧更新魔方状态
void Core_update(Core* core, float deltaSeconds) {
    if (!core) return;

    if (core->anim.active) {
        // 计算帧内旋转步长
        float step = core->anim.speedDeg * deltaSeconds;
        float remaining = fabsf(core->anim.targetAngle - core->anim.currentAngle);
        float take = fminf(step, remaining);

        // 更新当前旋转角度
        core->anim.currentAngle += (core->anim.targetAngle >= 0.0f ? 1.0f : -1.0f) * take;

        // 旋转完成，应用离散旋转
        if (fabsf(fabsf(core->anim.currentAngle) - fabsf(core->anim.targetAngle)) < 1e-3f) {
            applyRotationDiscrete(core, &core->anim.axis, core->anim.layer, core->anim.targetAngle);
            core->anim.active = false;
            core->anim.currentAngle = 0.0f;

            // 处理下一个队列指令
            if (core->queueSize > 0) {
                char* move = core->moveQueue[0];
                memmove(&core->moveQueue[0], &core->moveQueue[1], (core->queueSize - 1) * sizeof(char*));
                core->queueSize--;

                char face;
                int amount;
                bool prime;
                if (parseMove(move, &face, &amount, &prime)) {
                    vec3f axis = { 0, 0, 0 };
                    int layer = 0;

                    // 设置旋转轴和层
                    if (face == 'U') { axis[1] = 1; layer = 1; }
                    else if (face == 'D') { axis[1] = 1; layer = -1; }
                    else if (face == 'F') { axis[2] = 1; layer = 1; }
                    else if (face == 'B') { axis[2] = 1; layer = -1; }
                    else if (face == 'R') { axis[0] = 1; layer = 1; }
                    else if (face == 'L') { axis[0] = 1; layer = -1; }

                    // 计算目标旋转角度
                    float angle = 90.0f * amount;
                    if (prime) angle = -angle;
                    if (amount == 2) angle = 180.0f;

                    // 启动新动画
                    core->anim.active = true;
                    vec3_copy(core->anim.axis, axis);
                    core->anim.layer = layer;
                    core->anim.targetAngle = angle;
                }
                free(move);
            }
        }
    }
    else if (core->queueSize > 0) {
        // 队列非空且无动画，启动第一个指令
        char* move = core->moveQueue[0];
        memmove(&core->moveQueue[0], &core->moveQueue[1], (core->queueSize - 1) * sizeof(char*));
        core->queueSize--;

        char face;
        int amount;
        bool prime;
        if (parseMove(move, &face, &amount, &prime)) {
            vec3f axis = { 0, 0, 0 };
            int layer = 0;

            // 设置旋转轴和层
            if (face == 'U') { axis[1] = 1; layer = 1; }
            else if (face == 'D') { axis[1] = 1; layer = -1; }
            else if (face == 'F') { axis[2] = 1; layer = 1; }
            else if (face == 'B') { axis[2] = 1; layer = -1; }
            else if (face == 'R') { axis[0] = 1; layer = 1; }
            else if (face == 'L') { axis[0] = 1; layer = -1; }

            // 计算目标旋转角度
            float angle = 90.0f * amount;
            if (prime) angle = -angle;
            if (amount == 2) angle = 180.0f;

            // 启动动画
            core->anim.active = true;
            vec3_copy(core->anim.axis, axis);
            core->anim.layer = layer;
            core->anim.targetAngle = angle;
            core->anim.currentAngle = 0.0f;
        }
        free(move);
    }
}

// 将旋转指令加入队列
bool Core_queueMove(Core* core, const char* move) {
    if (!core || !move) return false;

    char face;
    int amount;
    bool prime;
    if (!parseMove(move, &face, &amount, &prime)) return false;

    // 扩容队列
    if (core->queueSize >= core->queueCapacity) {
        size_t newCapacity = core->queueCapacity == 0 ? 4 : core->queueCapacity * 2;
        char** newQueue = (char**)realloc(core->moveQueue, newCapacity * sizeof(char*));
        if (!newQueue) return false;
        core->moveQueue = newQueue;
        core->queueCapacity = newCapacity;
    }

    // 复制指令到队列
    core->moveQueue[core->queueSize] = (char*)malloc(strlen(move) + 1);
    if (!core->moveQueue[core->queueSize]) return false;
    strcpy(core->moveQueue[core->queueSize], move);
    core->queueSize++;

    return true;
}

// 立即执行旋转指令（清空队列）
bool Core_startMoveImmediate(Core* core, const char* move) {
    if (!core) return false;

    // 清空现有队列
    if (core->moveQueue) {
        for (size_t i = 0; i < core->queueSize; ++i) {
            free(core->moveQueue[i]);
        }
        core->queueSize = 0;
    }

    char face;
    int amount;
    bool prime;
    if (!parseMove(move, &face, &amount, &prime)) return false;

    vec3f axis = { 0, 0, 0 };
    int layer = 0;

    // 设置旋转轴和层
    if (face == 'U') { axis[1] = 1; layer = 1; }
    else if (face == 'D') { axis[1] = 1; layer = -1; }
    else if (face == 'F') { axis[2] = 1; layer = 1; }
    else if (face == 'B') { axis[2] = 1; layer = -1; }
    else if (face == 'R') { axis[0] = 1; layer = 1; }
    else if (face == 'L') { axis[0] = 1; layer = -1; }

    // 计算目标旋转角度
    float angle = 90.0f * amount;
    if (prime) angle = -angle;
    if (amount == 2) angle = 180.0f;

    // 启动动画
    core->anim.active = true;
    vec3_copy(core->anim.axis, axis);
    core->anim.layer = layer;
    core->anim.targetAngle = angle;
    core->anim.currentAngle = 0.0f;

    return true;
}

// 解析旋转指令
static bool parseMove(const char* move, char* face, int* amount, bool* prime) {
    if (!move || !face || !amount || !prime) return false;
    if (move[0] == '\0') return false;

    // 去除空格
    char s[16];
    size_t len = 0;
    for (size_t i = 0; move[i] != '\0' && len < 15; ++i) {
        if (!isspace((unsigned char)move[i])) {
            s[len++] = move[i];
        }
    }
    s[len] = '\0';

    // 解析面
    *face = toupper(s[0]);
    if (strchr("UDLRFB", *face) == NULL) return false;

    // 解析旋转次数和方向
    *amount = 1;
    *prime = false;
    if (len >= 2) {
        if (s[1] == '2') {
            *amount = 2;
        }
        else if (s[1] == '\'') {
            *prime = true;
        }
    }

    return true;
}

// 应用离散旋转（旋转完成后更新贴纸状态）
static void applyRotationDiscrete(Core* core, const vec3f* axis, int layer, float angleDeg) {
    if (!core || !axis) return;

    // 计算旋转四元数
    vec3f a;
    vec3_copy(a, *axis);
    vec3_normalize(a, a);
    float rad = (float)(angleDeg * M_PI / 180.0);
    quat q;
    quat_from_axis_angle(q, rad, a);

    // 遍历所有贴纸，更新旋转后的位置和法线
    for (size_t i = 0; i < core->stickerCount; ++i) {
        Sticker* s = &core->stickers[i];
        int coord = 0;

        // 判断贴纸是否在旋转层
        if (fabsf(axis[0][0]) > 0.5f) {
            coord = s->cubePos.x;
        }
        else if (fabsf(axis[0][1]) > 0.5f) {
            coord = s->cubePos.y;
        }
        else {
            coord = s->cubePos.z;
        }

        if (coord != layer) continue;

        // 旋转cubePos
        vec3f p = { (float)s->cubePos.x, (float)s->cubePos.y, (float)s->cubePos.z };
        vec3f p2;
        vec3_rotate(p2, p, q);
        s->cubePos = (ivec3i){
            (int)roundf(p2[0]),
            (int)roundf(p2[1]),
            (int)roundf(p2[2])
        };

        // 旋转法线
        vec3f n = { (float)s->normal.x, (float)s->normal.y, (float)s->normal.z };
        vec3f n2;
        vec3_rotate(n2, n, q);
        s->normal = (ivec3i){
            (int)roundf(n2[0]),
            (int)roundf(n2[1]),
            (int)roundf(n2[2])
        };
    }

    // 重建所有贴纸的模型矩阵
    for (size_t i = 0; i < core->stickerCount; ++i) {
        rebuildBaseModel(core, &core->stickers[i]);
    }
}

// 获取所有贴纸的模型矩阵
void Core_getStickerModelMatrices(Core* core, mat4x4f* outMats, size_t maxCount) {
    if (!core || !outMats || maxCount < core->stickerCount) return;

    bool anim = core->anim.active;
    quat q_anim;
    quat_identity(q_anim);
    vec3f axisCenter = { 0, 0, 0 };

    // 计算动画中的旋转矩阵
    if (anim) {
        float rad = (float)(core->anim.currentAngle * M_PI / 180.0);
        vec3f a;
        vec3_copy(a, core->anim.axis);
        vec3_normalize(a, a);
        quat_from_axis_angle(q_anim, rad, a);
        axisCenter[0] = a[0] * (float)core->anim.layer * core->spacing;
        axisCenter[1] = a[1] * (float)core->anim.layer * core->spacing;
        axisCenter[2] = a[2] * (float)core->anim.layer * core->spacing;
    }

    // 生成每个贴纸的模型矩阵
    for (size_t i = 0; i < core->stickerCount; ++i) {
        const Sticker* s = &core->stickers[i];
        if (!anim) {
            mat4x4_dup(outMats[i], s->baseModel);
            continue;
        }

        // 判断贴纸是否在动画层
        int coord = 0;
        if (fabsf(core->anim.axis[0]) > 0.5f) {
            coord = s->cubePos.x;
        }
        else if (fabsf(core->anim.axis[1]) > 0.5f) {
            coord = s->cubePos.y;
        }
        else {
            coord = s->cubePos.z;
        }

        if (coord != core->anim.layer) {
            mat4x4_dup(outMats[i], s->baseModel);
        }
        else {
            // 动画层贴纸：应用旋转矩阵
            mat4x4f T1, R, T2, temp;
            mat4x4_translate(T1, axisCenter[0], axisCenter[1], axisCenter[2]);
            mat4x4_from_quat(R, q_anim);
            mat4x4_translate(T2, -axisCenter[0], -axisCenter[1], -axisCenter[2]);

            mat4x4_mul(temp, T1, R);
            mat4x4_mul(outMats[i], temp, T2);
            mat4x4_mul(outMats[i], outMats[i], s->baseModel);
        }
    }
}

// 获取所有贴纸的颜色
void Core_getStickerColors(Core* core, vec3f* outColors, size_t maxCount) {
    if (!core || !outColors || maxCount < core->stickerCount) return;
    for (size_t i = 0; i < core->stickerCount; ++i) {
        vec3_copy(outColors[i], core->stickers[i].color);
    }
}

// 检查魔方是否正在动画中
bool Core_isAnimating(Core* core) {
    return core ? core->anim.active : false;
}

// 清空旋转指令队列
void Core_clearQueue(Core* core) {
    if (!core) return;
    if (core->moveQueue) {
        for (size_t i = 0; i < core->queueSize; ++i) {
            free(core->moveQueue[i]);
        }
        core->queueSize = 0;
    }
}

// 辅助函数：从轴角创建四元数
static void quat_from_axis_angle(quat q, float angle, const vec3f axis) {
    float half_angle = angle * 0.5f;
    float sin_half = sinf(half_angle);
    q[0] = cosf(half_angle);
    q[1] = axis[0] * sin_half;
    q[2] = axis[1] * sin_half;
    q[3] = axis[2] * sin_half;
}

// 辅助函数：用四元数旋转向量
static void vec3_rotate(vec3f out, const vec3f v, const quat q) {
    quat q_conj = { q[0], -q[1], -q[2], -q[3] };
    quat temp, result;

    // temp = q * v
    temp[0] = -q[1] * v[0] - q[2] * v[1] - q[3] * v[2];
    temp[1] = q[0] * v[0] + q[2] * v[2] - q[3] * v[1];
    temp[2] = q[0] * v[1] - q[1] * v[2] + q[3] * v[0];
    temp[3] = q[0] * v[2] + q[1] * v[1] - q[2] * v[0];

    // result = temp * q_conj
    result[0] = temp[0] * q_conj[0] - temp[1] * q_conj[1] - temp[2] * q_conj[2] - temp[3] * q_conj[3];
    result[1] = temp[0] * q_conj[1] + temp[1] * q_conj[0] - temp[2] * q_conj[3] + temp[3] * q_conj[2];
    result[2] = temp[0] * q_conj[2] + temp[1] * q_conj[3] + temp[2] * q_conj[0] - temp[3] * q_conj[1];
    result[3] = temp[0] * q_conj[3] - temp[1] * q_conj[2] + temp[2] * q_conj[1] + temp[3] * q_conj[0];

    out[0] = result[1];
    out[1] = result[2];
    out[2] = result[3];
}