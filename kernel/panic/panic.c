/**
 * 内核恐慌处理。
 * @date 2026-04-07
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <console/output.h>
#include <panic/panic.h>
#include <support/control.h>
#include <support/varargs.h>

/**
 * 恐慌函数。调用后不再返回。
 * 
 * @param format 适用于支持库格式化规则的格式化字符串。
 * 
 * @return 无法返回。
 */
void noreturn panic(const char8* format,...)
{
    x86_disable_interrupt();

    /*多核通知恐慌，这里还未实现*/
    
    console_debugcon_print("=== AOS KERNEL PANIC ===\n");
    va_list args;
    va_start(args,format);
    console_debugcon_print_valist(format,args);
    va_end(args);
    
    uintn rows=get_screen_rows();
    uintn columns=get_screen_columns();
    console_graphics_print("\x1B[0;44;97m\x1B[2J\x1B[1;1H");
    if(!(rows<=2||columns<80))
    {
        console_graphics_print("\x1B[4;1H");
        va_start(args,format);
        console_graphics_print_valist(format,args);
        va_end(args);
        console_graphics_print("\x1B[44;97m\x1B[1;1H\x1B[2K\x1B[3;1H\x1B[2K\x1B[2;1H\x1B[34;107;1m\x1B[2K"
            " AOS KERNEL PANIC");
    }

    while(true)
    {
        x86_cpu_halt();
    }
}

/**
 * 断言失败恐慌。调用后不再返回。
 * 
 * @param expression 断言表达式文本。
 * @param file       源文件名。
 * @param line       行号。
 * 
 * @return 无法返回。
 */
void noreturn assert_panic(const char8* expression,const char8* file,uint64 line)
{
    x86_disable_interrupt();

    /*多核通知恐慌，这里还未实现*/
    
    console_debugcon_print("=== AOS ASSERTION FAILED ===\n");
    console_debugcon_print("%s:%U: %s\n",file,line,expression);
    
    uintn rows=get_screen_rows();
    uintn columns=get_screen_columns();
    console_graphics_print("\x1B[0;43;97m\x1B[2J\x1B[1;1H");
    if(!(rows<=2||columns<80))
    {
        console_graphics_print("\x1B[4;1H");
        console_graphics_print(" Location:   %s:%U\r\n Expression: %s",file,line,expression);
        console_graphics_print("\x1B[43;97m\x1B[1;1H\x1B[2K\x1B[3;1H\x1B[2K\x1B[2;1H\x1B[33;107;1m\x1B[2K"
            " AOS ASSERTION FAILED");
    }

    while(true)
    {
        x86_cpu_halt();
    }
}