/**
 * 内核模块入口。
 * @date 2026-01-26
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <console/output.h>
#include <firmware/system.h>
#include <firmware/time.h>
#include <init/module.h>
#include <panic/panic.h>
#include <support/control.h>
#include <support/format.h>
#include <support/string.h>
#include <support/util.h>

/**
 * 行缓存大小。
 */
#define ENTRY_SCENE_BUFFER 32768

/**
 * 由三个分量拼出颜色值。
 */
#define ENTRY_SCENE_RGB(r,g,b) ((uint32)(((uint32)(r)<<16)|((uint32)(g)<<8)|(uint32)(b)))

/**
 * 天空顶部颜色。
 */
#define ENTRY_SCENE_SKY_TOP ENTRY_SCENE_RGB(10,12,44)

/**
 * 地平线附近天空颜色。
 */
#define ENTRY_SCENE_SKY_BOTTOM ENTRY_SCENE_RGB(250,132,64)

/**
 * 星点颜色。
 */
#define ENTRY_SCENE_STAR ENTRY_SCENE_RGB(225,232,255)

/**
 * 太阳圆心颜色。
 */
#define ENTRY_SCENE_SUN_CORE ENTRY_SCENE_RGB(255,248,214)

/**
 * 太阳边缘颜色。
 */
#define ENTRY_SCENE_SUN_EDGE ENTRY_SCENE_RGB(255,150,64)

/**
 * 太阳辉光颜色。
 */
#define ENTRY_SCENE_SUN_GLOW ENTRY_SCENE_RGB(255,120,56)

/**
 * 山脊上部颜色。
 */
#define ENTRY_SCENE_MOUNTAIN_TOP ENTRY_SCENE_RGB(20,22,44)

/**
 * 山脊下部颜色。
 */
#define ENTRY_SCENE_MOUNTAIN_BOTTOM ENTRY_SCENE_RGB(8,8,18)

/**
 * 近处海面颜色。
 */
#define ENTRY_SCENE_SEA_NEAR ENTRY_SCENE_RGB(26,58,116)

/**
 * 远处海面颜色。
 */
#define ENTRY_SCENE_SEA_FAR ENTRY_SCENE_RGB(4,8,24)

/**
 * 海面反光颜色。
 */
#define ENTRY_SCENE_SEA_GLINT ENTRY_SCENE_RGB(255,180,96)

/**
 * 画面几何。
 */
typedef struct _entry_scene_canvas
{
    uintn width;   /*宽度，逻辑像素。*/
    uintn height;  /*高度，逻辑像素。*/
    uintn horizon; /*地平线纵坐标，逻辑像素。*/
    uintn sun_r;   /*太阳半径，逻辑像素。*/
} entry_scene_canvas;

/**
 * 当前行的输出缓存。
 */
static char8 scene_buffer[ENTRY_SCENE_BUFFER];

/**
 * 当前行已写入字节数。
 */
static uintn scene_length=0;

/**
 * 缓存中已写入的前景色，0xFFFFFFFF表示未知。
 */
static uint32 scene_fore=0xFFFFFFFF;

/**
 * 缓存中已写入的背景色，0xFFFFFFFF表示未知。
 */
static uint32 scene_back=0xFFFFFFFF;

/**
 * 清空行缓存与颜色缓存。
 * 
 * @return 无返回值。
 */
static void entry_scene_begin(void)
{
    scene_length=0;
    scene_buffer[0]='\0';
    scene_fore=0xFFFFFFFF;
    scene_back=0xFFFFFFFF;
}

/**
 * 向行缓存追加一段文字，缓存不足时截断。
 * 
 * @param text 文字。
 * 
 * @return 无返回值。
 */
static void entry_scene_puts(const char8* text)
{
    for(uintn index=0;text[index]!='\0'&&scene_length+1<ENTRY_SCENE_BUFFER;index++)
    {
        scene_buffer[scene_length]=text[index];
        scene_length++;
    }
    scene_buffer[scene_length]='\0';
}

