package com.carcontrol.app.willdo.domain

object InputValidator {

    data class ValidationResult(
        val isValid: Boolean,
        val errorMessage: String? = null
    )

    /**
     * 验证速度值
     */
    fun validateSpeed(speed: Int): ValidationResult {
        if (speed !in 0..100) {
            return ValidationResult(false, "速度范围 0~100")
        }
        return ValidationResult(true)
    }

    /**
     * 验证转向值
     */
    fun validateTurn(turn: Int): ValidationResult {
        if (turn !in -100..100) {
            return ValidationResult(false, "转向范围 -100~100")
        }
        return ValidationResult(true)
    }
}