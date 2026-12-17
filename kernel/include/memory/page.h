/**
 * 内核页表操作库。
 * @date 2026-12-11
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#ifndef __AOS_KERNEL_MEMORY_PAGE_H__
#define __AOS_KERNEL_MEMORY_PAGE_H__

#include <support/type.h>

/**
 * 申请一页作为页表页。不能成功分配应恐慌。
 * 
 * @return 页表页物理基址。
 */
typedef uintn (*page_table_alloc)(void);

/**
 * 释放一页页表页。不能成功释放应恐慌。
 * 
 * @param base 页表页物理基址。
 * 
 * @return 无返回值。
 */
typedef void (*page_table_free)(uintn base);

#endif /*__AOS_KERNEL_MEMORY_PAGE_H__*/