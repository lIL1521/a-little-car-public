package com.carcontrol.app.willdo.data.remote

import com.carcontrol.app.willdo.data.model.DeviceResponse
import com.carcontrol.app.willdo.data.model.DeviceStatusResponse
import com.carcontrol.app.willdo.data.model.LoginRequest
import com.carcontrol.app.willdo.data.model.LoginResponse
import com.carcontrol.app.willdo.data.model.MqttCredentialResponse
import retrofit2.Response
import retrofit2.http.Body
import retrofit2.http.DELETE
import retrofit2.http.GET
import retrofit2.http.POST
import retrofit2.http.Path

interface ApiService {

    @POST("api/login")
    suspend fun login(@Body request: LoginRequest): Response<LoginResponse>

    @POST("api/mqtt/credential")
    suspend fun getMqttCredential(): Response<MqttCredentialResponse>

    @DELETE("api/mqtt/credential")
    suspend fun deleteMqttCredential(): Response<Unit>

    /** 获取已配对设备列表（Bearer JWT） */
    @GET("api/devices")
    suspend fun getDevices(): Response<List<DeviceResponse>>

    /** 查询指定 BLE MAC 设备的 MQTT 在线状态（Bearer JWT） */
    @GET("api/devices/{bleMac}/status")
    suspend fun getDeviceStatus(@Path("bleMac") bleMac: String): Response<DeviceStatusResponse>

    /** 解除设备配对（Bearer JWT） */
    @DELETE("api/devices/{bleMac}")
    suspend fun unpairDevice(@Path("bleMac") bleMac: String): Response<Unit>
}