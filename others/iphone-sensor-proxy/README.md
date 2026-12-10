# iphone-sensor-proxy

这是一个小车的IMU架构--iphone数据传感器复用，这个项目的灵感源于另外一个开源库[sensorstream_driver](https://github.com/martijnhabers/sensorstream_driver)，为了保证在[ISH](https://github.com/ish-app/ish)上运行，我对这个项目使用AI进行了重写，并且将其变为[Python](https://www.python.org/)语言编写的程序
程序的原理与原始开源程序相似，但是舍弃了通过USB进行数据传输的情况，因为这个程序最终是在ISH上运行，并通过同一台设备的127.0.0.1的方式实现数据转发，并提交到之后进行访问，在此感谢各个开源库
程序运行方式：在安装完毕框架之后，你只需要执行：
```bash
`python main.py --wifi-port 5678 --api-port 8098`
```
之后会在终端显示二维码、ip地址与端口信息，你需要将地址与端口分别放在[SensorStream app](https://apps.apple.com/us/app/sensorstream-powered-by-ros-2/id6764622202)内，或在此APP内完成二维码扫描进行连接，之后打开相应程序并启用追踪即可

注：此程序并非本人开发，如果其对你有用处，期待你可以提交更好的[pull request](https://github.com/martijnhabers/sensorstream_driver/pulls)，或者礼貌的反馈程序的[问题](https://github.com/martijnhabers/sensorstream_driver/issues)，或者给予经济上的支持，期待我们能够让其变得更好

### 以下是英文翻译（The following is the English translation）：

This is an IMU architecture for a small car – reusing iPhone sensor data.  The inspiration for this project comes from another open source library [sensorstream_driver](https://github.com/martijnhabers/sensorstream_driver).

To ensure it runs on [iSH](https://github.com/ish-app/ish), I rewrote this project using AI and turned it into a program written in [Python](https://www.python.org/).  
The principle is similar to the original open source program, but the USB data transmission method has been dropped – because this program is ultimately meant to run on iSH, and it forwards data via the same device's `127.0.0.1` (localhost) for subsequent access. Thanks to all the open source libraries.

## How to run

After installing the required framework, simply execute:

```bash
python main.py --wifi-port 5678 --api-port 8098
```

A QR code, IP address, and port information will be displayed in the terminal.
You need to enter the address and port into the SensorStream app, or scan the QR code inside the app to connect. After that, launch the corresponding program and enable tracking.

## Notes:
1. This program is not originally developed by me.
2. If it is useful to you, you are welcome to submit a better [pull request](https://github.com/martijnhabers/sensorstream_driver/pulls) to the original project, or politely report [issues](https://github.com/martijnhabers/sensorstream_driver/issues). You may also consider providing financial support. Let’s hope we can make it better together.
