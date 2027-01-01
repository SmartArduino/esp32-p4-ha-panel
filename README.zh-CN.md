中文 | [English](README.md)

# Home Panel

**一块 ESP32-P4 开发板做成的 Home Assistant 中控屏,自带摄像头。** 在 5 寸触摸屏上点一下开关灯,一眼看到传感器数值,还能在 Home Assistant 面板里看这块板子的摄像头画面。

<p align="center"><img src="docs/ui-preview.png" width="640" alt="Home Panel:一页灯和开关的卡片,一页传感器卡片"></p>
<p align="center"><sub>按界面布局用样例数据渲染的示意图。实拍照片后续补上。</sub></p>

> **状态:** 已用 ESP-IDF v5.5.3 编译通过。第一版的上板测试还没有做完,可能有问题,欢迎[反馈](../../issues)。

**开发板资料站:** [接线和开发环境教程](https://p4a.doit.am/docs/) · [引脚和原理图](https://p4a.doit.am/hardware/) · [项目介绍](https://p4a.doit.am/apps/ha/)

## 功能

| | |
| --- | --- |
| **触摸中控** | 灯、开关、风扇、辅助开关显示为卡片,点一下切换。卡片跟随真实状态,别处开关了灯也会同步。 |
| **传感器** | 温度、湿度、功率、电量、门窗、人体移动,实时更新。 |
| **摄像头** | 板载 1080P 摄像头以 MJPEG 推流(960×540),Home Assistant 可以直接显示和录像。编码用 P4 的硬件 JPEG 编码器,只在有人观看时工作。 |
| **不用配置实体** | 填上 Home Assistant 地址和令牌即可,它会自己找出灯、开关和常见传感器。也可以指定只显示哪些实体。 |
| **中文名称** | 常用汉字的实体名可以正常显示。 |

它通过官方 WebSocket 接口在局域网内连接 Home Assistant。不经过云,不需要安装加载项或自定义集成。

## 硬件

只要一块板子,不用接线:

- **ESPP4-A 开发板**(ESP32-P4 DevKit v1.1),套件自带 4.96 寸 MIPI-DSI 触摸屏和 GC4023 摄像头。
- 一根 USB-C 线或 5 V 电源。

购买:[淘宝](https://item.taobao.com/item.htm?id=1095988190697)(国内)· [Doiting 商城](https://www.doiting.com/product/esp32-p4-development-board-with-espp4-a-module-dual-core-risc-v-dual-band-wi-fi-6-bluetooth-5-4-mipi/)(海外)。

模组内置 2.4 GHz 和 5 GHz Wi-Fi。把中控屏接到 5 GHz 网络,视频流就不会去挤 Zigbee 和蓝牙设备共用的 2.4 GHz 频段。

## 安装

需要 ESP-IDF v5.5 及以上(本仓库用 v5.5.3 编译)。

**1. 创建访问令牌。** 在 Home Assistant 里点左下角的用户头像,进入**安全**,创建一个**长期访问令牌**并复制。

**2. 配置并烧录。**

```sh
git clone --recursive https://github.com/SmartArduino/esp32-p4-ha-panel
cd esp32-p4-ha-panel
idf.py menuconfig        # 进入 "Home Panel"
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

在 **Home Panel** 菜单里填写:

| 设置项 | 示例 |
| --- | --- |
| Wi-Fi 名称和密码 | 你的网络,2.4 GHz 或 5 GHz 都可以 |
| Home Assistant 地址 | `http://192.168.1.20:8123`(请填 IP 地址,不支持 `.local` 名称) |
| 长期访问令牌 | 第 1 步得到的令牌 |
| 要显示的实体(可选) | `light.living_room,switch.fan,sensor.bedroom_temperature` |

这些设置保存在 `sdkconfig` 里,git 会忽略它,令牌不会被提交。

芯片版本为 v3.x 的 ESP32-P4 烧录需要 esptool 4.12.0 及以上(在 ESP-IDF 环境里执行 `pip install -U esptool`)。

**3. 把摄像头加到 Home Assistant。** 中控屏的 **Camera** 页会显示地址。在 Home Assistant 里进入**设置 → 设备与服务 → 添加集成 → MJPEG IP Camera**,填写:

| 字段 | 值 |
| --- | --- |
| MJPEG URL | `http://<中控屏地址>:81/stream` |
| 静态图像 URL | `http://<中控屏地址>/snapshot.jpg` |

也可以直接用浏览器打开 `http://<中控屏地址>` 观看。

## 需要知道的

- 实时视频同一时间只能有一个观看者。截图不受限制。
- 视频流没有密码。请把中控屏放在可信的网络里,不要把它的端口映射到公网。
- 访问令牌拥有 Home Assistant 的全部控制权。能读出板子 Flash 的人就能读到令牌。
- 不指定实体时,最多显示 12 个可控设备和 12 个传感器。指定后按你的顺序最多显示 24 个。
- 窗帘、车库门这类 cover 只有在你指定时才显示,避免误触自动选出的卡片把门打开。

## 同一块板子还能跑 PXA,可以玩游戏

<p align="center"><img src="https://raw.githubusercontent.com/SmartArduino/pxa-workspace/master/docs/images/pxa-store-install-espp4-a.gif" width="220" alt="ESPP4-A 运行 PXA:打开商城并安装应用"></p>

Home Panel 是单一用途的固件。同一块 ESPP4-A 开发板还能运行 [PXA](https://pxa.doit.am),一个带桌面和应用商城的开源应用系统。刷上 PXA,桌上的中控屏就变成一台小游戏机和应用设备:游戏和应用从商城通过 Wi-Fi 安装,换应用不用重新烧录。

- 网页烧录 PXA:[pxa.doit.am/flash](https://pxa.doit.am/flash)
- 逛商城:[app.doit.am](https://app.doit.am)
- 源码:[pxa-system](https://github.com/SmartArduino/pxa-system) · [pxa-apps](https://github.com/SmartArduino/pxa-apps) · [pxa-workspace](https://github.com/SmartArduino/pxa-workspace)

目前这是两套独立的固件:板子要么运行 Home Panel,要么运行 PXA,通过烧录切换。在 PXA 里做一个 Home Assistant 应用,让两者并存,已列在下面的计划里。

## 工作原理

| 文件 | 作用 |
| --- | --- |
| [`main/ha.c`](main/ha.c) | WebSocket 客户端:认证,一次性读取全部状态,之后跟随 `state_changed` 事件,并发送 `homeassistant.toggle`。 |
| [`main/ui.c`](main/ui.c) | LVGL 9 的卡片和标签页。 |
| [`main/camera.c`](main/camera.c) | V4L2 采集,像素加速器缩小一半,硬件 JPEG 编码,两个小 HTTP 服务。 |
| [`main/net.c`](main/net.c) | 自动重连的 Wi-Fi。 |

Wi-Fi 使用标准的 `esp_wifi` 接口。板级定义和无线组件来自 [ESPP4-A 仓库](https://github.com/SmartArduino/ESPP4-A),以子模块形式放在 `third_party/` 下。

## 计划

- 在触摸屏上配置 Wi-Fi 和令牌,不用 `menuconfig`。
- 亮度滑块、空调和媒体播放器卡片。
- 在中控屏上预览摄像头画面,以及 H.264 / RTSP 推流。
- 利用模组的 BLE 给 Home Assistant 做蓝牙代理。
- PXA 里的 Home Assistant 应用。

欢迎提 PR。

## 相关项目

- [esp32-p4-airscope](https://github.com/SmartArduino/esp32-p4-airscope):同一块板子上的双频 Wi-Fi 和 BLE 扫描仪。
- [esp32-p4-mijia-panel](https://github.com/SmartArduino/esp32-p4-mijia-panel):同一块板子上的米家中控屏(非官方),米家 App 扫码登录。
- [esp32-p4-music-player](https://github.com/SmartArduino/esp32-p4-music-player):同一块板子上的触摸屏音乐播放器,播放 TF 卡里的 MP3 和 WAV,带封面和滚动歌词。
- [xiaozhi-esp32-p4-a](https://github.com/SmartArduino/xiaozhi-esp32-p4-a):同一块板子上的小智 AI 语音助手移植。
- [esp32-p4-wifi-csi](https://github.com/SmartArduino/esp32-p4-wifi-csi):用 5 GHz Wi-Fi CSI 做无摄像头的人体活动识别,ESP32-P4 本地推理(基于乐鑫 Function EV Board)。
- [esp32-p4-live-voice](https://github.com/SmartArduino/esp32-p4-live-voice):用 OpenAI Live API 实时语音和画面对话,Wi-Fi 和 API Key 在网页上用蓝牙配置(非官方,还没有上板测试)。
- [esp32-p4-cast](https://github.com/SmartArduino/esp32-p4-cast):无线投屏接收器,支持安卓手机镜像、浏览器共享电脑屏幕、照片,以及隔空播放和 DLNA 音乐(已编译通过,还没有上板测试)。
- [esp32-p4-matter-panel](https://github.com/SmartArduino/esp32-p4-matter-panel):Matter 中控屏,用板上的摄像头扫码添加设备,在局域网内控制灯、窗帘、空调、门锁和传感器(已编译通过,还没有上板测试)。
- [tessera-deck](https://github.com/SmartArduino/tessera-deck/tree/espp4-a):电脑的触摸快捷键面板,用 USB 连接(移植自 MIT 开源项目,已编译通过,还没有上板测试)。
- [awesome-esp32-p4](https://github.com/SmartArduino/awesome-esp32-p4):130 多个 ESP32-P4 开源项目。

## 许可

Apache-2.0,见 [LICENSE](LICENSE)。ESPP4-A 子模块里的无线组件是预编译库,使用它自己的许可,见该仓库的 NOTICE。

Home Assistant 是其所有者的商标。本项目与 Home Assistant 项目没有隶属或背书关系。