/**
 * 向行缓存追加格式化文字，缓存不足时截断。
 * 
 * @param format 格式化字符串。
 * 
 * @return 无返回值。
 */
static void entry_scene_append(const char8* format,...)
{
    if(scene_length+1>=ENTRY_SCENE_BUFFER)
    {
        return;
    }

    va_list args;

    va_start(args,format);
    uintn written=format_string_valist(scene_buffer+scene_length,ENTRY_SCENE_BUFFER-scene_length,format,args);
    va_end(args);

    if(written>0)
    {
        scene_length+=written-1;
    }
}

/**
 * 设置行缓存后续内容的前景色，与缓存相同则跳过。
 * 序列必须以最终字节m收尾，否则整段会被控制台静默丢弃。
 * 
 * @param color 颜色值。
 * 
 * @return 无返回值。
 */
static void entry_scene_set_fore(uint32 color)
{
    if(color==scene_fore)
    {
        return;
    }

    scene_fore=color;
    entry_scene_append("\x1b[38;2;%U;%U;%Um",(uint64)((color>>16)&0xFF),(uint64)((color>>8)&0xFF),
        (uint64)(color&0xFF));
}

/**
 * 设置行缓存后续内容的背景色，与缓存相同则跳过。
 * 
 * @param color 颜色值。
 * 
 * @return 无返回值。
 */
static void entry_scene_set_back(uint32 color)
{
    if(color==scene_back)
    {
        return;
    }

    scene_back=color;
    entry_scene_append("\x1b[48;2;%U;%U;%Um",(uint64)((color>>16)&0xFF),(uint64)((color>>8)&0xFF),
        (uint64)(color&0xFF));
}

/**
 * 按比例混合两个颜色。
 * 
 * @param first  比例为零时的颜色。
 * @param second 比例为255时的颜色。
 * @param ratio  比例，范围[0,255]。
 * 
 * @return 混合结果。
 */
static uint32 entry_scene_mix(uint32 first,uint32 second,uintn ratio)
{
    int32 r1=(int32)((first>>16)&0xFF);
    int32 g1=(int32)((first>>8)&0xFF);
    int32 b1=(int32)(first&0xFF);
    int32 r2=(int32)((second>>16)&0xFF);
    int32 g2=(int32)((second>>8)&0xFF);
    int32 b2=(int32)(second&0xFF);
    int32 level=(int32)(ratio>255?255:ratio);

    return ENTRY_SCENE_RGB((uint32)(r1+(r2-r1)*level/255),(uint32)(g1+(g2-g1)*level/255),
        (uint32)(b1+(b2-b1)*level/255));
}

/**
 * 计算三角波，用于山脊与水面波纹，避免浮点与三角函数。
 * 
 * @param x      自变量。
 * @param period 周期，要求大于等于2。
 * 
 * @return 幅度，范围[0,255]。
 */
static uintn entry_scene_wave(uintn x,uintn period)
{
    uintn half=period/2;
    uintn phase=x%period;
    uintn level=phase<half?phase:period-phase;

    return level*255/half;
}

/**
 * 计算天空颜色。
 * 
 * @param canvas 画面。
 * @param y      纵坐标。
 * 
 * @return 颜色。
 */
static uint32 entry_scene_sky(const entry_scene_canvas* canvas,uintn y)
{
    uintn depth=canvas->horizon>1?y*255/(canvas->horizon-1):255;

    return entry_scene_mix(ENTRY_SCENE_SKY_TOP,ENTRY_SCENE_SKY_BOTTOM,depth);
}

/**
 * 在地平线以上的天空上叠加太阳与辉光。
 * 太阳圆心正好落在地平线上，所以只露出上半圆。
 * 
 * @param canvas 画面。
 * @param x      横坐标。
 * @param y      纵坐标。
 * @param sky    该点原本的天空颜色。
 * 
 * @return 叠加后的颜色。
 */
