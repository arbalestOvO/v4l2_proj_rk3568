//
// Created by root on 11/27/25.
//

#ifndef RK3568_APP_PROFILE_UTILS_H
#define RK3568_APP_PROFILE_UTILS_H
#ifndef PROFILE_UTILS_H
#define PROFILE_UTILS_H

#include <QElapsedTimer>
#include <QDebug>

// --- 性能分析宏定义 ---

/**
 * @brief 开始记录耗时
 * @note 原理：创建一个新的作用域 {}，并在其中声明一个计时器对象。
 * 作用域结束时（END_RECORD），变量自动销毁，支持嵌套使用。
 */
#define BEGIN_RECORD \
{ \
QElapsedTimer _profile_timer; \
_profile_timer.start();

/**
 * @brief 结束记录并打印
 * @note 输出格式：[PROFILE] 函数名:行号 Cost: xx.xxx ms
 */
#define END_RECORD \
double _cost_ms = _profile_timer.nsecsElapsed() / 1000000.0; \
qDebug() << "[PROFILE]" << __FUNCTION__ << ":" << __LINE__ << "Cost:" << _cost_ms << "ms"; \
}

#endif // PROFILE_UTILS_H
#endif //RK3568_APP_PROFILE_UTILS_H
