/**
 * 内核页表操作库。
 * @date 2026-11-24
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <init/params.h>
#include <memory/page.h>
#include <memory/vma.h>
#include <panic/assert.h>
#include <support/memory.h>
#include <support/util.h>

/**
 * 初始化内核页表操作库。
 * 
 * @param params 启动参数。
 * 
 * @return 无返回值。
 */
void memory_page_init(aos_boot_params* params);

/**
 * 页表项使用位。
 */
#define PAGE_PTE_P BIT0
#define PAGE_PTE_RW BIT1
#define PAGE_PTE_US BIT2
#define PAGE_PTE_PWT BIT3
#define PAGE_PTE_PCD BIT4
#define PAGE_PTE_A BIT5
#define PAGE_PTE_D BIT6
#define PAGE_PTE_PAT BIT7
#define PAGE_PTE_G BIT8
#define PAGE_PTE_NX BIT63

/**
 * 页目录项使用位。
 */
#define PAGE_PDE_PS BIT7
#define PAGE_PDE_PAT BIT12

/**
 * 页面地址偏移掩码。
 */
#define PAGE_4K_OFFSET_MASK (SIZE_4KB-1)
#define PAGE_2M_OFFSET_MASK (SIZE_2MB-1)
#define PAGE_1G_OFFSET_MASK (SIZE_1GB-1)

/**
 * 页表项地址掩码。
 */
#define PAGE_PTE_ADDR_MASK uint64_c(0x000FFFFFFFFFF000)

/**
 * 页表项使用标志掩码。
 */
#define PAGE_PTE_4K_FLAGS_MASK (PAGE_PTE_RW|PAGE_PTE_US|PAGE_PTE_PWT|PAGE_PTE_PCD|PAGE_PTE_PAT|PAGE_PTE_G|PAGE_PTE_NX)
#define PAGE_PTE_2M_FLAGS_MASK (PAGE_PTE_RW|PAGE_PTE_US|PAGE_PTE_PWT|PAGE_PTE_PCD|PAGE_PTE_G|PAGE_PDE_PAT|PAGE_PTE_NX)
#define PAGE_PTE_1G_FLAGS_MASK (PAGE_PTE_RW|PAGE_PTE_US|PAGE_PTE_PWT|PAGE_PTE_PCD|PAGE_PTE_G|PAGE_PDE_PAT|PAGE_PTE_NX)

/**
 * 页目录项使用标志。
 */
#define PAGE_PDE_FLAGS (PAGE_PTE_P|PAGE_PTE_RW|PAGE_PTE_US)

/**
 * 物理地址保留掩码。
 */
#define PAGE_PADDR_RESERVED_MASK uint64_c(0xFFF0000000000000)

/**
 * 4级分页线性地址保留掩码。
 */
#define PAGE_VADDR4_RESERVED_MASK uint64_c(0xFFFF800000000000)

/**
 * 5级分页线性地址保留掩码。
 */
#define PAGE_VADDR5_RESERVED_MASK uint64_c(0xFF00000000000000)

/**
 * 直接映射区域基址。
 */
static uintn direct_base=0;

/**
 * 页面不可执行状态。
 */
static bool nx=false;

/**
 * 1GB大页状态。
 */
static bool page1gb=false;

/**
 * 页面申请函数。
 */
static page_table_alloc alloc=null;

/**
 * 页面释放函数。
 */
static page_table_free free=null;

/**
 * 页表池物理基址。
 */
static uintn early_pool_base=0;

/**
 * 页表池总页数。
 */
static uintn early_pool_pages=0;

/**
 * 页表池位图数组。
 */
static uint8* early_bitmap=null;

/**
 * 页表池位图数组长度。
 */
static uintn early_bitmap_size=0;

/**
 * 申请一页页表池页面作为页表页。不能成功分配则恐慌。
 * 
 * @return 页表页物理基址。
 */