static uint32 entry_scene_sun(const entry_scene_canvas* canvas,uintn x,uintn y,uint32 sky)
{
    int64 dx=(int64)x-(int64)(canvas->width>>1);
    int64 dy=(int64)y-(int64)canvas->horizon;
    uint64 distance=(uint64)(dx*dx+dy*dy);
    uint64 radius=(uint64)canvas->sun_r;

    if(radius==0)
    {
        return sky;
    }

    if(distance<=radius*radius)
    {
        return entry_scene_mix(ENTRY_SCENE_SUN_CORE,ENTRY_SCENE_SUN_EDGE,(uintn)(distance*255/(radius*radius)));
    }

    if(distance<=(radius*5/4)*(radius*5/4))
    {
        return entry_scene_mix(sky,ENTRY_SCENE_SUN_GLOW,112);
    }

    if(distance<=(radius*9/4)*(radius*9/4))
    {
        return entry_scene_mix(sky,ENTRY_SCENE_SUN_GLOW,48);
    }

    if(distance<=(radius*7/2)*(radius*7/2))
    {
        return entry_scene_mix(sky,ENTRY_SCENE_SUN_GLOW,18);
    }

    return sky;
}

/**
 * 计算山脊在某一列的高度。
 * 
 * @param canvas 画面。
 * @param x      横坐标。
 * 
 * @return 山脊纵坐标，山占据该列此位置到地平线之间的部分。
 */
static uintn entry_scene_ridge(const entry_scene_canvas* canvas,uintn x)
{
    uintn amplitude=canvas->height/5;
    uintn shape=(entry_scene_wave(x,53)*3+entry_scene_wave(x,31)*2)/5;
    uintn offset=shape*amplitude/255;

    return canvas->horizon>offset?canvas->horizon-offset:0;
}

/**
 * 计算海面颜色，含太阳在水面的破碎倒影。
 * 
 * @param canvas 画面。
 * @param x      横坐标。
 * @param y      纵坐标。
 * 
 * @return 颜色。
 */
static uint32 entry_scene_sea(const entry_scene_canvas* canvas,uintn x,uintn y)
{
    uintn span=canvas->height-canvas->horizon;
    uintn depth=span>1?(y-canvas->horizon)*255/(span-1):255;
    uint32 color=entry_scene_mix(ENTRY_SCENE_SEA_NEAR,ENTRY_SCENE_SEA_FAR,depth);

    int64 offset=(int64)x-(int64)(canvas->width>>1);
    uint64 distance=(uint64)(offset<0?-offset:offset);
    uint64 spread=(uint64)canvas->sun_r+(uint64)(y-canvas->horizon)*3;

    if(distance<=spread&&entry_scene_wave(x*3+y*11,29)>96)
    {
        color=entry_scene_mix(color,ENTRY_SCENE_SEA_GLINT,(255-depth)/2);
    }

    return color;
}

/**
 * 取画面上的一个逻辑像素。
 * 
 * @param canvas 画面。
 * @param x      横坐标。
 * @param y      纵坐标。
 * 
 * @return 颜色。
 */
static uint32 entry_scene_pixel(const entry_scene_canvas* canvas,uintn x,uintn y)
{
    if(y>=canvas->horizon)
    {
        return entry_scene_sea(canvas,x,y);
    }

    uint32 color=entry_scene_sky(canvas,y);

    /*星点用确定性散列，不需要随机数*/
    if(y*2<canvas->horizon)
    {
        uint32 hash=x*374761393u+y*668265263u;
        hash=(hash^(hash>>13))*1274126177u;
        hash^=hash>>16;

        if((hash&0x1FFu)==0)
        {
            color=entry_scene_mix(color,ENTRY_SCENE_STAR,190);
        }
    }

    color=entry_scene_sun(canvas,x,y,color);

    /*山脊剪影盖住地平线以上的低空*/
    uintn ridge=entry_scene_ridge(canvas,x);

    if(y>=ridge)
    {
        uintn shade=(y-ridge)*255/(canvas->horizon>1?canvas->horizon:1);

        return entry_scene_mix(ENTRY_SCENE_MOUNTAIN_TOP,ENTRY_SCENE_MOUNTAIN_BOTTOM,shade);
    }

    return color;
}

