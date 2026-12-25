# TermTank · 赛博鱼缸

[English](README.md) · 简体中文

在 ESP32-S3 触摸屏上养一缸字符鱼。点一下水面，鱼群会游过来抢食。双击敲敲玻璃，它们又会四散游开。鱼缸可以一直离线运行，忘记喂食也不会死鱼。

[下载固件](https://github.com/eMUQI/TermTank/releases/latest) · [安装与升级](docs/installation.md) · [本地模拟器](sim/README.md) · [使用指南](docs/user-guide.md)

<p align="center">
  <img src="docs/images/termtank.webp" width="680" alt="四款微雪开发板上的 TermTank 动画，方屏鱼群抢食、圆屏显示时钟，小方屏和宽屏展示不同造景">
</p>

## 养一缸自己的鱼

- **认识鱼缸里的居民。** 小银鱼结伴巡游，螃蟹等着鱼粮沉底。横向划过水草就能修剪它们，收集气泡点数，解锁新居民。除了 9 种常驻生物，还有 3 个隐藏彩蛋。
- **把鱼缸当桌面时钟。** 选一套喜欢的配色，打开时钟，手动调时或联网校时。入夜后鱼群会慢下来，AMOLED 屏还可以自动调暗。
- **试试棱镜模式。** 搭配分光棱镜，让鱼群看起来悬浮在桌面上。[查看昼夜实拍](#让鱼群悬浮在桌面上)
- **用手机看鱼。** 可选的局域网控制台支持实时预览、投喂、解锁和投放生物。[手机配网与网页控制台](docs/user-guide.md#手机配网)

## 让鱼群悬浮在桌面上

把分光棱镜放在屏幕上，鱼群的倒影就会出现在棱镜里。白天，透过鱼群还能看到后面的桌面。关灯后，发光的鱼群和水草仿佛浮在半空中。

| 白天 · 透明鱼缸 | 夜晚 · 悬浮时钟 |
|:---:|:---:|
| <img src="docs/images/prism-day.webp" width="330" alt="白天从侧面拍摄的分光棱镜，小银鱼在水草上方游动，透过棱镜可以看到桌面"> | <img src="docs/images/prism-night.webp" width="330" alt="夜间从正面拍摄的分光棱镜，鱼群在发光的时钟下游动"> |

按棱镜的摆放方向[设置镜像](docs/user-guide.md#分光棱镜)，关闭菜单后长按投喂键 1 秒进入棱镜模式。再次长按 1 秒即可退出。

- **纯黑背景。** 状态栏自动隐藏，鱼群和水草更醒目。
- **轻敲投喂。** 棱镜模式下屏幕触控暂停，按一下投喂键即可投喂。配备 QMI8658 的设备还支持轻敲机身顶部投喂。
- **悬浮时钟。** 进入棱镜模式前打开时钟并校时，就能像右图一样边看鱼边看时间。

## 快速开始

### 有开发板

在[最新发布页](https://github.com/eMUQI/TermTank/releases/latest)下载并解压 `termtank_v<版本号>_release.zip`，根据开发板型号选择文件名中带有对应固件标识的镜像。

| 微雪开发板 | 屏幕 | Flash | 固件标识 | 投喂键 |
| --- | --- | ---: | --- | --- |
| [ESP32-S3-Touch-AMOLED-2.16](https://www.waveshare.com/esp32-s3-touch-amoled-2.16.htm) | 480 × 480 方屏 | 16 MiB | `amoled_2.16` | `KEY3` |
| [ESP32-S3-Touch-AMOLED-1.75C](https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm) | 466 × 466 圆屏 | 32 MiB | `amoled_1.75c` | `BOOT` |
| [ESP32-S3-Touch-LCD-1.54](https://www.waveshare.net/shop/ESP32-S3-Touch-LCD-1.54.htm) | 240 × 240 方屏 | 16 MiB | `lcd_1.54` | `BOOT` |
| [ESP32-S3-Touch-LCD-3.49 V2](https://www.waveshare.com/esp32-s3-touch-lcd-3.49.htm) | 640 × 172 宽屏 | 16 MiB | `lcd_3.49` | `BOOT` |

1.54 英寸请选[触控版](boards/waveshare/lcd_1.54/README.md)。3.49 英寸仅支持 PCB 丝印为 `Rev1.1` 的 V2 版，使用 USB 供电。各板型的支持等级与使用限制见[板型支持表](docs/boards.md)。

[首次安装](docs/installation.md#首次安装或清空重装)时，使用对应板型的 `*_merged.bin`。整包写入会清空鱼缸存档和已保存的 Wi-Fi 配置。启动后，从屏幕底部上滑打开菜单，试试在「造景」里切换主题。

### 保留存档升级

要保留已有的鱼群和设置，请按[升级指南](docs/installation.md#保留存档升级)核对设备分区表，再写入升级文件。请勿使用 `*_merged.bin` 或整片擦除。

### 没有开发板

在电脑上也可以体验鱼缸。准备好 Python 3.10+ 和支持 C++20 的 g++ 或 clang++，在仓库根目录运行以下命令。Linux 和 macOS 使用 `python3`。

```sh
python sim/run.py --port 18766
```

打开[本地模拟器](http://127.0.0.1:18766/)，用鼠标投喂、修剪水草，也可以切换板型或快进时间。[安装依赖与模拟器操作](sim/README.md)

## 从源码构建

激活 ESP-IDF 6.1 环境后，在仓库根目录运行打包脚本。将 `all` 换成表中的固件标识即可只构建一款开发板。

```sh
python scripts/build_merged_bins.py --board all
```

脚本会校验镜像、分区布局和 ELF 中的 eFuse 写入符号。全板发布包输出到 `build/termtank_v<版本号>_release.zip`。

[参与贡献](CONTRIBUTING.md) · [移植到新开发板](docs/porting.md) · [运行测试](tests/README.md) · [更新记录](CHANGELOG.md)

## 许可证

TermTank 自有代码采用 [Apache License 2.0](LICENSE)。第三方代码、字体和产品图片保留各自的许可与权利声明。

- 板级适配基于 Waveshare 和 Espressif 的实现，见 [BSP 许可证](src/bsp/LICENSE)。Espressif mDNS 组件采用 Apache-2.0。
- 内置点阵字库子集采用 SIL OFL 1.1，详见[字体来源与许可](src/render/FONT.md)。发布包的 `third_party_notices/` 目录收录第三方许可证和版权声明。
- 展示图中的外壳照片来自 Waveshare，图片版权归原权利人所有。
