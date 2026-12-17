/**
 * 内核内存池分配器。
 * @date 2026-03-12
 * 
 * Copyright (c) 2026 Tony Chen Smith
 * 
 * SPDX-License-Identifier: MIT
 */
#include <memory/pool.h>
#include <panic/assert.h>
#include <support/memory.h>
#include <support/util.h>

#include "init.h"

/**
 * 内存池结点。
 */
typedef struct _pool_tlsf_node pool_tlsf_node;

struct _pool_tlsf_node
{
    uintn           psize; /*前一物理连续结点大小。*/
    uintn           csize; /*当前结点大小。*/
    pool_tlsf_node* prev;  /*链表前一结点。*/
    pool_tlsf_node* next;  /*链表下一结点。*/
};

/**
 * 内存池元数据。
 */
typedef struct _pool_tlsf_meta
{
    uint32          fl_bitmap;      /*第一级位图。*/
    uint8           sl_bitmap[32];  /*第二级位图。*/
    pool_tlsf_node* free[32][8][2]; /*空闲块链表。*/
    pool_tlsf_node* alloc[2];       /*已分配块链表。*/
} pool_tlsf_meta;

/**
 * 当前内存池元数据。
 */
static pool_tlsf_meta pool_meta;

/**
 * 内存池新增页面申请。
 * 
 * @param pages 申请页数。
 * 
 * @return 申请成功返回一个非零线性地址。
 */
static unused void* (*pool_page_alloc)(uintn pages)=null;

/**
 * 内存池释放申请页面。
 * 
 * @param base  释放页面线性基址。
 * @param pages 释放页数。
 * 
 * @return 无返回值。
 */
static unused void (*pool_page_free)(void* base,uintn pages)=null;

/**
 * 将大小信息和块空闲状态打包。
 * 
 * @param size 大小信息。
 * @param free 块空闲状态信息。空闲块为真。
 * 
 * @return 打包后数据。
 */
static inline uintn pool_pack_size(uintn size,bool free)
{
    return free?size|BIT0:size&(UINTN_MAX^BIT0);
}

/**
 * 获取打包信息中的大小信息。
 * 
 * @param packed 打包信息。
 * 
 * @return 大小信息。
 */
static inline uintn pool_get_size(uintn packed)
{
    return packed&(UINTN_MAX^BIT0);
}

/**
 * 设置第一级位图。
 * 
 * @param bitmap 位图。
 * @param fl     第一级。
 * 
 * @return 置位后的位图。
 */
static inline uint32 pool_set_fl(uint32 bitmap,uintn fl)
{
    return bitmap|(1U<<fl);
}

/**
 * 清除第一级位图。
 * 
 * @param bitmap 位图。
 * @param fl     第一级。
 * 
 * @return 清位后的位图。
 */
static inline uint32 pool_clear_fl(uint32 bitmap,uintn fl)
{
    return bitmap&~(1U<<fl);
}

/**
 * 设置第二级位图。
 * 
 * @param bitmap 位图。
 * @param sl     第二级。
 * 
 * @return 置位后的位图。
 */
static inline uint8 pool_set_sl(uint8 bitmap,uintn sl)
{
    return bitmap|(1U<<sl);
}

/**
 * 清除第二级位图。
 * 
 * @param bitmap 位图。
 * @param sl     第二级。
 * 
 * @return 清位后的位图。
 */
static inline uint8 pool_clear_sl(uint8 bitmap,uintn sl)
{
    return bitmap&~(1U<<sl);
}

/**
 * 获取打包信息中的块空闲状态信息。
 * 
 * @param packed 打包信息。
 * 
 * @return 块空闲状态信息。
 */
static inline bool pool_is_free(uintn packed)
{
    return packed&BIT0?true:false;
}

/**
 * 获取结点大小对应的第一级索引。小于64统一归为0，大于等于128GB的统一归为31。
 * 
 * @param size 结点大小。
 * 
 * @return 对应的第一级索引。
 */
static inline uintn pool_get_fl_index(uintn size)
{
    size=pool_get_size(size);
    if(size<64)
    {
        return 0;
    }
    uintn fl=sizeof(uintn)*8-count_leading_zeros(size)-7;
    return fl>31?31:fl;
}

