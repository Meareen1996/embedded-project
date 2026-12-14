#include <stdio.h>
#include "ring_buffer.h"

#define BUF_SIZE 5

int main(void)
{
    uint8_t raw_pool[BUF_SIZE]; // 静态分配的底层物理内存数组
    RingBuffer_t uart_rx_rb;    // 实例化环形缓冲区管理结构体

    // 1.初始化（把数组首地址 raw_pool传进去）
    rb_init(&uart_rx_rb, raw_pool, BUF_SIZE);

    // 2. 模拟连续写入5个字节（0xA1 ~ 0xA5）
    printf("--- 开始写入数据 ---\n");

    for (uint8_t i = 1; i <= 5; i++) {
        uint8_t byte_to_send = 0xA0 + i;
        if (rb_push(&uart_rx_rb, byte_to_send)) {
            printf("写入成功:0x%02X(head=%d,tail=%d)\n", byte_to_send, uart_rx_rb.head,
                   uart_rx_rb.tail);
        } else {
            printf("缓冲区已满！丢弃数据：0x%02X\n", byte_to_send);
        }
    }

    // 3.读出2个字节，腾出前面两个格子
    printf("\n--- 读取2个字节 ---\n");

    uint8_t received_byte = 0;
    for (int i = 0; i < 2; i++) {
        // 注意这里传的是 &received_byte(变量的地址)
        if (rb_pop(&uart_rx_rb, &received_byte)) {
            printf("读出数据：0x%02X(head=%d,tail=%d)\n", received_byte, uart_rx_rb.head,
                   uart_rx_rb.tail);
        }
    }

    // 4.再写入2个新字节(0xB1;0xB2),观察head指针如何绕回数组开头
    printf("\n--- 测试环形回绕写入 ---\n");
    uint8_t new_bytes[] = {0xB1, 0xB2};
    for (int i = 0; i < 2; i++) {
        if (rb_push(&uart_rx_rb, new_bytes[i])) {
            printf("写入数据：0x%02X(head=%d,tail=%d)\n", new_bytes[i], uart_rx_rb.head,
                   uart_rx_rb.tail);
        }
    }

    return 0;
}
