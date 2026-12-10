#ifndef __USB_MSC_H
#define __USB_MSC_H

/**
 * @brief  Type-C USB 大容量存储（MSC）设备挂载
 * @note   将 SD 卡映射为 USB 主机可见的“可移动磁盘”。
 *         - 对 USB 主机恒为只读（STORAGE_IsWriteProtected 返回真）。
 *         - 与固件写卡经 sd_bus 总线互斥串行化。
 *         - 暂不纳入主循环，由独立 FreeRTOS 任务驱动。
 */

#ifdef __cplusplus
extern "C" {
#endif

/** 启动 USB MSC 设备（须在 FreeRTOS 调度器启动后调用）。返回 0 成功。 */
int  usb_msc_hw_start(void);

/** 创建 USB MSC 挂载任务（setup() 中、调度器启动前调用）。 */
void usb_msc_start_task(void);

#ifdef __cplusplus
}
#endif

#endif /* __USB_MSC_H */
