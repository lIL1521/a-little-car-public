package com.carcontrol.app.willdo.data.model

object BleProtocol {

    const val SERVICE_UUID = "0000ffff-0000-1000-8000-00805f9b34fb"
    const val WRITE_CHAR_UUID = "0000ff01-0000-1000-8000-00805f9b34fb"
    const val NOTIFY_CHAR_UUID = "0000ff02-0000-1000-8000-00805f9b34fb"

    // 指令类型
    const val CMD_WIFI_CONFIG: Byte = 0x01
    const val CMD_WIFI_RESULT_REQ: Byte = 0x02
    const val CMD_PAIR: Byte = 0x03
    const val CMD_CONTROL: Byte = 0x04
    const val CMD_RESET_WIFI: Byte = 0x05
    const val CMD_CHANNEL_SWITCH: Byte = 0x06
    const val CMD_HEARTBEAT: Byte = 0x07
    const val CMD_SERVER_CONFIG: Byte = 0x08
    const val CMD_UNPAIR: Byte = 0x09      // 终止配对（预留，暂未启用）

    // 响应类型
    const val RESP_WIFI_RESULT: Byte = 0x80.toByte()
    const val RESP_PAIR_RESULT: Byte = 0x81.toByte()

    // 配对错误码
    const val PAIR_ERR_INVALID_TOTP: Byte = 0x01
    const val PAIR_ERR_USER_NOT_FOUND: Byte = 0x02
    const val PAIR_ERR_TIMEOUT: Byte = 0x03
    const val PAIR_ERR_MAX_DEVICES: Byte = 0x04

    fun pairErrorCodeToString(code: Byte): String = when (code) {
        PAIR_ERR_INVALID_TOTP -> "动态码错误，请检查时间同步"
        PAIR_ERR_USER_NOT_FOUND -> "账号未注册"
        PAIR_ERR_TIMEOUT -> "小车未响应，请重试"
        PAIR_ERR_MAX_DEVICES -> "已达到最大设备数（3）"
        else -> "未知错误 (0x${code.toString(16)})"
    }

    /**
     * 构造 BLE 指令帧
     * 格式: [type][seq][payload...][checksum]
     */
    fun buildFrame(type: Byte, seq: Byte, payload: ByteArray = byteArrayOf()): ByteArray {
        val frame = ByteArray(2 + payload.size + 1)
        frame[0] = type
        frame[1] = seq
        System.arraycopy(payload, 0, frame, 2, payload.size)
        frame[frame.lastIndex] = computeChecksum(frame, 0, frame.lastIndex)
        return frame
    }

    fun computeChecksum(data: ByteArray, start: Int, endExclusive: Int): Byte {
        var sum = 0
        for (i in start until endExclusive) {
            sum = (sum + data[i]) and 0xFF
        }
        return (sum xor 0xFF).toByte()
    }

    fun validateChecksum(frame: ByteArray): Boolean {
        if (frame.isEmpty()) return false
        val expected = computeChecksum(frame, 0, frame.lastIndex)
        return frame[frame.lastIndex] == expected
    }

    /**
     * 构造 WiFi 配置 Payload
     * 格式: cTW4-{"ssid":"...","password":"..."}
     */
    fun buildWifiPayload(ssid: String, password: String): ByteArray {
        val escapedSsid = ssid.replace("\\", "\\\\").replace("\"", "\\\"")
        val escapedPwd = password.replace("\\", "\\\\").replace("\"", "\\\"")
        val json = "cTW4-{\"ssid\":\"$escapedSsid\",\"password\":\"$escapedPwd\"}"
        return json.toByteArray(Charsets.UTF_8)
    }

    /**
     * 构造配对 Payload
     * 格式: [username_len][username_bytes][otp_6_ascii]
     */
    fun buildPairPayload(username: String, otp: String): ByteArray {
        val usernameBytes = username.toByteArray(Charsets.UTF_8)
        val otpBytes = otp.toByteArray(Charsets.US_ASCII)
        val payload = ByteArray(1 + usernameBytes.size + otpBytes.size)
        payload[0] = usernameBytes.size.toByte()
        System.arraycopy(usernameBytes, 0, payload, 1, usernameBytes.size)
        System.arraycopy(otpBytes, 0, payload, 1 + usernameBytes.size, otpBytes.size)
        return payload
    }

    /**
     * 构造控制指令 Payload
     * 格式: [speed][turn_high][turn_low] (speed 0~100, turn -100~100)
     */
    /**
     * 构造服务器地址 Payload
     * 格式: cTW4-{"servername":"xxx","port":1234}
     */
    fun buildServerUrlPayload(host: String, port: Int): ByteArray {
        val escapedHost = host.replace("\\", "\\\\").replace("\"", "\\\"")
        val json = "cTW4-{\"servername\":\"$escapedHost\",\"port\":$port}"
        return json.toByteArray(Charsets.UTF_8)
    }

    /**
     * 构造认证+TOTP Payload
     * 格式: cTW5-{"account":"xxx","totp":"xxx"}
     * 合并发送账号和 TOTP 动态码，等待设备回复 cTW-received
     */
    fun buildAuthTotpPayload(account: String, totp: String): ByteArray {
        val escapedAccount = account.replace("\\", "\\\\").replace("\"", "\\\"")
        val escapedTotp = totp.replace("\\", "\\\\").replace("\"", "\\\"")
        val json = "cTW5-{\"account\":\"$escapedAccount\",\"totp\":\"$escapedTotp\"}"
        return json.toByteArray(Charsets.UTF_8)
    }

    /**
     * 构造 MQTT 服务器配置 Payload
     * 格式: cTW5-{"mqtt_server":"xxx","mqtt_port":1234}
     * 下发 MQTT 服务器信息，等待设备回复 cTW-received
     */
    fun buildMqttServerPayload(host: String, port: Int): ByteArray {
        val escapedHost = host.replace("\\", "\\\\").replace("\"", "\\\"")
        val json = "cTW5-{\"mqtt_server\":\"$escapedHost\",\"mqtt_port\":$port}"
        return json.toByteArray(Charsets.UTF_8)
    }

    /**
     * 构造网络重连 Payload
     * 格式: cTW7-{"ssid":"...","password":"..."}
     * 设备重连 BLE 后，触发 ESP32 使用已有凭证连接 WiFi 并连接 MQTT
     */
    fun buildNetworkReconnectPayload(ssid: String, password: String): ByteArray {
        val escapedSsid = ssid.replace("\\", "\\\\").replace("\"", "\\\"")
        val escapedPwd = password.replace("\\", "\\\\").replace("\"", "\\\"")
        val json = "cTW7-{\"ssid\":\"$escapedSsid\",\"password\":\"$escapedPwd\"}"
        return json.toByteArray(Charsets.UTF_8)
    }

    fun buildControlPayload(speed: Int, turn: Int): ByteArray {
        val clampedSpeed = speed.coerceIn(0, 100).toByte()
        val clampedTurn = turn.coerceIn(-100, 100)
        val payload = ByteArray(3)
        payload[0] = clampedSpeed
        payload[1] = (clampedTurn shr 8 and 0xFF).toByte()
        payload[2] = (clampedTurn and 0xFF).toByte()
        return payload
    }
}