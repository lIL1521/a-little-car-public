#ifndef __SD_LOCK_H
#define __SD_LOCK_H

/**
 * @brief  SD 卡 USB 会话 / 文件锁 / 临时文件合并 状态管理
 *
 * 语义（与产品约定一致）：
 *  - 卡对 USB 主机（Type-C）恒为只读；固件（日志/传感器）仍可写卡。
 *  - 平时固件写主文件 LOG.TXT（NORMAL）。
 *  - USB 主机开始读盘时进入 LOCKED：锁状态只存 RAM，不写卡；
 *    固件写请求改写到临时文件 LOG.TMP（不阻塞、不加锁等待）。
 *  - USB 主机读完（活动超时）自动 END：把 LOG.TMP 合并进 LOG.TXT
 *    （仅当临时文件确实存在），回到 NORMAL；不再做整文件备份。
 *  - 开机只查一次卡；若发现残留 LOCK.LCK（旧固件异常掉电），视为脏卡，
 *    预先释放锁文件并清除可能损坏的临时文件，再恢复正常写入。
 *  - 写卡过程中掉卡：立即置故障、阻断 SD，并挂起一条报警日志。
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>

typedef enum {
	SD_SESS_NORMAL = 0,   /* 正常：固件写主文件 */
	SD_SESS_LOCKED = 1,   /* USB 会话中：固件写临时文件 */
	SD_SESS_FAULT  = 2    /* 故障（掉卡/写失败）：丢弃写入 */
} sd_sess_state_t;

/** 状态/信号量初始化（调度器启动前调用）。 */
void sd_lock_init(void);

/** 开机一次性查卡 + 脏卡恢复。返回 0 表示卡可用。 */
int sd_lock_boot(void);

/** 当前会话状态。 */
sd_sess_state_t sd_lock_state(void);

/** 卡是否可用（已就绪且非故障）。 */
int sd_lock_media_ok(void);

/** USB 读活动刷新（可在中断上下文调用，只置标志）。 */
void sd_lock_usb_touch(void);

/** 标记介质错误（可在中断上下文调用，只置标志+报警）。 */
void sd_lock_media_error(void);

/** 会话监控：由专用任务周期调用，负责 begin/end 与报警输出。 */
void sd_lock_monitor(void);

/** 落卡记录格式（定长二进制，62 字节/条）。
 *  ASCII 文本一条约 120 B，这里砍到一半；字段单位固定写在注释里，PC 端按
 *  `uint32/float/int32` 顺序解析即可，不掉入浮点打印的精度/格式陷阱。 */
typedef struct __attribute__((packed)) {
	uint32_t t_ms;        /* 记录时刻 (ms)      */
	float    accel[3];    /* g                  */
	float    gyro[3];     /* °/s                */
	float    quat[4];     /* 归一化四元数         */
	int32_t  lat;         /* 1e-7 度            */
	int32_t  lon;         /* 1e-7 度            */
	int32_t  alt;         /* 0.01 m             */
	uint8_t  marker_imu;  /* IMU 时间戳标记      */
	uint8_t  marker_gps;  /* GPS 时间戳标记      */
	int32_t  gps_status;  /* GPS 状态            */
} sd_log_rec_t;

/** 日志/传感器写入入口：数据先进写入缓冲。
 *  主机读盘会话期间只进 RAM（绝不碰 SDIO），会话结束后统一落 LOG.TMP 再合并；
 *  主机空闲时常开句柄直写 LOG.BIN，满 512 B 自动提交、满 32 行或 1 秒才 f_sync。 */
int sd_lock_write(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* __SD_LOCK_H */
