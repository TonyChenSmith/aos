/**
 * 内核UEFI运行时固件服务。x86平台的唯一配置。
 * @date 2026-04-19
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <firmware/system.h>
#include <firmware/time.h>
#include <init/module.h>
#include <support/control.h>
#include <support/io.h>
#include <support/version.h>

/**
 * EFI系统表签名。
 */
#define UEFI_SYSTEM_TABLE_SIGNATURE uint64_c(0x5453595320494249)

/**
 * EFI运行时服务表签名。
 */
#define UEFI_RUNTIME_SERVICES_SIGNATURE uint64_c(0x56524553544E5552)

/**
 * UEFI 2.0规范版本。
 */
#define UEFI_2_00_SYSTEM_TABLE_REVISION ((uint32)(0x00020000))

/**
 * EFI成功。
 */
#define UEFI_SUCCESS ((uintn)(0))

/**
 * EFI参数无效。
 */
#define UEFI_INVALID_PARAMETER ((uintn)(MAX_UINTN_BIT|(2)))

/**
 * EFI不支持该功能。
 */
#define UEFI_UNSUPPORTED ((uintn)(MAX_UINTN_BIT|(3)))

/**
 * EFI缓冲区太小。
 */
#define UEFI_BUFFER_TOO_SMALL ((uintn)(MAX_UINTN_BIT|(5)))

/**
 * EFI设备错误。
 */
#define UEFI_DEVICE_ERROR ((uintn)(MAX_UINTN_BIT|(7)))

/**
 * EFI写保护。
 */
#define UEFI_WRITE_PROTECTED ((uintn)(MAX_UINTN_BIT|(8)))

/**
 * EFI资源不足。
 */
#define UEFI_OUT_OF_RESOURCES ((uintn)(MAX_UINTN_BIT|(9)))

/**
 * EFI未找到目标。
 */
#define UEFI_NOT_FOUND ((uintn)(MAX_UINTN_BIT|(14)))

/**
 * EFI安全违规。
 */
#define UEFI_SECURITY_VIOLATION ((uintn)(MAX_UINTN_BIT|(26)))

/**
 * EFI时间适用夏令时状态。
 */
#define UEFI_TIME_ADJUST_DAYLIGHT BIT0

/**
 * EFI时间处于夏令时状态。
 */
#define UEFI_TIME_IN_DAYLIGHT BIT1

/**
 * EFI时间未定义时区。
 */
#define UEFI_UNSPECIFIED_TIMEZONE 0x07FF

/**
 * UEFI系统表。
 */
static aos_efi_system_table* system_table=null;

/**
 * 通过启动参数初始化固件模块。
 * 
 * @param params 启动参数。
 * 
 * @return 正确设置返回真。
 */
bool kernel_firmware_init(aos_boot_params *params)
{
    if(params==null||params->version>AOS_KERNEL_VERSION)
    {
        return false;
    }
    if(params->system_table==null||params->system_table->hdr.signature!=UEFI_SYSTEM_TABLE_SIGNATURE||
        params->system_table->hdr.revision<UEFI_2_00_SYSTEM_TABLE_REVISION||params->system_table->runtime==null||
        params->system_table->runtime->hdr.signature!=UEFI_RUNTIME_SERVICES_SIGNATURE||
        params->system_table->runtime->hdr.revision<UEFI_2_00_SYSTEM_TABLE_REVISION)
    {
        return false;
    }
    system_table=params->system_table;
    return true;
}

/**
 * 保存并禁用中断。
 * 
 * @return 禁用前中断开启状态，开启为真。
 */
static bool uefi_save_and_disable_interrupt(void)
{
    bool status=(x86_read_flags()&BIT9)!=0;
    x86_disable_interrupt();
    return status;
}

/**
 * 恢复中断状态。
 * 
 * @param status 中断状态。真为启用。
 * 
 * @return 无返回值。
 */
static void uefi_restore_interrupt(bool status)
{
    if(status)
    {
        x86_enable_interrupt();
    }
    else
    {
        x86_disable_interrupt();
    }
}

/**
 * 将固件状态转为EFI状态。
 * 
 * @param status 固件状态。
 * 
 * @return 对应EFI状态。
 */
static uintn firmware_firmware_to_efi_status(firmware_status status)
{
    switch(status)
    {
        case FIRMWARE_SUCCESS:
            return UEFI_SUCCESS;
        case FIRMWARE_DEVICE_ERROR:
            return UEFI_DEVICE_ERROR;
        case FIRMWARE_INVALID_PARAMETER:
            return UEFI_INVALID_PARAMETER;
        case FIRMWARE_UNSUPPORTED:
        default:
            return UEFI_UNSUPPORTED;
    }
}

/**
 * 将EFI状态转为固件状态。
 * 
 * @param status EFI状态。
 * 
 * @return 对应EFI状态。
 */
static firmware_status firmware_efi_to_firmware_status(uintn status)
{
    switch(status)
    {
        case UEFI_SUCCESS:
            return FIRMWARE_SUCCESS;
        case UEFI_DEVICE_ERROR:
            return FIRMWARE_DEVICE_ERROR;
        case UEFI_INVALID_PARAMETER:
            return FIRMWARE_INVALID_PARAMETER;
        case UEFI_UNSUPPORTED:
        default:
            return FIRMWARE_UNSUPPORTED;
    }
}