static uintn page_early_pool_alloc(void)
{
    uintn index=early_bitmap_size;
    for(uintn i=0;i<early_bitmap_size;i++)
    {
        if(early_bitmap[i]==0xFF)
        {
            continue;
        }
        else
        {
            index=i;
            break;
        }
    }

    if(index>=early_bitmap_size)
    {
        panic("Failed to allocate page from early page table pool.");
    }

    uint8 used=early_bitmap[index];
    uintn bit=count_trailing_zeros((uint8)~used);
    early_bitmap[index]=(uint8)(used|((uint8)1<<bit));
    index=(index<<3)+bit;
    uintn addr=(index<<12)+early_pool_base;
    memory_zero((void*)(addr+direct_base),SIZE_4KB);
    return addr;
}

/**
 * 释放一页页表页。不能成功释放则恐慌。
 * 
 * @param base 页表页物理基址。
 * 
 * @return 无返回值。
 */
static void page_early_pool_free(uintn base)
{
    uintn limit=early_pool_base+(early_pool_pages<<12);
    uintn ptr=(uintn)base;
    if(ptr<early_pool_base||ptr>=limit||(ptr&0xFFF))
    {
        panic("Failed to free page to early page table pool.");
    }
    ptr=(ptr-early_pool_base)>>12;
    uint8 bit=ptr&0x7;
    ptr=ptr>>3;
    early_bitmap[ptr]=early_bitmap[ptr]&(~((uint8)1<<bit));
}

/**
 * 将物理内存块映射到页表内。
 * 
 * @param root  根页表地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void (*page_map_handle)(uintn root,uintn vaddr,uintn paddr,uintn pages,uint64 flags)=null;

/**
 * 获取页表页可访问的线性地址。
 * 
 * @param paddr 页表页物理地址。
 * 
 * @return 直接映射区域的线性地址。
 */
static inline uint64* page_get_vaddr(uintn paddr)
{
    return (uint64*)(direct_base+paddr);
}

/**
 * 获取页表页的物理地址。
 * 
 * @param vaddr 页表页线性地址。
 * 
 * @return 对应物理地址。
 */
static inline uintn page_get_paddr(uint64* vaddr)
{
    return (uintn)vaddr-direct_base;
}

