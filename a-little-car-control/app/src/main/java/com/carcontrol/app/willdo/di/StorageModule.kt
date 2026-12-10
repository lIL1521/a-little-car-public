package com.carcontrol.app.willdo.di

import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.local.ServerConfigDao
import com.carcontrol.app.willdo.data.repository.AuthRepository
import com.carcontrol.app.willdo.data.repository.DeviceRepository
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.components.SingletonComponent
import javax.inject.Singleton

@Module
@InstallIn(SingletonComponent::class)
object StorageModule {

    @Provides
    @Singleton
    fun provideDeviceRepository(storage: SecureStorage): DeviceRepository {
        return DeviceRepository(storage)
    }

    @Provides
    @Singleton
    fun provideAuthRepository(
        api: com.carcontrol.app.willdo.data.remote.ApiService,
        storage: SecureStorage,
        deviceRepository: DeviceRepository,
        serverConfigDao: ServerConfigDao
    ): AuthRepository {
        return AuthRepository(api, storage, deviceRepository, serverConfigDao)
    }
}