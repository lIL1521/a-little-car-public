#include "io.h"

void app_main_io_received(void)
{
    // 1. 从串口读取数据
    // 注意：这里设置超时 200ms。如果硬件回路正常，数据会在几十毫秒内回来。
    // 如果 200ms 还没收到数据，说明本次发送失败或线路断开。
    int len = uart_read_bytes(UART_NUM, shared_data.buffer, sizeof(shared_data.buffer) - 1, pdMS_TO_TICKS(200));
    
    if (len > 0) {
        shared_data.buffer[len] = '\0'; // 添加字符串结束符
        shared_data.data_len = len;
        
        // 2. 输出到终端
        printf("[Recv Func] Success! Read %d bytes: %s\n", len, (char *)shared_data.buffer);
    } else {
        printf("[Recv Func] Timeout or Error.\n");
        shared_data.data_len = 0;
    }
    
    // 清除标志位，为下一次循环做准备
    shared_data.transfer_done = false;
}