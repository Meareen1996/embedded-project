/**
 * 环形缓冲区
 * 在物联网设备(比如电单车的蓝牙串口、GPS模块)里，底层硬件中断每收到1个字节就会往缓冲区里塞，
 * 而主程序在另一个地方按自己的节奏往外读--环形缓冲区就是连接这两个异步节奏的核心桥梁
 */
#include "ring_buffer.h"

// 1. 初始化环形缓冲区
void rb_init(RingBuffer_t *rb, uint8_t *pool, uint16_t size)
{
    rb->buffer = pool;
    rb->capacity = size;
    rb->head = 0;
    rb->tail = 0;
}

// 2.判断是否为空
bool rb_is_empty(const RingBuffer_t *rb) { return rb->head == rb->tail; }

// 3.写入1个字节（模拟串口中断收到数据）
bool rb_push(RingBuffer_t *rb, uint8_t data)
{
    // 计算下一个写入位置（到末尾自动绕回0）
    uint16_t next_head = (rb->head + 1) % rb->capacity;
    // 如果下一个位置撞上了读指针tail，说明缓冲区已满，拒绝写入防止覆盖未读数据
    if (next_head == rb->tail) {
        return false;
    }

    rb->buffer[rb->head] = data; // 存入数据
    rb->head = next_head;        // 更新写指针

    return true;
}

// 4.读取1个字节（模拟主循环走数据）
bool rb_pop(RingBuffer_t *rb, uint8_t *out_data)
{

    // 如果为空，无数据可读
    if (rb_is_empty(rb)) {
        return false;
    }

    *out_data = rb->buffer[rb->tail]; // 通过解引用 *out_data 把数据写回外部变量

    rb->tail = (rb->tail + 1) % rb->capacity; // 更新读指针

    return true;
}
