package com.carcontrol.app.ui.ui_luoji

/**
 * 配置验证业务逻辑
 * 集中管理语音识别、大模型等配置对话框的输入验证规则
 *
 * 生命周期感知：无状态纯函数，可直接在 Composable 中调用
 */
object ConfigValidationLogic {

    /**
     * 验证 URL 地址格式
     * @param url 待验证的 URL
     * @return 非空时表示错误信息，null 表示通过验证
     */
    fun validateUrl(url: String): String? {
        val trimmed = url.trim()
        if (trimmed.isEmpty()) return null // 允许为空
        return if (trimmed.startsWith("http://") || trimmed.startsWith("https://")) {
            null // 通过
        } else {
            "地址必须以 http:// 或 https:// 开头"
        }
    }

    /**
     * 验证语音识别配置：地址（非空时需合法 URL）+ API 密钥不能为空
     * @return true 表示可通过确认
     */
    fun canConfirmVoiceConfig(address: String, apiKey: String): Boolean {
        val addressValid = validateUrl(address) == null
        val apiKeyValid = apiKey.isNotBlank()
        return addressValid && apiKeyValid
    }

    /**
     * 验证大模型配置：API Key 非空 + 地址（非空时需合法 URL）+ Prompt 非空
     * @return true 表示可通过确认
     */
    fun canConfirmLlmConfig(apiKey: String, address: String, prompt: String): Boolean {
        val apiKeyValid = apiKey.isNotBlank()
        val addressValid = validateUrl(address) == null
        val promptValid = prompt.isNotBlank()
        return apiKeyValid && addressValid && promptValid
    }
}
