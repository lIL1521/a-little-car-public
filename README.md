# a-little-car

> 本项目是一个基于ESP32+STM32双MCU架构的智能遥控小车，支持蓝牙/WiFi两种控制方式，具备IMU姿态控制、远程服务器数据监控等功能。

这是一个非常小的小车项目，它在我与AI(s)的辅助过程中获得，在考量的时候，我做了太多的尝试，遇到了太多的问题，关于遇到小问题的说明，详见[wiki](https://github.com/lIL1521/a-little-car/wiki)  
本项目通过ESP32设备与STM32设备共同打造，ESP32设备型号为[ESP32-WROOM-32](https://e.tb.cn/h.i8RAjvsbYGe6TF0?tk=rxfE5YM5LtE),STM32型号为[STM32F407VET6](https://e.tb.cn/h.iiXjEsrbTRZY4gy),这是我当前确定的上下游的部分 

## 关于本项目的未来发展状况

项目当前情况下，处于半放弃状态，主要原因首先是投资成本较高，由于机械件的设计，连带AI辅助开发，在AI费用已经超过100RMB的情况下，且机械件达到600RMB的情况下，持续了数月之久，最终因为此项目涉及内容过多，bug过多，范围过广而选择暂时性停更

目前本项目仅仅只是暂时的放弃，也许未来还会继续维护，但是不确定，虽然现在还是没有完成大学学业，被牵制的因素还是有点多了，配上大环境失业以及自己根本无法量化自己的能力，已经有点分身乏术了

本项目没有保留之前的提交记录，毕竟，在项目早期，我将我的一些隐私信息用明文纳入了原始仓库，故完成了另加一个仓库，并调整后进行了公开，关于本项目，你可以借助AI，结合我留下的项目分析文档，继续发展吧，准确来说，这个估计就是一个完全的`AI slop`了，其实也不感到意外吧，毕竟，也可以去掉AI,变成真正的**slop**

也许最初我就不应该去冲这么大的项目，就应该保留一些小项而深刻钻研，既节约成本，又避免了现在的这个情况，但是也确实就是这么的朴实无华，但是既然走到这里了，这个项目除非AI参考，否则也无人问津，所以README也可以多说一些的呢：

这个项目呢，我最初给其起名为"*小破烂*"，因为其一开始，就包含了我个人的探索的情况，他陪我度过了很久，让我重新了解了一个工程的初始与诞生，AI加速了这一个过程，但是是不完全加速，机械结构目前还是我一点点配合的，虽然最后的底盘打出来了，安装好了，结果却发现，还有几个螺丝孔没有同步，好在也只是直径不同步，我可以更换一部分螺丝螺母也可以正常安装，但是呢，紧接而来的，不是更好的情况，我又发现了一个新的问题，这是公差，一是3D打印，是增量的那种，我因此捶坏了若干件，也没有备用，毕竟，这么高的成本，对于一个尚未完成学业的大学生来说，可能确实让人难以接受，同时，我又发现了若干机械层面的问题，最后基本判断机械部分宣布失败

紧接着，是代码的问题，这个小esp32已经被我弄坏两次了，一次是电流测量时，我给其短路报废了一次，改成扩展板供电时，又因为spi插线错误了，我将stm32的时钟送到了esp32的spi的输出，两者完成了激烈的“对撞”，之后“成功”的弄坏一个上拉电阻，因此被迫更换接口

关于stm32,最难的是SD卡的接入与usb的接入，其次是RTOS的移植，现在也可跑，但是注定心有余而力不足，这是常态，也是必定的事实，除非将AI的金额翻3-5倍，否则几乎没有可能去将其完全解决，而这样，其实又是金钱的游戏了，接下来，无论是比拼，也注定无法完成的，这是注定的现实，但是这并不是这个项目暂时停下来去等待的最终原因

安卓这方面，bug最多，也最迷茫，这个在此就不必描述了，在bug说明文档内我会进行说明；服务器这方面，还算不错，虽然不知道到底借鉴了多少项目，也会对此进行补充

现在其实已经可以选择结束了，它伴随着我，给我鼓励，让我不至于迷茫；虽然最终没有发挥应有的作用，虽然最后的苟延残喘的样子很难看，但是，这怎么又不是这个项目的最终结论呢，至少在现在，它是最终的，虽然有很多孔还没有解决，虽然仍然在缝缝补补，但是这也不就是屎山的来源吗

###### 当前发展的大概范围为（esp32）：
- [x] 完成esp32的基础部分，打通蓝牙，wifi与显示屏显示
- [x] 通过蓝牙控制esp32的串口高低位，并开关某些功能（通过数据包）
- [x] 与stm32通过usart端口结合，并发送心跳包
- [x] 提供下行指令，将esp32与stm32结合，发送相应数据包
- [x] 与iphone的传感器建立局域网网络连接
- [x] 建立上行指令，与服务端连接，发送定期心跳包
- [x] 通过服务器发送数据包，通过esp32，到stm32的数据包逻辑
- [x] 通过esp32下发控制指令，并进行调整
- [ ] 将来自stm32的传感器数据发送至服务器
- [ ] 引入调试模式，通过控制端来控制日志流量

###### 关于stm32的发展范围：
- [x] 打通现有的硬件逻辑，即两个led灯光，一个usb串口
- [x] 打通MicroSD数据传输与保存串口
- [x] 与esp32结合，并发送心跳包
- [x] 通过esp32下行的指令数据控制某些功能
- [x] 接收esp32下发的电机控制信号
- [ ] 完成传感器整合，并上传至esp32
- [ ] 与IMU传感器、电流传感器、轮速光传感器等一系列传感器进行结合控制电机
- [ ] 引入调试模式，通过控制端来控制日志通过串口输出显示

###### 关于服务器的发展范围
- [x] 设定基础框架，并等待控制端结合
- [x] 打通api数据上传，建立基础的服务器临时数据存储方案
- [x] 打通控制系统，做网络mqtt(s)控制（http(s)用来验证）
- [ ] 利用现有的网络防火墙工具，处理api调用，处理基础的安全部分，包括nginx反向代理，[SafeLine](https://github.com/chaitin/SafeLine)反向安全代理，[frp](https://github.com/fatedier/frp)数据反向代理（待验证）

###### 关于机械结构的处理范围
- [x] 完成基础的结构数据测量，构建基础结构
- [x] 完成底盘设计，确定整体大小，选定合适电机
- [x] 完成传动装置设计，用最小的机械繁琐程度完成更多的功能
- [x] 完成转向系统初步设计
- [ ] 提交并定版第一版最终设计
- [ ] 完成制作主要工作件，购买标准必须件
- [ ] 完成总体组合，并完成测试
- [ ] 完成上层车身设计（待验证）
- [ ] 添加机械部分防水功能，再次检查公差验证

###### 关于控制端（安卓）需要处理的范围：
- [x] 完成基础框架构建，确立整体构建工具与模式
- [x] 完成基本的gui界面设计
- [x] 引入ble配对，与wifi网络控制，及认证控制信息
- [ ] 添加测试模式，与日志信息导出

###### ~~关于传感器数据大屏的处理方案(暂时停止更新)~~

- [ ] ~~完成基础框架搭建，在同一台机器下完成服务器与前端数据传递~~
- [ ] ~~设计主界面，含登录等部分~~
- [ ] ~~完成真正的后端数据对接与数据显示~~
- [ ] ~~完成数据格式化，网页传感器信息传递与时差/传感数据图绘制~~

###### 关乎其他辅助项目的的处理范围：
- [x] 完成iphone传感器读取与导出
- [x] 完成iphone传感器复用与调整

###### 探索性功能（全局待验证）：
- [ ] 添加摄像头，并添加视频压缩与色度块标记
- [ ] 结合oss存储流式存储视频
- [ ] 将色度块标记的数据下载到stm32，将压缩后的视频上传到服务器端
- [ ] 引入语音控制系统，根据触发词汇来判断小车运动
- [ ] 添加自然语音识别系统，调用vulkan或通过高通NPU跑小模型，进行指令变化

###### 下一版本的预计工作：
- [ ] 修复安卓端的若干bug,通过深度代码调整
- [ ] 加入输入端词汇过滤，专门过滤一些可能导致程序崩溃的文字，同时添加多语言框架
- [ ] 完善安卓端的语音控制、紧急停止与通道切换功能功能
- [ ] 恢复安卓的界面自动旋转（也许要很久）


##### 以下为英文翻译：（The following is a translation from English）:

# a-little-car

> This project is a smart remote-controlled car based on an ESP32 + STM32 dual-MCU architecture. It supports Bluetooth/WiFi control, IMU attitude control, remote server data monitoring, and other functions.

This is a very small car project. It was obtained with the assistance of AI(s). During consideration, I made too many attempts and encountered too many problems. For notes on the small issues encountered, see the project documentation.  
This project is built jointly with an ESP32 device and an STM32 device. The ESP32 model is ESP32-WROOM-32, and the STM32 model is STM32F407VET6. These are the upstream/downstream parts I have currently settled on.

## About the Future Development Status of This Project

At present, the project is in a semi-abandoned state. The main reason is first the high investment cost. Due to the design of mechanical parts, together with AI-assisted development, the AI cost has exceeded 100 RMB, and the mechanical parts have reached 600 RMB. This lasted for several months. Ultimately, because the project involved too much content, had too many bugs, and covered too broad a scope, I chose to temporarily stop updating it.

At present, this project is only temporarily abandoned. It may be maintained again in the future, but that is uncertain. Although I still have not completed my university studies, there are still quite a few factors holding me back. Combined with the unemployment environment and the fact that I simply cannot quantify my own abilities, I am already somewhat unable to handle everything at once.

This project did not keep the previous commit history. After all, in the early stage of the project, I included some of my private information in plaintext in the original repository, so I created another repository, adjusted it, and made it public. Regarding this project, you can use AI together with the project analysis documents I left behind to continue developing it. To be precise, this is probably completely `AI slop`. Actually, I am not surprised. After all, the AI could also be removed, turning it into truly **slop**.

Perhaps I should not have rushed such a large project in the first place. I should have kept some smaller items and studied them deeply, which would have saved costs and avoided the current situation. But it really is just that plain and simple. However, since it has come this far, unless AI references it, no one will pay attention to this project, so the README can also say a bit more:

This project—I initially named it "*A Little Junk*", because from the very beginning it contained my personal exploration. It accompanied me for a long time and let me understand anew the beginning and birth of an engineering project. AI accelerated this process, but not completely. The mechanical structure is still something I matched bit by bit. Although the chassis was finally printed and installed, it turned out that there were still several screw holes that were not synchronized. Fortunately, only the diameters were not synchronized, so I could replace some screws and nuts and still install it normally. But what came next was not a better situation. I discovered a new problem: tolerance. First, 3D printing is incremental, and because of this I hammered several parts damaged, with no spares. After all, with such high costs, for a university student who has not yet completed his studies, it may indeed be hard to accept. At the same time, I also discovered several mechanical-level problems, and finally basically judged that the mechanical part had failed.

Next was the code problem. This small ESP32 was damaged by me twice. Once, during current measurement, I short-circuited it and scrapped it. When I changed to extension board power supply, because the SPI wiring was wrong, I sent the STM32 clock to the ESP32 SPI output. The two completed a fierce "collision", and afterward "successfully" damaged a pull-up resistor, so I was forced to change the interface.

For the STM32, the hardest parts were SD card integration and USB integration, followed by RTOS porting. It can run now, but it is doomed to be willing but unable. This is the norm and an inevitable fact. Unless the AI amount is multiplied by 3–5 times, there is almost no possibility of completely solving it. And that is again a money game. Next, no matter what is compared, it is doomed to be impossible to complete. This is the destined reality, but this is not the final reason why this project is temporarily stopping to wait.

On the Android side, there are the most bugs and the most confusion. I will not describe it here; I will explain it in the bug documentation. On the server side, it is still not bad. Although I do not know exactly how many projects were borrowed from, I will supplement this.

Now, in fact, I can already choose to end it. It accompanied me, gave me encouragement, and kept me from being confused. Although in the end it did not play its proper role, although its final struggling-on-its-last-legs appearance is ugly, why is this not the final conclusion of this project? At least for now, it is final. Although there are still many holes unresolved, although it is still being patched up, is this not also the source of the pile of crap?

###### Current approximate development scope (ESP32):
- [x] Complete the basic ESP32 part, getting Bluetooth, WiFi, and display output working
- [x] Control the ESP32 serial high/low bits via Bluetooth, and switch certain functions on/off (via data packets)
- [x] Combine with STM32 through the USART port and send heartbeat packets
- [x] Provide downlink commands, combine ESP32 with STM32, and send corresponding data packets
- [x] Establish a LAN network connection with iPhone sensors
- [x] Establish uplink commands, connect to the server, and send periodic heartbeat packets
- [x] Send data packets through the server, through ESP32, to STM32 data packet logic
- [x] Issue control commands through ESP32 and make adjustments
- [ ] Send sensor data from STM32 to the server
- [ ] Introduce debug mode, controlling log traffic through the control end

###### Regarding the STM32 development scope:
- [x] Get the existing hardware logic working, i.e., two LED lights and one USB serial port
- [x] Get MicroSD data transmission and serial port saving working
- [x] Combine with ESP32 and send heartbeat packets
- [x] Control certain functions through downlink command data from ESP32
- [x] Receive motor control signals issued by ESP32
- [ ] Complete sensor integration and upload to ESP32
- [ ] Combine with IMU sensor, current sensor, wheel-speed optical sensor, and a series of sensors to control the motor
- [ ] Introduce debug mode, controlling log output through the serial port from the control end

###### Regarding the server development scope:
- [x] Set up the basic framework and wait for combination with the control end
- [x] Get API data upload working and establish a basic temporary server data storage solution
- [x] Get the control system working and do network MQTT(S) control (HTTP(S) used for verification)
- [ ] Use existing network firewall tools to handle API calls and handle the basic security part, including nginx reverse proxy, [SafeLine](https://github.com/chaitin/SafeLine) reverse security proxy, and [frp](https://github.com/fatedier/frp) data reverse proxy (to be verified)

###### Regarding the mechanical structure processing scope:
- [x] Complete basic structural data measurement and build the basic structure
- [x] Complete the chassis design, determine the overall size, and select suitable motors
- [x] Complete the transmission device design, using the least mechanical complexity to complete more functions
- [x] Complete the preliminary design of the steering system
- [ ] Submit and finalize the first final version of the design
- [ ] Complete the production of main workpieces and purchase standard required parts
- [ ] Complete overall assembly and complete testing
- [ ] Complete the upper body design (to be verified)
- [ ] Add waterproofing to the mechanical part and check tolerance verification again

###### Regarding the scope to be handled on the control end (Android):
- [x] Complete basic framework construction and establish the overall build tools and mode
- [x] Complete the basic GUI interface design
- [x] Introduce BLE pairing, WiFi network control, and authentication control information
- [ ] Add test mode and log information export

###### ~~Regarding the sensor data dashboard processing plan (temporarily stopped updating)~~

- [ ] ~~Complete basic framework construction and complete server and frontend data transfer on the same machine~~
- [ ] ~~Design the main interface, including login and other parts~~
- [ ] ~~Complete real backend data docking and data display~~
- [ ] ~~Complete data formatting, webpage sensor information transfer, and time-difference/sensor data chart drawing~~

###### Regarding the processing scope of other auxiliary projects:
- [x] Complete iPhone sensor reading and export
- [x] Complete iPhone sensor reuse and adjustment

###### Exploratory features (globally pending verification):
- [ ] Add a camera and add video compression and chroma block marking
- [ ] Combine with OSS storage for streaming video storage
- [ ] Download chroma-block-marked data to STM32 and upload compressed video to the server side
- [ ] Introduce voice control system and determine car movement based on trigger words
- [ ] Add a natural speech recognition system, call Vulkan, or run small models through the Qualcomm NPU for instruction changes

###### Expected work for the next version:
- [ ] Fix several bugs on the Android side through in-depth code adjustments
- [ ] Add input-side word filtering, specifically filtering some text that may cause the program to crash, and add a multilingual framework
- [ ] Improve the Android side's voice control, emergency stop, and channel switching functions
- [ ] Restore Android UI auto-rotation (may take a long time)