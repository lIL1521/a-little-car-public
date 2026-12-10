#include "probe_uart.h"
#include "io.h"
#include "swo.h"
#include <Arduino.h>

static bool s_probe_enabled = false;

void probe_uart_init(void)
{
}

void probe_uart_set_enable(bool en)
{
    s_probe_enabled = en;
}

bool probe_uart_is_enabled(void)
{
    return s_probe_enabled;
}

/**
 * @brief 格式化 data 到 Log（hex 空格分隔）
 * ponytail: 原为每字节 3 次 Log.print（慢，且会被其它任务插进半行），
 * 改为拼成一行后单次输出（一次调用 = 一次加锁 = 整行原子）。
 */
static void print_hex_data(uint8_t len, const uint8_t *data)
{
    static const char hexd[] = "0123456789ABCDEF";
    char line[MAX_DATA_LEN * 3 + 1];
    size_t pos = 0;

    if (len > MAX_DATA_LEN) {
        len = MAX_DATA_LEN;   /* 协议载荷上限，防越界 */
    }
    for (uint8_t i = 0; i < len; i++) {
        if (i > 0) line[pos++] = ' ';
        line[pos++] = hexd[data[i] >> 4];
        line[pos++] = hexd[data[i] & 0x0F];
    }
    line[pos] = '\0';
    Log.print(line);
}

void probe_uart_rx_packet(uint8_t cmd, uint8_t len, const uint8_t *data)
{
    if (!s_probe_enabled) return;

    /* ponytail: 一行由多次 Log.print 拼出，单次 print 各自加锁＝行内可被插断，
       故整行整体持锁（递归锁，print 内部再取一次不会死锁）。 */
    Log.lock();

    if (cmd == CMD_HEARTBEAT) {
        Log.print("[UART HB] rx len=");
        Log.print(len);
        if (len >= 2 && data[0] == 0x00 && data[1] == 0x00) {
            Log.print(", ack=0");
        }
        Log.println();
        Log.unlock();
        return;
    }

    Log.print("[UART RX] cmd=0x");
    if (cmd < 0x10) Log.print('0');
    Log.print(cmd, HEX);
    Log.print(" len=");
    Log.print(len);
    if (len > 0 && data != NULL) {
        Log.print(" data=");
        print_hex_data(len, data);
    }
    Log.println();
    Log.unlock();
}

void probe_uart_tx_packet(uint8_t cmd, uint8_t len, const uint8_t *data)
{
    if (!s_probe_enabled) return;

    Log.lock();

    if (cmd == CMD_HEARTBEAT) {
        Log.print("[UART HB] tx len=");
        Log.print(len);
        Log.println();
        Log.unlock();
        return;
    }

    Log.print("[UART TX] cmd=0x");
    if (cmd < 0x10) Log.print('0');
    Log.print(cmd, HEX);
    Log.print(" len=");
    Log.print(len);
    if (len > 0 && data != NULL) {
        Log.print(" data=");
        print_hex_data(len, data);
    }
    Log.println();
    Log.unlock();
}
