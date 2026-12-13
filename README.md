# 记忆鼓点 DrumChain

M5Stack StickS3 上的聚会节奏接龙游戏：设备用喇叭打出一段鼓点，玩家摇腕复述，再自由加拍传给下家；复述错、超时或一拍不加者淘汰，最后存活者获胜。无需电脑、无需网络，烧录后拔线靠内置电池即可玩。

## 玩法流程

1. 标题页按 **A** 进入人数设置：**A** 加人、**B** 减人（2–8 人），长按 **A** 确认开局
2. 开局固定 3 拍随机节奏（短隔 400ms / 长隔 800ms 两档）
3. 3-2-1 倒数后当前玩家回合：
   - **听题**：喇叭播放完整序列，屏幕圆点同步点亮
   - **复述**：摇腕打鼓复述全部节拍，间隔容差 ±35%（上限 200ms）
   - **加拍**：复述通过后摇腕追加 1–3 拍（首拍自由节奏，之后按两档间隔判定）；停手 3 秒自动结束录入
4. 3-2-1 倒数后自动传给下家，序列越来越长
5. 复述错 / 超时 / 加拍阶段一拍不加 → 淘汰（序列回滚到本回合前）；只剩一人时显示获胜页

## 操作

| 输入 | 作用 |
| --- | --- |
| 摇腕（加速度偏离 1g 超过 1.2g） | 打鼓 / 加拍 |
| A 键 | 标题开始 / 人数 +1 / 获胜页重开 |
| B 键 | 人数 -1 |
| 长按 A（0.6s） | 人数确认开局 |
| 长按 B（0.8s） | 返回标题 |
| 电源键单击 / 双击 / 长按至绿灯 | 开机复位 / 关机 / 下载模式（仅烧录用） |

## 硬件与依赖

- M5Stack StickS3（ESP32-S3-PICO-1-N8R8，ST7789P3 135×240，BMI270 IMU，ES8311 + 1W 喇叭）
- arduino-cli + esp32 core（3.3.x）+ M5Unified / M5GFX

## 编译与烧录

```bash
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=default_8MB" DrumChain
# 长按电源键至绿灯闪烁进入下载模式后：
arduino-cli compile --upload -p COM5 --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=default_8MB" DrumChain
# 烧录完成后单击电源键运行
```

## 视觉与素材生成

标题页为概念图逐像素烘焙：`tools/genart.js` 将 `vibe_images/drumchain-title-concept_*.png` 盒式降采样到 240×135，抠出吉祥物精灵，替换占位 logo 区与水印，输出 `DrumChain/art.h`（PROGMEM RGB565 数组）。注意 M5GFX `pushImage` 按屏幕字节序直拷 uint16 源，数组需高低字节交换（swap565）。

```bash
cd tools && npm install && node genart.js
```

`vibe_images/` 中另两张为落选方向（霓虹 / 祭典）的概念稿，仅作设计记录。

## 目录结构

```
DrumChain/   游戏固件（DrumChain.ino + 烘焙素材 art.h）
tools/       素材生成脚本（genart.js，依赖 pngjs）
vibe_images/ 概念图原稿
```

## 平衡性参数

`DrumChain.ino` 顶部可调：`GAP_SHORT/GAP_LONG`（两档间隔）、`SHAKE_G`（摇腕阈值）、`APPEND_IDLE_MS`（加拍静默自动传）、`MAX_APPEND`（每回合加拍上限）、`FIRST_HIT_MS/HIT_GAP_MS`（复述超时）等。