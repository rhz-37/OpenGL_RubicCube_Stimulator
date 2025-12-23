#ifndef CORE_H
#define CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <linmath.h>

// 整数三维向量（全局可见）
typedef struct {
    int x;
    int y;
    int z;
}ivec3i;

// 统一使用linmath原生类型
typedef vec3 vec3f;          // 浮点三维向量（linmath的float[3]）
typedef mat4x4 mat4x4f;      // 4x4浮点矩阵（linmath的float[4][4]）

// 前置声明（暴露结构体名称但隐藏内部实现）
typedef struct Core Core;

/**
 * @brief 创建魔方核心实例
 * @param cubieSize 魔方块的边长
 * @param gap 魔方块之间的间隙
 * @param animSpeedDegPerSec 动画旋转速度（度/秒）
 * @return 成功返回Core实例指针，失败返回NULL
 */
Core* Core_create(float cubieSize, float gap, float animSpeedDegPerSec);

/**
 * @brief 销毁魔方核心实例
 * @param core 魔方核心实例指针
 */
void Core_destroy(Core* core);

/**
 * @brief 逐帧更新魔方状态
 * @param core 魔方核心实例指针
 * @param deltaSeconds 距上一帧的时间差（秒）
 */
void Core_update(Core* core, float deltaSeconds);

/**
 * @brief 将旋转指令加入执行队列
 * @param core 魔方核心实例指针
 * @param move 旋转指令字符串（如 "U", "R'", "F2"）
 * @return 成功返回true，失败返回false
 */
bool Core_queueMove(Core* core, const char* move);

/**
 * @brief 立即执行旋转指令
 * @param core 魔方核心实例指针
 * @param move 旋转指令字符串（如 "U", "R'", "F2"）
 * @return 成功返回true，失败返回false
 */
bool Core_startMoveImmediate(Core* core, const char* move);

/**
 * @brief 清空旋转指令队列
 * @param core 魔方核心实例指针
 */
void Core_clearQueue(Core* core);

/**
 * @brief 获取所有贴纸的模型矩阵
 * @param core 魔方核心实例指针
 * @param outMats 输出矩阵数组（需至少容纳54个mat4x4f）
 * @param maxCount 输出数组的最大容量（需≥54）
 */
void Core_getStickerModelMatrices(Core* core, mat4x4f* outMats, size_t maxCount);

/**
 * @brief 获取所有贴纸的颜色
 * @param core 魔方核心实例指针
 * @param outColors 输出颜色数组（需至少容纳54个vec3f）
 * @param maxCount 输出数组的最大容量（需≥54）
 */
void Core_getStickerColors(Core* core, vec3f* outColors, size_t maxCount);

/**
 * @brief 检查魔方是否正在执行动画
 * @param core 魔方核心实例指针
 * @return 动画中返回true，否则返回false
 */
bool Core_isAnimating(Core* core);

/**
 * @brief 获取魔方贴纸总数
 * @return 贴纸数量（54）
 */
static inline size_t Core_getStickerCount() {
    return 54;
}

void vec3_normalize(vec3 r, const vec3 v);

float vec3_dot(const vec3 a, const vec3 b);

void vec3_cross(vec3 r, const vec3 a, const vec3 b);

void vec3_copy(vec3 r, const vec3 v);

#endif // CORE_H