/**
 * 将物理内存块映射到页表项内。
 * 
 * @param pt    页表地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pte_map(uintn pt,uintn vaddr,uintn paddr,uintn pages,uintn flags)
{
    uintn index=(vaddr>>12)&0x1FF;
    uint64* pte=page_get_vaddr(pt);
    while(pages>0)
    {
        uintn entry=flags&PAGE_PTE_4K_FLAGS_MASK;
        entry|=paddr|PAGE_PTE_P;
        pte[index]=entry;
        index++;
        paddr+=SIZE_4KB;
        pages--;
    }
}

/**
 * 将物理内存块映射到页目录项内。
 * 
 * @param pd    页目录地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pde_map(uintn pd,uintn vaddr,uintn paddr,uintn pages,uintn flags)
{
    uint64* pde=page_get_vaddr(pd);
    bool can2m=((paddr-vaddr)&PAGE_2M_OFFSET_MASK)==0;
    while(pages>0)
    {
        uintn index=(vaddr>>21)&0x1FF;
        uintn block=min(0x200-((vaddr>>12)&0x1FF),pages);
        if(can2m&&block==0x200)
        {
            uint64 entry=flags&PAGE_PTE_2M_FLAGS_MASK;
            entry|=PAGE_PTE_P|PAGE_PDE_PS|paddr;
            pde[index]=entry;
        }
        else
        {
            uint64 entry=pde[index];
            uintn pt;
            if(entry&PAGE_PTE_P)
            {
                pt=(uintn)(entry&PAGE_PTE_ADDR_MASK);
            }
            else
            {
                pt=alloc();
                entry=PAGE_PDE_FLAGS;
                entry|=(uint64)pt;
                pde[index]=entry;
            }
            page_pte_map(pt,vaddr,paddr,block,flags);
        }
        pages-=block;
        vaddr+=pages_to_bytes(block);
        paddr+=pages_to_bytes(block);
    }
}

/**
 * 将物理内存块映射到页目录指针项内。
 * 
 * @param pdp   页目录指针地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pdpe_map(uintn pdp,uintn vaddr,uintn paddr,uintn pages,uint64 flags)
{
    uint64* pdpe=page_get_vaddr(pdp);
    bool can1g=page1gb&&((paddr-vaddr)&PAGE_1G_OFFSET_MASK)==0;
    while(pages>0)
    {
        uintn index=(vaddr>>30)&0x1FF;
        uintn block=min(0x40000-((vaddr>>12)&0x3FFFF),pages);
        if(can1g&&block==0x40000)
        {
            uint64 entry=flags&PAGE_PTE_1G_FLAGS_MASK;
            entry|=PAGE_PTE_P|PAGE_PDE_PS|paddr;
            pdpe[index]=entry;
        }
        else
        {
            uint64 entry=pdpe[index];
            uintn pd;
            if(entry&PAGE_PTE_P)
            {
                pd=(uintn)(entry&PAGE_PTE_ADDR_MASK);
            }
            else
            {
                pd=alloc();
                entry=PAGE_PDE_FLAGS;
                entry|=(uint64)pd;
                pdpe[index]=entry;
            }
            page_pde_map(pd,vaddr,paddr,block,flags);
        }
        pages-=block;
        vaddr+=pages_to_bytes(block);
        paddr+=pages_to_bytes(block);
    }
}

/**
 * 将物理内存块映射到4级页映射项内。
 * 
 * @param pml4  4级页映射地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pml4e_map(uintn pml4,uintn vaddr,uintn paddr,uintn pages,uint64 flags)
{
    uint64* pml4e=page_get_vaddr(pml4);
    while(pages>0)
    {
        uintn index=(vaddr>>39)&0x1FF;
        uintn block=min(0x8000000-((vaddr>>12)&0x7FFFFFF),pages);
        uint64 entry=pml4e[index];
        uintn pdp;
        if(entry&PAGE_PTE_P)
        {
            pdp=(uintn)(entry&PAGE_PTE_ADDR_MASK);
        }
        else
        {
            pdp=alloc();
            entry=PAGE_PDE_FLAGS;
            entry|=(uint64)pdp;
            pml4e[index]=entry;
        }
        page_pdpe_map(pdp,vaddr,paddr,block,flags);
        pages-=block;
        vaddr+=pages_to_bytes(block);
        paddr+=pages_to_bytes(block);
    }
}

/**
 * 将物理内存块映射到5级页映射内。
 * 
 * @param pml5  5级页映射地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pml5e_map(uintn pml5,uintn vaddr,uintn paddr,uintn pages,uint64 flags)
{
    uint64* pml5e=page_get_vaddr(pml5);
    while(pages>0)
    {
        uintn index=(vaddr>>48)&0x1FF;
        uintn block=min(uint64_c(0x1000000000)-((vaddr>>12)&uint64_c(0xFFFFFFFFF)),pages);
        uint64 entry=pml5e[index];
        uintn pml4;
        if(entry&PAGE_PTE_P)
        {
            pml4=(uintn)(entry&PAGE_PTE_ADDR_MASK);
        }
        else
        {
            pml4=alloc();
            entry=PAGE_PDE_FLAGS;
            entry|=(uint64)pml4;
            pml5e[index]=entry;
        }
        page_pml4e_map(pml4,vaddr,paddr,block,flags);
        pages-=block;
        vaddr+=pages_to_bytes(block);
        paddr+=pages_to_bytes(block);
    }
}

/**
 * 将线性区标志转换成映射标志。当前为引导器版本。
 * 
 * @param flags 线性区标志。
 * 
 * @return 对应的映射标志。
 */
