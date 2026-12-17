/**
 * 内核线性区域管理系统。
 * @date 2026-03-30
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#ifndef __AOS_KERNEL_MEMORY_VMA_H__
#define __AOS_KERNEL_MEMORY_VMA_H__

#include <support/const.h>

/**
 * 线性区内存缓存策略掩码。
 */
#define VMA_FLAG_CACHE_MASK UINT8_MAX

/**
 * 线性区无缓存策略。
 */
#define VMA_FLAG_CACHE_UC 0

/**
 * 线性区写合并策略。
 */
#define VMA_FLAG_CACHE_WC 1

/**
 * 线性区写直通策略。
 */
#define VMA_FLAG_CACHE_WT 2

/**
 * 线性区写回策略。
 */
#define VMA_FLAG_CACHE_WB 3

/**
 * 线性区写保护策略。
 */
#define VMA_FLAG_CACHE_WP 4

/**
 * 线性区无缓存减策略。
 */
#define VMA_FLAG_CACHE_UCM 5

/**
 * 线性区可读标志。
 */
#define VMA_FLAG_READ BIT8

/**
 * 线性区可写标志。
 */
#define VMA_FLAG_WRITE BIT9

/**
 * 线性区可执行标志。
 */
#define VMA_FLAG_EXECUTE BIT10

/**
 * 线性区读写可执行掩码。
 */
#define VMA_FLAG_RWX_MASK (VMA_FLAG_READ|VMA_FLAG_WRITE|VMA_FLAG_EXECUTE)

/**
 * 线性区用户级标志。
 */
#define VMA_FLAG_USER BIT11

/**
 * 线性区全局标志。
 */
#define VMA_FLAG_GLOBAL BIT12

/**
 * 线性区已分配标志。
 */
#define VMA_FLAG_ALLOCATED BIT13

/**
 * 线性区大页标志。
 */
#define VMA_FLAG_HUGEPAGE BIT14

#endif /*__AOS_KERNEL_MEMORY_VMA_H__*/