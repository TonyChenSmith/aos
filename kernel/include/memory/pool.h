/**
 * 内核内存池分配器。
 * @date 2026-03-14
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#ifndef __AOS_KERNEL_MEMORY_POOL_H__
#define __AOS_KERNEL_MEMORY_POOL_H__

#include <support/type.h>

/**
 * 在内核内存池内申请一块内存。
 * 
 * @param size 申请大小。
 * 
 * @return 分配成功返回对应地址，分配失败返回空。
 */
void* pool_alloc(uintn size);

/**
 * 向内核内存池释放一块内存。
 * 
 * @param p 被释放指针。
 * 
 * @return 无返回值。
 */
void pool_free(void* p);

#endif /*__AOS_KERNEL_MEMORY_POOL_H__*/