static uint64 page_vflags_to_pflags(uint64 flags)
{
    uint64 pflags=0;

    if(flags&VMA_FLAG_USER)
    {
        pflags|=PAGE_PTE_US;
    }

    if(flags&VMA_FLAG_GLOBAL)
    {
        pflags|=PAGE_PTE_G;
    }

    uint64 rwx=flags&VMA_FLAG_RWX_MASK;
    if(nx)
    {
        switch(rwx)
        {
            case VMA_FLAG_READ|VMA_FLAG_WRITE|VMA_FLAG_EXECUTE:
                pflags|=PAGE_PTE_RW;
                break;
            case VMA_FLAG_READ|VMA_FLAG_WRITE:
                pflags|=PAGE_PTE_RW|PAGE_PTE_NX;
                break;
            case VMA_FLAG_READ|VMA_FLAG_EXECUTE:
                break;
            case VMA_FLAG_READ:
            default:
                pflags|=PAGE_PTE_NX;
                break;
        }
    }
    else
    {
        switch(rwx)
        {
            case VMA_FLAG_READ|VMA_FLAG_WRITE|VMA_FLAG_EXECUTE:
            case VMA_FLAG_READ|VMA_FLAG_WRITE:
                pflags|=PAGE_PTE_RW;
                break;
            case VMA_FLAG_READ|VMA_FLAG_EXECUTE:
            case VMA_FLAG_READ:
            default:
                break;
        }
    }

    switch(flags&VMA_FLAG_CACHE_MASK)
    {
        case VMA_FLAG_CACHE_WB:
            break;
        case VMA_FLAG_CACHE_WP:
            pflags|=PAGE_PDE_PAT|PAGE_PTE_PAT|PAGE_PTE_PWT;
            break;
        case VMA_FLAG_CACHE_WT:
            pflags|=PAGE_PTE_PWT;
            break;
        case VMA_FLAG_CACHE_WC:
            pflags|=PAGE_PDE_PAT|PAGE_PTE_PAT;
            break;
        case VMA_FLAG_CACHE_UCM:
            pflags|=PAGE_PTE_PCD;
            break;
        case VMA_FLAG_CACHE_UC:
        default:
            pflags|=PAGE_PTE_PWT|PAGE_PTE_PCD;
            break;
    }

    return pflags;
}

/**
 * 将物理内存块映射到4级分页内。
 * 
 * @param root  4级分页根地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pml4_map(uintn root,uintn vaddr,uintn paddr,uintn pages,uint64 flags)
{
    
}

/**
 * 将物理内存块映射到5级分页内。
 * 
 * @param root  5级分页根地址。
 * @param vaddr 映射目标起始地址。
 * @param paddr 映射物理起始地址。
 * @param pages 内存块页数。
 * @param flags 映射标志。
 * 
 * @return 无返回值。
 */
static void page_pml5_map(uintn root,uintn vaddr,uintn paddr,uintn pages,uint64 flags)
{

}

/**
 * 初始化内核页表操作库。
 * 
 * @param params 启动参数。
 * 
 * @return 无返回值。
 */
void memory_page_init(aos_boot_params* params)
{
    assert((params->memory.direct_base&(SIZE_1GB-1))==0);
    assert(params->memory.direct_base<(uintn)-56*SIZE_512GB);
    assert(params->state.state&AOS_STATE_LA57?params->memory.direct_base>=(uintn)-256*SIZE_256TB:
        params->memory.direct_base>=(uintn)-256*SIZE_512GB);
    
    aos_boot_memory* node=params->memory.memory_map;
    while(node!=null&&node->type!=AOS_BOOT_MEMORY_PAGE_TABLE_POOL)
    {
        node=node->next;
    }

    if(node==null)
    {
        panic("Page table pool is not found in the memory map.");
    }
    if((node->start&(SIZE_4KB-1))!=0||(node->size&(SIZE_4KB-1))!=0)
    {
        panic("Page table pool is not 4K-aligned.");
    }

    early_pool_base=node->start;
    early_pool_pages=node->size>>12;
    early_bitmap=params->memory.pt_pool_map;
    early_bitmap_size=params->memory.pt_map_length;
    if(early_pool_pages==0||early_bitmap==null||early_bitmap_size!=((early_pool_pages+7)>>3))
    {
        panic("Page table pool parameters are invalid.");
    }

    alloc=page_early_pool_alloc;
    free=page_early_pool_free;
    
    direct_base=params->memory.direct_base;
    nx=params->features.features&AOS_FEATURES_NX?true:false;
    page1gb=params->features.features&AOS_FEATURES_PAGE1GB?true:false;
    if(params->state.state&AOS_STATE_LA57)
    {

    }
    else
    {
    
    }
}