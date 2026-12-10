package com.carcontrol.app.domain.usecase

import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.repository.DeviceRepository
import javax.inject.Inject

class GetDevicesUseCase @Inject constructor(
    private val deviceRepository: DeviceRepository
) {
    operator fun invoke(): List<CarDevice> = deviceRepository.getDevices()
}