/**
 * 获取结点大小对应的第二级索引。
 * 
 * @param size     结点大小。
 * @param fl_index 对应的第一级索引。
 * 
 * @return 对应的第二级索引。
 */
static inline uintn pool_get_sl_index(uintn size,uintn fl_index)
{
    size=pool_get_size(size);
    if(size<64||fl_index>=31)
    {
        return 0;
    }
    return (size>>(fl_index+3))&0x7;
}

/**
 * 内存池链表添加结点。
 * 
 * @param head 链表。
 * @param node 待添加结点。
 * 
 * @return 无返回值。
 */
static inline void pool_list_add(pool_tlsf_node** list,pool_tlsf_node* node)
{
    node->prev=null;
    node->next=list[0];
    if(list[0]==null)
    {
        list[1]=node;
    }
    else
    {
        list[0]->prev=node;
    }
    list[0]=node;
}

/**
 * 内存池链表删除结点。
 * 
 * @param list 链表。
 * @param node 待删除结点。
 * 
 * @return 无返回值。
 */
static inline void pool_list_remove(pool_tlsf_node** list,pool_tlsf_node* node)
{
    if(node->prev!=null)
    {
        node->prev->next=node->next;
    }
    else
    {
        list[0]=node->next;
    }
    if(node->next!=null)
    {
        node->next->prev=node->prev;
    }
    else
    {
        list[1]=node->prev;
    }
    node->prev=null;
    node->next=null;
}

/**
 * 将空闲结点从内存池空闲链表中删除，并按情况标记为已分配。
 * 
 * @param size 申请所需大小。
 * @param node 结点。
 * @param fl   结点链表所在第一级。
 * @param sl   结点链表所在第二级。
 * 
 * @return 数据区基址。
 */
static void* pool_mark_alloc(uintn size,pool_tlsf_node* node,uintn fl,uintn sl)
{
    pool_list_remove(pool_meta.free[fl][sl],node);

    if(pool_meta.free[fl][sl][0]==null)
    {
        pool_meta.sl_bitmap[fl]=pool_clear_sl(pool_meta.sl_bitmap[fl],sl);
        if(pool_meta.sl_bitmap[fl]==0)
        {
            pool_meta.fl_bitmap=pool_clear_fl(pool_meta.fl_bitmap,fl);
        }
    }

    pool_tlsf_node* next=(pool_tlsf_node*)((uintn)node+pool_get_size(node->csize));
    if(pool_get_size(node->csize)-size>=64)
    {
        pool_tlsf_node* free=(pool_tlsf_node*)((uintn)node+size);
        free->psize=pool_pack_size(size,false);
        free->csize=pool_pack_size(pool_get_size(node->csize)-size,true);
        next->psize=free->csize;
        uintn free_fl=pool_get_fl_index(free->csize);
        uintn free_sl=pool_get_sl_index(free->csize,free_fl);

        pool_meta.fl_bitmap=pool_set_fl(pool_meta.fl_bitmap,free_fl);
        pool_meta.sl_bitmap[free_fl]=pool_set_sl(pool_meta.sl_bitmap[free_fl],free_sl);
        pool_list_add(pool_meta.free[free_fl][free_sl],free);

        node->csize=free->psize;
    }
    else
    {
        node->csize=pool_pack_size(node->csize,false);
        next->psize=node->csize;
    }

    pool_list_add(pool_meta.alloc,node);
    return (void*)((uintn)node+sizeof(pool_tlsf_node));
}

/**
 * 请求页面用于分配。
 * 
 * @param size 申请所需大小。
 * 
 * @return 数据区基址，请求页面失败返回空。
 */
