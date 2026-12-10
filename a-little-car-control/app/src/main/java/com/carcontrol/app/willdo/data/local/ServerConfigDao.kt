package com.carcontrol.app.willdo.data.local

import androidx.room.Dao
import androidx.room.Insert
import androidx.room.OnConflictStrategy
import androidx.room.Query

@Dao
interface ServerConfigDao {

    @Query("SELECT * FROM server_config WHERE id = 1")
    suspend fun getConfig(): ServerConfigEntity?

    @Insert(onConflict = OnConflictStrategy.REPLACE)
    suspend fun saveConfig(config: ServerConfigEntity)

    @Query("DELETE FROM server_config")
    suspend fun deleteAll()
}
