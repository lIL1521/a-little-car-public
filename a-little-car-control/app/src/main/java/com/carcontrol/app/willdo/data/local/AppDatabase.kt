package com.carcontrol.app.willdo.data.local

import androidx.room.Database
import androidx.room.Room
import androidx.room.RoomDatabase
import androidx.sqlite.db.SupportSQLiteDatabase
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

@Database(entities = [ServerConfigEntity::class], version = 2, exportSchema = false)
abstract class AppDatabase : RoomDatabase() {

    abstract fun serverConfigDao(): ServerConfigDao

    companion object {
        private const val DB_NAME = "car_control.db"

        fun create(context: android.content.Context): AppDatabase {
            return Room.databaseBuilder(
                context.applicationContext,
                AppDatabase::class.java,
                DB_NAME
            ).fallbackToDestructiveMigration(false)
            .addCallback(object : Callback() {
                override fun onCreate(db: SupportSQLiteDatabase) {
                    super.onCreate(db)
                    // 插入默认配置
                    CoroutineScope(Dispatchers.IO).launch {
                        context.let {
                            val dao = Room.databaseBuilder(
                                it.applicationContext,
                                AppDatabase::class.java,
                                DB_NAME
                            ).build().serverConfigDao()
                            dao.saveConfig(ServerConfigEntity())
                        }
                    }
                }
            }).build()
        }
    }
}