/**
 * 通过固件服务将系统冷重置。
 * 
 * @param status 重置状态码。
 * 
 * @return 支持冷重置不返回，不支持返回设备错误。
 */
firmware_status firmware_cold_reset(firmware_status status)
{
    bool int_status=uefi_save_and_disable_interrupt();
    system_table->runtime->reset_system(AOS_EFI_RESET_COLD,firmware_firmware_to_efi_status(status),0,null);
    uefi_restore_interrupt(int_status);
    return FIRMWARE_DEVICE_ERROR;
}

/**
 * 通过固件服务将系统热重置。
 * 
 * @param status 重置状态码。
 * 
 * @return 支持热重置不返回，不支持返回设备错误。
 */
firmware_status firmware_warm_reset(firmware_status status)
{
    bool int_status=uefi_save_and_disable_interrupt();
    system_table->runtime->reset_system(AOS_EFI_RESET_WARM,firmware_firmware_to_efi_status(status),0,null);
    uefi_restore_interrupt(int_status);
    return FIRMWARE_DEVICE_ERROR;
}

/**
 * 通过固件服务将系统关机。
 * 
 * @param status 重置状态码。
 * 
 * @return 支持关机不返回，不支持返回设备错误。
 */
firmware_status firmware_shutdown(firmware_status status)
{
    bool int_status=uefi_save_and_disable_interrupt();
    system_table->runtime->reset_system(AOS_EFI_RESET_SHUTDOWN,firmware_firmware_to_efi_status(status),0,null);
    uefi_restore_interrupt(int_status);
    return FIRMWARE_DEVICE_ERROR;
}

/**
 * 从固件获取当前实时钟时间。
 * 
 * @param time 实时钟时间。
 * 
 * @return 获取时间状态。
 */
firmware_status firmware_get_time(aos_time* time)
{
    aos_efi_time efi_time;
    efi_time.year=0;
    efi_time.month=0;
    efi_time.day=0;
    efi_time.hour=0;
    efi_time.minute=0;
    efi_time.second=0;
    efi_time.pad1=0;
    efi_time.nanosecond=0;
    efi_time.time_zone=0;
    efi_time.daylight=0;
    efi_time.pad2=0;
    bool int_status=uefi_save_and_disable_interrupt();
    uintn status=system_table->runtime->get_time(&efi_time,null);
    uefi_restore_interrupt(int_status);

    if(status!=UEFI_SUCCESS)
    {
        return firmware_efi_to_firmware_status(status);
    }
    else if(efi_time.month<1||efi_time.day<1)
    {
        return FIRMWARE_DEVICE_ERROR;
    }
    time->year=(int64)efi_time.year;
    time->month=(uint8)(efi_time.month-1);
    time->day=(uint8)(efi_time.day-1);
    time->hour=efi_time.hour;
    time->minute=efi_time.minute;
    time->second=efi_time.second;
    time->nanosecond=efi_time.nanosecond;
    /*非正常时区按UTC处理*/
    time->timezone_valid=!(efi_time.time_zone>1440||efi_time.time_zone<-1440);
    time->timezone=time->timezone_valid?efi_time.time_zone:0;
    /*夏令时未知按非夏令时处理*/
    time->daylight_valid=(efi_time.daylight&UEFI_TIME_ADJUST_DAYLIGHT)&&time->timezone_valid;
    time->daylight=time->daylight_valid&&(efi_time.daylight&UEFI_TIME_IN_DAYLIGHT);

    time_normalize(time);
    return FIRMWARE_SUCCESS;
}

/**
 * 设置固件实时钟时间。
 * 
 * @param time 实时钟时间。
 * 
 * @return 设置时间状态。
 */
firmware_status firmware_set_time(const aos_time* time)
{
    if(time==null||time->timezone<-1440||time->timezone>1440)
    {
        return FIRMWARE_INVALID_PARAMETER;
    }
    aos_time normalized;
    normalized.year=time->year;
    normalized.nanosecond=time->nanosecond;
    normalized.timezone=time->timezone;
    normalized.month=time->month;
    normalized.day=time->day;
    normalized.hour=time->hour;
    normalized.minute=time->minute;
    normalized.second=time->second;
    normalized.daylight=time->daylight;
    normalized.timezone_valid=time->timezone_valid;
    normalized.daylight_valid=time->daylight_valid;
    time_normalize(&normalized);
    if(normalized.year<1900||normalized.year>9999)
    {
        return FIRMWARE_INVALID_PARAMETER;
    }

    aos_efi_time efi_time;
    efi_time.year=(uint16)normalized.year;
    efi_time.month=(uint8)(normalized.month+1);
    efi_time.day=(uint8)(normalized.day+1);
    efi_time.hour=normalized.hour;
    efi_time.minute=normalized.minute;
    efi_time.second=normalized.second;
    efi_time.pad1=0;
    efi_time.nanosecond=normalized.nanosecond;
    efi_time.time_zone=normalized.timezone_valid?normalized.timezone:UEFI_UNSPECIFIED_TIMEZONE;
    efi_time.daylight=normalized.daylight_valid?(UEFI_TIME_ADJUST_DAYLIGHT|
        (normalized.daylight?UEFI_TIME_IN_DAYLIGHT:0)):0;
    efi_time.pad2=0;
    bool int_status=uefi_save_and_disable_interrupt();
    uintn status=system_table->runtime->set_time(&efi_time);
    uefi_restore_interrupt(int_status);

    return firmware_efi_to_firmware_status(status);
}