static void* pool_request_alloc(uintn size)
{
    if(pool_page_alloc==null)
    {
        return null;
    }

    uintn pages=bytes_to_pages(size+sizeof(pool_tlsf_node));
    void* block=pool_page_alloc(pages);
    if(block==null)
    {
        return null;
    }

    uintn space=pages_to_bytes(pages)-sizeof(pool_tlsf_node);

    pool_tlsf_node* sentinel=(pool_tlsf_node*)((uintn)block+space);
    sentinel->csize=pool_pack_size(sizeof(pool_tlsf_node),false);
    pool_list_add(pool_meta.alloc,sentinel);

    pool_tlsf_node* node=(pool_tlsf_node*)block;
    node->psize=pool_pack_size(0,true);
    if(space-size>=64)
    {
        node->csize=pool_pack_size(size,false);
        pool_tlsf_node* free=(pool_tlsf_node*)((uintn)block+size);
        free->psize=node->csize;
        free->csize=pool_pack_size(space-size,true);
        uintn fl=pool_get_fl_index(free->csize);
        uintn sl=pool_get_sl_index(free->csize,fl);
        pool_meta.fl_bitmap=pool_set_fl(pool_meta.fl_bitmap,fl);
        pool_meta.sl_bitmap[fl]=pool_set_sl(pool_meta.sl_bitmap[fl],sl);
        pool_list_add(pool_meta.free[fl][sl],free);
        sentinel->psize=free->csize;
    }
    else
    {
        node->csize=pool_pack_size(space,false);
        sentinel->psize=node->csize;
    }
    pool_list_add(pool_meta.alloc,node);

    return (void*)((uintn)node+sizeof(pool_tlsf_node));
}

/**
 * 在内核内存池内申请一块内存。
 * 
 * @param size 申请大小。
 * 
 * @return 分配成功返回对应地址，分配失败返回空。
 */
void* pool_alloc(uintn size)
{
    if(size==0)
    {
        return null;
    }

    size=max(align_up(size,8),64-sizeof(pool_tlsf_node))+sizeof(pool_tlsf_node);
    uintn fl=pool_get_fl_index(size);
    uintn sl=pool_get_sl_index(size,fl);
    if(size>(uint64_c(1)<<(fl+6))+(sl<<(fl+3))&&fl<31)
    {
        if(sl==7)
        {
            fl++;
            sl=0;
        }
        else
        {
            sl++;
        }
    }

    if(fl==31)
    {
        pool_tlsf_node* node=pool_meta.free[31][0][0];
        while(node!=null)
        {
            if(size<=pool_get_size(node->csize))
            {
                return pool_mark_alloc(size,node,31,0);
            }
            node=node->next;
        }
        return pool_request_alloc(size);
    }

    uintn find_fl=count_trailing_zeros(pool_meta.fl_bitmap&(UINT32_MAX<<fl));
    if(find_fl>31)
    {
        return pool_request_alloc(size);
    }
    else if(find_fl==fl)
    {
        uintn find_sl=count_trailing_zeros((uintn)pool_meta.sl_bitmap[find_fl]&(UINT8_MAX<<sl));
        if(find_sl>8)
        {
            find_fl=count_trailing_zeros(pool_meta.fl_bitmap&(UINT32_MAX<<(find_fl+1)));
            if(find_fl>31)
            {
                return pool_request_alloc(size);
            }
            else
            {
                find_sl=count_trailing_zeros(pool_meta.sl_bitmap[find_fl]);
            }
        }
        return pool_mark_alloc(size,pool_meta.free[find_fl][find_sl][0],find_fl,find_sl);
    }
    else
    {
        uintn find_sl=count_trailing_zeros(pool_meta.sl_bitmap[find_fl]);
        return pool_mark_alloc(size,pool_meta.free[find_fl][find_sl][0],find_fl,find_sl);
    }
}

/**
 * 向内核内存池释放一块内存。
 * 
 * @param p 被释放指针。
 * 
 * @return 无返回值。
 */
