package com.carcontrol.app.willdo.di

import android.content.Context
import com.carcontrol.app.willdo.data.local.AppDatabase
import com.carcontrol.app.willdo.data.local.ServerConfigDao
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.components.SingletonComponent
import javax.inject.Singleton

@Module
@InstallIn(SingletonComponent::class)
object DatabaseModule {

    @Provides
    @Singleton
    fun provideAppDatabase(@ApplicationContext context: Context): AppDatabase {
        return AppDatabase.create(context)
    }

    @Provides
    @Singleton
    fun provideServerConfigDao(db: AppDatabase): ServerConfigDao {
        return db.serverConfigDao()
    }
}
