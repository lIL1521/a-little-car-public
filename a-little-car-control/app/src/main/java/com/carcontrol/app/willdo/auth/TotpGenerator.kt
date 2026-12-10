package com.carcontrol.app.willdo.auth

import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class TotpGenerator @Inject constructor() {

    companion object {
        private const val TIME_STEP_SECONDS = 30
        private const val CODE_DIGITS = 6
        private const val ALGORITHM = "HmacSHA1"
    }

    /**
     * 根据 Base32 编码的 secret 生成当前 6 位 TOTP
     */
    fun generate(secret: String): String {
        val key = decodeBase32(secret)
        // 防御：密钥全为非法字符（或历史遗留的纯 '=' 填充）时 decodeBase32 得空数组，
        // SecretKeySpec 会抛 IllegalArgumentException: Empty key 导致闪退
        if (key.isEmpty()) return ""
        val timeStep = System.currentTimeMillis() / 1000 / TIME_STEP_SECONDS
        val timeBytes = longToBytes(timeStep)
        val hmac = computeHmac(key, timeBytes)
        return truncateHmac(hmac)
    }

    /**
     * 获取当前时间步的剩余秒数（用于 UI 刷新）
     */
    fun getRemainingSeconds(): Int {
        val elapsed = System.currentTimeMillis() / 1000 % TIME_STEP_SECONDS
        return TIME_STEP_SECONDS - elapsed.toInt()
    }

    private fun decodeBase32(base32: String): ByteArray {
        val cleanInput = base32.uppercase()
            .replace("=", "")
            .replace(" ", "")

        val lookup = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"
        var buffer = 0
        var bitsLeft = 0
        val result = mutableListOf<Byte>()

        for (char in cleanInput) {
            val value = lookup.indexOf(char)
            if (value < 0) continue
            buffer = (buffer shl 5) or value
            bitsLeft += 5
            if (bitsLeft >= 8) {
                bitsLeft -= 8
                result.add((buffer shr bitsLeft and 0xFF).toByte())
            }
        }
        return result.toByteArray()
    }

    private fun longToBytes(value: Long): ByteArray {
        val result = ByteArray(8)
        for (i in 7 downTo 0) {
            result[i] = (value shr (8 * (7 - i)) and 0xFF).toByte()
        }
        return result
    }

    private fun computeHmac(key: ByteArray, data: ByteArray): ByteArray {
        val mac = Mac.getInstance(ALGORITHM)
        mac.init(SecretKeySpec(key, ALGORITHM))
        return mac.doFinal(data)
    }

    private fun truncateHmac(hmac: ByteArray): String {
        val offset = hmac.last().toInt() and 0x0F
        val binary = ((hmac[offset].toInt() and 0x7F) shl 24) or
                ((hmac[offset + 1].toInt() and 0xFF) shl 16) or
                ((hmac[offset + 2].toInt() and 0xFF) shl 8) or
                (hmac[offset + 3].toInt() and 0xFF)

        val otp = binary % 1_000_000
        return otp.toString().padStart(CODE_DIGITS, '0')
    }
}