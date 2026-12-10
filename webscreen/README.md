## 子项目延缓更新提示
请注意，由于单人实在无法照顾，且这个内容并非主要内容（仅展示状态作用），同时移植的过程中存在大量bug,耗费大量token，从而延缓更新乃至于停止这个子项目的更新\
这个项目之前是为了显示车辆的自身状态，并在真实地图上显示小车的位置，两个开发板各自的状态信息，以及传感器遗留的信息，同时负责路径规划并回传到服务器，并完成指令的二次接受与中断判断

## 未来发展计划
关于原始数据的解析，将于stm32下完成sd卡的存储，并通过本地的python（通过qt）来完成gui的绘制与解析\
关于未来的路径规划，打算融合到安卓本身的控制软件内，并完成分包结合，路径规划子页通过 WebView 承载网页 UI，WebView 仅负责展示与参数交互，不直接向执行器下发控制指令。所有来自 WebView、主界面、远程服务器和手动遥控的指令，统一由 Android 原生层命令网关接收，经模式状态机、优先级仲裁、租约/超时和互斥处理后，再二次转发给**上层服务器**

## Subproject Update Delay Notice
Please note that because a single person really cannot take care of it, and this content is not the main content (it only serves to display status), and because there are many bugs during porting, consuming a large number of tokens, updates to this subproject are being delayed or even stopped.\
This project was previously intended to display the vehicle’s own status, show the car’s position on a real map, the respective status information of the two development boards, and residual sensor information. It was also responsible for path planning and sending it back to the server, and for secondary command reception and interruption judgment.

## Future Development Plan
For raw data parsing, SD card storage will be completed on the STM32, and local Python (via Qt) will be used for GUI rendering and parsing.\
As for future path planning, it is planned to integrate it into Android’s own control software and complete modular/subpackage integration. The path-planning subpage will use a WebView to host the web UI. The WebView will only be responsible for display and parameter interaction, and will not directly send control commands to the actuator. All commands from the WebView, main UI, remote server, and manual remote control will be uniformly received by the Android native-layer command gateway. After processing through the mode state machine, priority arbitration, lease/timeout, and mutual exclusion handling, they will then be secondarily forwarded to the **upper-layer server**.