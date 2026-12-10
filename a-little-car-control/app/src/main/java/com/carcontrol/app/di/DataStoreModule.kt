package com.carcontrol.app.di

import com.carcontrol.app.data.datastore.UserPreferencesStore
import com.carcontrol.app.data.repository.ColorOverridesRepository
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.components.SingletonComponent
import javax.inject.Singleton

/**
 * DataStore 及 Repository 依赖注入模块
 */
@Module
@InstallIn(SingletonComponent::class)
object DataStoreModule {

    @Provides
    @Singleton
    fun provideColorOverridesRepository(
        prefs: UserPreferencesStore
    ): ColorOverridesRepository {
        return ColorOverridesRepository(prefs)
    }
}
