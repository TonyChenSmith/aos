/**
 * 内核控制台内部初始化函数定义。
 * @date 2026-11-14
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#ifndef __AOS_KERNEL_CONSOLE_INTERNAL_INIT_H__
#define __AOS_KERNEL_CONSOLE_INTERNAL_INIT_H__

#include <init/params.h>

/**
 * 初始化控制台调试端口输出。
 * 
 * @param params 启动参数。
 * 
 * @return 无返回值。
 */
void console_debugcon_init(const aos_boot_params* params);

/**
 * 初始化控制台图形显示。
 * 
 * @param params 启动参数。
 * 
 * @return 成功初始化返回真。
 */
bool console_graphics_init(const aos_boot_params* params);

#endif /*__AOS_KERNEL_CONSOLE_INTERNAL_INIT_H__*/