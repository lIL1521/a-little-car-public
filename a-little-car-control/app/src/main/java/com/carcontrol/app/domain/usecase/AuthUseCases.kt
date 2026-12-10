package com.carcontrol.app.domain.usecase

import com.carcontrol.app.willdo.data.repository.AuthRepository
import javax.inject.Inject

class AuthSessionUseCase @Inject constructor(
    private val authRepository: AuthRepository
) {
    fun isLoggedIn(): Boolean = authRepository.isLoggedIn

    fun username(): String? = authRepository.username
}

class LoginUseCase @Inject constructor(
    private val authRepository: AuthRepository
) {
    suspend operator fun invoke(username: String, password: String) =
        authRepository.login(username, password)
}

class LogoutUseCase @Inject constructor(
    private val authRepository: AuthRepository
) {
    suspend operator fun invoke() = authRepository.logout()
}
