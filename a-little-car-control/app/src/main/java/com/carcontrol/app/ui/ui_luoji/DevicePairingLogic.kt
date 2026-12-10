package com.carcontrol.app.ui.ui_luoji

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.wifi.WifiInfo
import android.net.wifi.WifiManager
import timber.log.Timber

/**
 * 设备配网业务逻辑
 * 处理WiFi检测、服务器URL验证、配网模拟等逻辑
 */
object DevicePairingLogic {

    /**
     * 检测当前连接的WiFi SSID
     * 仅检测已连接的WiFi网络（Android 15+ 禁止读取热点配置）
     *
     * @param context Android上下文
     * @return 当前WiFi SSID，若未连接WiFi则返回空字符串
     */
    fun detectCurrentWifi(context: Context): String {
        // 1) 通过 ConnectivityManager 获取已连接 WiFi 的 SSID（现代 API，兼容 SDK 36）
        val wifiSsid = try {
            val connMgr = context.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
            val network = connMgr?.activeNetwork
            val caps = network?.let { connMgr.getNetworkCapabilities(it) }
            if (caps?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true) {
                val wifiInfo = caps.transportInfo as? WifiInfo
                val raw = wifiInfo?.ssid
                Timber.d("detectWifi[1] ConnectivityManager: raw='%s'", raw)
                raw?.trim('"')?.takeIf {
                    it.isNotBlank() && it != "<unknown ssid>" && it != "0x"
                } ?: ""
            } else {
                Timber.d("detectWifi[1] ConnectivityManager: no WiFi transport")
                ""
            }
        } catch (e: Exception) {
            Timber.w(e, "detectWifi[1] ConnectivityManager exception")
            ""
        }
        if (wifiSsid.isNotEmpty()) {
            Timber.d("detectWifi: OK via ConnectivityManager -> %s", wifiSsid)
            return wifiSsid
        }

        // 2) 降级方案：通过 WifiManager
        val wifiSsid2 = try {
            val wifiManager = context.getSystemService(Context.WIFI_SERVICE) as? WifiManager
            val wifiInfo = wifiManager?.connectionInfo
            val raw = wifiInfo?.ssid
            Timber.d("detectWifi[2] WifiManager: raw='%s'", raw)
            val ssid = raw?.trim('"')
            if (!ssid.isNullOrEmpty() && ssid != "<unknown ssid>" && ssid != "0x") ssid else ""
        } catch (e: Exception) {
            Timber.w(e, "detectWifi[2] WifiManager exception")
            ""
        }
        if (wifiSsid2.isNotEmpty()) {
            Timber.d("detectWifi: OK via WifiManager -> %s", wifiSsid2)
        } else {
            Timber.d("detectWifi: not connected to WiFi")
        }
        return wifiSsid2
    }

    /**
     * 验证服务器URL格式是否正确
     *
     * @param url 待验证的URL
     * @return true表示URL格式有效
     */
    fun validateServerUrl(url: String): Boolean {
        return url.isNotEmpty() && (url.startsWith("http://") || url.startsWith("https://"))
    }

    /**
     * 获取默认服务器历史记录
     */
    fun getDefaultServerHistory(): List<String> {
        return listOf(
            "http://192.168.4.1",
            "http://192.168.1.100",
            "http://carcontrol.local"
        )
    }

    /**
     * 配网最大重试次数
     */
    const val MAX_PROVISION_ATTEMPTS = 3
}