void pool_free(void* p)
{
    if(p==null)
    {
        return;
    }

    pool_tlsf_node* node=(pool_tlsf_node*)((uintn)p-sizeof(pool_tlsf_node));
    if(pool_get_size(node->csize)<64||pool_get_size(node->csize)%8!=0)
    {
        return;
    }

    pool_list_remove(pool_meta.alloc,node);
    pool_tlsf_node* next=(pool_tlsf_node*)((uintn)node+pool_get_size(node->csize));
    if(pool_is_free(next->csize))
    {
        uintn next_fl=pool_get_fl_index(next->csize);
        uintn next_sl=pool_get_sl_index(next->csize,next_fl);
        pool_list_remove(pool_meta.free[next_fl][next_sl],next);
        if(pool_meta.free[next_fl][next_sl][0]==null)
        {
            pool_meta.sl_bitmap[next_fl]=pool_clear_sl(pool_meta.sl_bitmap[next_fl],next_sl);
            if(pool_meta.sl_bitmap[next_fl]==0)
            {
                pool_meta.fl_bitmap=pool_clear_fl(pool_meta.fl_bitmap,next_fl);
            }
        }
        node->csize=pool_pack_size(pool_get_size(node->csize)+pool_get_size(next->csize),
            true);
        next=(pool_tlsf_node*)((uintn)next+pool_get_size(next->csize));
        next->psize=node->csize;
    }
    else
    {
        node->csize=pool_pack_size(node->csize,true);
        next->psize=node->csize;
    }

    if(pool_is_free(node->psize)&&pool_get_size(node->psize)>0)
    {
        pool_tlsf_node* prev=(pool_tlsf_node*)((uintn)node-pool_get_size(node->psize));
        uintn prev_fl=pool_get_fl_index(prev->csize);
        uintn prev_sl=pool_get_sl_index(prev->csize,prev_fl);
        pool_list_remove(pool_meta.free[prev_fl][prev_sl],prev);
        if(pool_meta.free[prev_fl][prev_sl][0]==null)
        {
            pool_meta.sl_bitmap[prev_fl]=pool_clear_sl(pool_meta.sl_bitmap[prev_fl],prev_sl);
            if(pool_meta.sl_bitmap[prev_fl]==0)
            {
                pool_meta.fl_bitmap=pool_clear_fl(pool_meta.fl_bitmap,prev_fl);
            }
        }
        prev->csize=pool_pack_size(pool_get_size(node->csize)+pool_get_size(prev->csize),
            true);
        node=prev;
        next->psize=node->csize;
    }

    if(pool_get_size(next->csize)==sizeof(pool_tlsf_node)&&node->psize==1)
    {
        pool_list_remove(pool_meta.alloc,next);
        uintn pages=bytes_to_pages(pool_get_size(node->csize)+sizeof(pool_tlsf_node));
        pool_page_free(node,pages);
    }
    else
    {
        uintn node_fl=pool_get_fl_index(node->csize);
        uintn node_sl=pool_get_sl_index(node->csize,node_fl);
        pool_meta.fl_bitmap=pool_set_fl(pool_meta.fl_bitmap,node_fl);
        pool_meta.sl_bitmap[node_fl]=pool_set_sl(pool_meta.sl_bitmap[node_fl],node_sl);
        pool_list_add(pool_meta.free[node_fl][node_sl],node);
    }
}

/**
 * 初始化内核内存池。
 * 
 * @param pool  内核内存池基址。
 * @param pages 内存块页数。
 * 
 * @return 无返回值。
 */
void memory_pool_init(uintn pool,uintn pages)
{
    assert(pool!=0&&pages>0);
    memory_zero(&pool_meta,sizeof(pool_tlsf_meta));

    pool_tlsf_node* node=(pool_tlsf_node*)pool;
    node->psize=pool_pack_size(0,false);
    node->csize=pool_pack_size(pages_to_bytes(pages)-sizeof(pool_tlsf_node),true);
    uintn fl=pool_get_fl_index(node->csize);
    uintn sl=pool_get_sl_index(node->csize,fl);
    pool_meta.fl_bitmap=pool_set_fl(pool_meta.fl_bitmap,fl);
    pool_meta.sl_bitmap[fl]=pool_set_sl(pool_meta.sl_bitmap[fl],sl);
    pool_list_add(pool_meta.free[fl][sl],node);

    pool_tlsf_node* sentinel=(pool_tlsf_node*)((uintn)node+pool_get_size(node->csize));
    sentinel->psize=node->csize;
    sentinel->csize=pool_pack_size(sizeof(pool_tlsf_node),false);
    pool_list_add(pool_meta.alloc,sentinel);
}