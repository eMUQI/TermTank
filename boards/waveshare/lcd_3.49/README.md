# ESP32-S3-Touch-LCD-3.49 V2

固件标识 `lcd_3.49`，板上丝印为 `Rev1.1`。AXS15231B 面板原生为 172×640，TermTank 按 640×172 横屏呈现。使用 16 MiB Flash、8 MiB PSRAM 和 PWM 背光，BOOT 用于投喂。

复位与背光经 TCA9554，显示及触控参数按微雪 V2 ESP-IDF 例程。 [微雪 V2 配置源码](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-3.49-V2/blob/main/ESP-IDF/10_LVGL_V9_Test/main/user_config.h) · [微雪 V2 IMU 示例](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-3.49-V2/blob/main/ESP-IDF/03_I2C_QMI8658/main/user_config.h)

TermTank 的支持范围为 V2 USB 供电。
