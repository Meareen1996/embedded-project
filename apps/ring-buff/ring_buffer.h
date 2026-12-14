/**
 * 把数据结构和对外暴露的接口声明写在.h头文件里，把具体实现写在.c源文件里
 */
#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdint.h>  //引入标准定长整数类型，如uint8_t,uint16_t(嵌入式必备)
#include <stdbool.h> //引入标准布尔类型bool,true,false

// 定义环形缓冲区结构体

typedef struct {
    uint8_t *buffer;        // 指向实际存放字节数据的数组首地址（内存由外部传入，不用malloc）
    uint16_t capacity;      // 缓存区总容量
    volatile uint16_t head; // 写指针（生产者索引）：必须加volatile,防止硬件中断写入
    volatile uint16_t tail; // 读指针（消费者索引）：必须加volatile

} RingBuffer_t;

// 对外暴露的4个标准操作函数
void rb_init(RingBuffer_t *rb, uint8_t *pool, uint16_t size);
bool rb_push(RingBuffer_t *rb, uint8_t data);
bool rb_pop(RingBuffer_t *rb, uint8_t *out_data);
bool rb_is_empty(const RingBuffer_t *rb);

#endif
