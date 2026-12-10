package com.carcontrol.app.domain.usecase

import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.domain.DualChannelController
import javax.inject.Inject

class ControlUseCase @Inject constructor(
    private val controller: DualChannelController
) {
    fun sendControl(speedX: Float, speedY: Float, steering: Float) {
        controller.sendControl(speedX, speedY, steering)
    }

    fun sendStop(): Boolean {
        return controller.sendStop()
    }

    fun switchToBle() {
        controller.switchToChannel(ChannelState.BleOnly)
    }
}
