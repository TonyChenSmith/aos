/**
 * 内核断言。
 * @date 2026-11-14
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <panic/panic.h>

/*
 * 按C标准7.2，每次包含本头文件都应依据当前NDEBUG状态重新定义assert，因此不添加防重导入。
 */
#undef assert

#ifdef NDEBUG
#define assert(condition) ((void)sizeof(condition))
#else
#define assert(condition) ((condition)?(void)0:assert_panic(#condition,__FILE__,(uint64)__LINE__))
#endif