/**
 * 绘制一行。一个字符格承载上下两个像素。
 * 
 * @param canvas 画面。
 * @param row    行号，0起。
 * 
 * @return 无返回值。
 */
static void entry_scene_draw_row(const entry_scene_canvas* canvas,uintn row)
{
    uintn upper=row*2;

    entry_scene_begin();

    for(uintn x=0;x<canvas->width;x++)
    {
        entry_scene_set_fore(entry_scene_pixel(canvas,x,upper));
        entry_scene_set_back(entry_scene_pixel(canvas,x,upper+1));
        entry_scene_puts("▀");
    }

    console_graphics_print("\x1b[%U;1H%s",(uint64)(row+1),scene_buffer);
}

/**
 * 铺满整屏绘制画面。
 * 
 * @return 无返回值。
 */
static unused void entry_scene_draw(void)
{
    uintn columns=get_screen_columns();
    uintn rows=get_screen_rows();

    if(columns<8||rows<4)
    {
        console_graphics_print("\x1b[0m\x1b[2J\x1b[1;1Hscreen too small: %Ux%U",(uint64)columns,
            (uint64)rows);
        return;
    }

    entry_scene_canvas canvas;

    canvas.width=columns;
    canvas.height=rows*2;
    canvas.horizon=canvas.height*3/5;

    canvas.sun_r=canvas.height/6;

    if(canvas.sun_r>canvas.width/3)
    {
        canvas.sun_r=canvas.width/3;
    }

    if(canvas.sun_r<1)
    {
        canvas.sun_r=1;
    }

    console_graphics_print("\x1b[0m\x1b[2J");

    for(uintn row=0;row<rows;row++)
    {
        entry_scene_draw_row(&canvas,row);
    }

    console_debugcon_print("scene: %Ux%U pixels, horizon=%U, sun r=%U\n",(uint64)canvas.width,
        (uint64)canvas.height,(uint64)canvas.horizon,(uint64)canvas.sun_r);
}

/**
 * 内核死循环。
 * 
 * @return 不再返回。
 */
static noreturn void entry_kernel_dead_loop(void)
{
    while(true)
    {
        x86_cpu_halt();
    }
}

/**
 * 内核模块入口。
 * 
 * @param params 启动参数。
 * 
 * @return 不再返回。
 */
noreturn void aos_kernel_entry(aos_boot_params* params)
{
    /*起始固定流程，必然按顺序初始化固件和控制台输出，否则不如关机*/
    if(!kernel_firmware_init(params))
    {
        entry_kernel_dead_loop();
    }

    if(!kernel_console_output_init(params))
    {
        firmware_shutdown(FIRMWARE_UNSUPPORTED);
        entry_kernel_dead_loop();
    }

    kernel_memory_init(params);

    aos_time now;
    firmware_status status=firmware_get_time(&now);
    if(status!=FIRMWARE_SUCCESS)
    {
        console_print("RTC read failed: %U\n",(uintn)status);
    }
    else
    {
        console_print("RTC: %I-%2.2u-%2.2u %2.2u:%2.2u:%2.2u.%9.9u tz=%i%s dst=%u%s\n",now.year,
            (uint32)now.month+1,(uint32)now.day+1,(uint32)now.hour,(uint32)now.minute,(uint32)now.second,
            now.nanosecond,(int32)now.timezone,now.timezone_valid?"":"(unknown)",(uint32)now.daylight,
            now.daylight_valid?"":"(unknown)");
    }
    while(true)
    {
        x86_cpu_halt();
    }
}