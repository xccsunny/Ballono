---
title: "Ballono 14B | 开发交接与部署指南"
lang: zh-CN
---

**Ballono: A Floating Companion Mediating Children Personal and Shared Play in Outdoor Spaces**

**交付基线：Step 14B（Arduino）+ Gateway V8（Python）｜Windows 10/11｜2026-12-29**

本指南面向第一次接手 Ballono 的开发者。不需要阅读原开发者的聊天记录，不需要购买或配置阿里云。按顺序完成测试，先复现已有功能，再开展后续开发。

> **重要：** 原始 14B + V8 已在原开发者实物上成功运行。本交接版保留交互、音频、图像与网络协议，仅清除个人网络默认值、使用新的设备配置存储命名空间，增加独立 Windows 辅助脚本。此次已完成 Python 语法及本地模拟测试；新电脑、API 权限和固件烧录仍需实测。仅用于成人台架测试和不含个人信息的物体图像，不能直接用于儿童研究采集。

# 1. 系统是什么？

```text
 D7 按住说话 / D8 摄像头拨动开关
                    │
           XIAO ESP32-S3 Sense
       内置麦克风 + 摄像头 + 扬声器
                    │
         私有 Wi-Fi 局域网（HTTP）
                    │
             Windows 电脑
       Python: ballono_gateway_v8.py
                    │
            Internet（HTTPS）
                    │
             DeepSeek API
        ASR → Chat / Vision → TTS
```

- **Ballono** 负责采音、拍摄 JPEG、开关控制、播放；**电脑** 运行 Python Gateway，持有 API Key，将请求送往 DeepSeek，再把 PCM 音频返回 Ballono。电脑需要联网、保持开机且运行 Gateway。
- ESP32 的 USB 主要用于烧录、供电和串口调试；交互数据通过 Wi-Fi 传输。烧录后可以使用合适的 USB 电源，不必一直用 USB 连接电脑，但电脑仍需留在同一私有局域网且运行 Gateway。
- D7：按住录音，松开上传，最长约 10 秒。小于约 0.3 秒的录音不上传。
- D8：OFF 为纯语音；ON 时约每 3 秒上传一张 JPEG 描述场景，在语音问答中加入当前图像。语音优先，后台图像采集暂停；切到 OFF 停止新上传，已发出的请求无法撤回。
- **摄像头后台观察目前仅在串口显示 AI 描述，不会主动说话。** 开放式游戏自主发言/裁判尚未跑通。没有连续视频流，也不是实时游戏动作追踪系统。

# 2. 文件与硬件准备

解压整个 ZIP 到电脑，如 `C:\Ballono_14B\`（建议短路径，不要只打开压缩包内部文件）。保持目录结构。

| 文件 | 用途 |
|---|---|
| START_HERE.html | 双击用浏览器阅读本指南，不需联网 |
| DEPLOYMENT_GUIDE.md | 同一指南的 Markdown，便于 AI 阅读 |
| Ballono_14B_Dual_Switch_Voice_Vision/ 同名 .ino | ESP32 固件，保留整个同名文件夹 |
| ballono_gateway_v8.py | Python Gateway 主程序 |
| Start_Ballono_Gateway.bat | 双击启动 Gateway |
| Generate_Device_Token.bat | 生成随机设备认证 Token |
| Test_Ballono_Gateway.bat | 测试 Gateway、鉴权；可选真实 Chat/TTS |
| tools/ballono_api_diagnostic.py | DeepSeek 直接 API 诊断 |
| tools/self_test_gateway.py | 后续修改代码时使用的离线模拟测试 |
| AI_HANDOVER.md | 给 AI 的完整技术背景和开发边界 |
| TEST_CHECKLIST.md | 交接验收和测试记录 |

硬件清单：

| 部件 | 数量 | 说明 |
|---|---:|---|
| Seeed Studio XIAO ESP32-S3 Sense | 1 | 必须是带 Sense 摄像头与麦克风的版本；连接 Wi-Fi 天线 |
| MAX98357A I2S 数字功放 | 1 | 原紫色模块或兼容板 |
| 8 Ω / 2 W / 28 mm 扬声器 | 1 | 单只，不并联多只 |
| 四脚轻触按钮（常开） | 1 | D7 语音按钮 |
| 三脚拨动开关（保持状态） | 1 | D8 视觉开关 |
| 面包板、杜邦线、USB-C 数据线 | 若干 | 数据线而非纯充电线 |
| Windows 电脑 + 私有 2.4 GHz Wi-Fi | 1 套 | 电脑与 ESP32 互通，电脑能够联网 |

如果收到已经接线成功的实物，先保留原接线，不要无故拆卸。拍照记录接线与功放型号。供电以实物说明为准，本指南不包含电池充电或飞行安全设计。

# 3. 硬件接线

**拔掉 USB 和其他电源后再接线、焊接或插拔。** 按板上丝印；不要凭颜色猜测。下表 D0/D1 等是 XIAO 板载丝印，括号内是实际 GPIO。

## 3.1 扬声器与 I2S 功放

| XIAO ESP32-S3 Sense | MAX98357A | 作用 |
|---|---|---|
| D0（GPIO1） | BCLK | I2S 位时钟 |
| D1（GPIO2） | LRC / LRCLK | I2S 声道时钟 |
| D3（GPIO4） | DIN | I2S 音频数据 |
| GND | GND | 共地 |
| 5V / VBUS（仅 USB 供电条件下） | VIN | 推荐台架供电；核对功放板允许电压及 USB 供电能力 |
| 不接控制 GPIO | GAIN / SD | 固件不控制这两脚；保留已验证模块配置，确认默认增益和使能 |

MAX98357A 芯片供电范围 2.5–5.5 V。初始台架使用稳定 USB 5 V 供电，功放 VIN 接适合的 5 V 电源，不接任意 GPIO；若换供电方式，先核实容量并确保逻辑共地。不要同时向 XIAO 5V/VBUS 反向注入外部电源和连接 USB。若播放重启、电压下降或异常发热，降低音量并断电检查供电；不要不断加大音量。若模块 SD 默认未使能，先查看该模块原理图／说明书，不猜测引脚电平。

```text
MAX98357A             8Ω / 2W 扬声器
  OUT+ ──────────────── +
  OUT− ──────────────── −
```

**扬声器负端不是电源 GND。** 两端分别接 SPK+/OUT+、SPK−/OUT−，均不能接地，也不可并联多个功放输出。原紫色功放板顶部带“+”“−”的两个焊孔为输出，可焊绿色两脚螺丝接线端子或直接焊线。初次测试从低音量开始，避免靠近耳朵。

## 3.2 D7 语音按钮（常开，按住有效）

```text
XIAO D7 / GPIO44 ───── 常开轻触按钮 ───── GND
```

四脚轻触按钮通常有两组内部常通的脚。用万用表通断档确定一对“未按断开、按下导通”的脚，再接 D7 和 GND。固件已有内部上拉 INPUT_PULLUP，松手 HIGH，按下 LOW。不要接 5V；跨面包板中央沟槽放置可减少接错。

## 3.3 D8 摄像头拨动开关（保持状态）

```text
XIAO D8 / GPIO7 ─── COM（公共端）
                     ├── 一个切换端 ─── GND
                     └── 另一个切换端 ─ 不接
```

三脚开关的中脚通常是公共端，须万用表验证。D8 与 GND 导通为摄像头 ON，断开为 OFF；无需接 3.3 V。D8 在 Sense 上也用于 microSD 时钟，本项目不要插入或使用 microSD。

Sense 内置 PDM 麦克风 GPIO42（CLK）/GPIO41（DATA），摄像头使用扩展板内部引脚，不用重新接线。确保摄像头排线、扩展板和 Wi-Fi 天线正确固定。

# 4. Windows 安装环境（首次）

## 4.1 Python

1. 从 [Python 官方下载](https://www.python.org/downloads/windows/) 安装 Python 3.12 或兼容的较新 Python 3（原系统曾使用 3.14）。
2. 如果安装界面有 Add Python to PATH，勾选它；也可使用 Python Launcher。
3. 打开新的 PowerShell 输入：

```powershell
py -3 --version
```

若不能识别 py，试 `python --version`。应出现 Python 3 版本。不需要 pip 安装 OpenAI、requests、Flask 或任何第三方包，V8 使用标准库。

## 4.2 Arduino IDE

1. 从 [Arduino 官方下载](https://www.arduino.cc/en/software/) 安装 Arduino IDE 2.x（原电脑使用 2.3.4）。
2. File（文件）→ Preferences（首选项）→ Additional Boards Manager URLs，添加 Espressif 官方稳定版地址：

```text
https://espressif.github.io/arduino-esp32/package_esp32_index.json
```

上海如遇 GitHub 下载不稳定，可改用 Espressif 官方中国镜像：

```text
https://git.espressif.com.cn/espressif/arduino-esp32/raw/branch/gh-pages/package_esp32_index_cn.json
```

3. Tools → Board → Boards Manager，搜索 **esp32 by Espressif Systems**，安装 **3.x** 稳定版（原源码依赖 3.x 的 ESP_I2S API）。原电脑精确小版本未记录；如果能获取，优先匹配并记录版本。不要误装 2.x 或频繁升级。
4. 用 USB-C 数据线连接 Sense，选择 **XIAO_ESP32S3 / XIAO ESP32S3 (Sense)**，不同核心版本名称可能略有区别。
5. Tools → **PSRAM → OPI PSRAM**（必须启动），如有 USB CDC On Boot 选项设为 Enabled，以使用 USB 串口。其余先保留板卡默认设置。
6. 选择实际 COM 端口（新电脑不一定是 COM11）。设备管理器可帮助识别。

下载/上传失败先查 Seeed 官方入门和 Espressif 安装文档（文末），不要在排查上传问题时改业务代码。

# 5. 网络与凭证（首次）

## 5.1 私有 Wi-Fi

最好用个人或实验室专用的 2.4 GHz 私有 Wi-Fi 路由器，设密码、有互联网连接，允许局域网设备互通。电脑与 ESP32 同连这个网络。校园网、公共 Wi-Fi 可能有客户端隔离，即使 SSID 一样也不一定互通；若不通优先换专用路由器，不关闭防火墙。手机热点不保证客户端之间相互访问，当前基线优先选已确认互通的路由器。

在电脑 PowerShell 执行：

```powershell
ipconfig
```

找活跃 Wi-Fi 网卡的 IPv4 Address，例如假设电脑 IP 为 192.168.1.100。**不要填写默认网关（路由器 IP）、ESP32 的 IP、127.0.0.1、公网 IP 或 0.0.0.0。**

Gateway URL 示例（换为自己电脑实际 IP）：

```text
http://192.168.1.100:8000
```

电脑 IP 随 Wi-Fi 变化时，通过串口 w 修改 ESP32 配置，不需要改代码或重刷。

## 5.2 三项信息不要混淆

| 名称 | 用途 | 输入位置 |
|---|---|---|
| DeepSeek API Key | Python 请求 AI 服务 | 只在 Gateway 启动时输入 |
| Device Token | ESP32 与 Gateway 的共享认证密钥 | Gateway 启动和 ESP32 首次配置输入相同 Token |
| Wi-Fi Password | 加入本地 Wi-Fi | ESP32 首次配置 |

每位开发者应使用本人有权限的 [DeepSeek 开放平台](https://platform.deepseek.com/) 账号自行创建并保管 API Key。根据[DeepSeek 开放平台服务协议（中文版第 2.4 条）](https://cdn.deepseek.com/policies/zh-CN/deepseek-open-platform-terms-of-service.html)，不得共享或公开自己的 API Key，即使是专门为项目创建的 Key。请勿索取、转发他人的 Key、登录密码或验证码。如果需要报销费用，可约定测试额度、由团队承担开发者本人账号的实际开支；若团队有机构账号及受授权的成员独立凭证管理功能，按平台规则使用，必要时联系官方支持确认。新 Key 能否使用 deepseek-flash、图像、ASR、TTS 都要实际确认；文本模型成功不代表全部可用。完整 Key 泄露时立即撤销、更换。

**不要将真 Key 或 Token 写入源码或 ZIP，也不要将它们发送给 AI、截屏、提交 Git 或共享文档。** Gateway 不回显 Key/Token。V8 保留原版行为：Key 不保存于磁盘，每次重新启动 Gateway 需输入；ESP32 的 Wi-Fi 密码和 Token 则持久保存在 NVS 中。

## 5.3 创建 Device Token

双击 Generate_Device_Token.bat，得到 48 位随机十六进制字符串，私下保存在自己的密码管理器。后续两处使用同一串值。

或 PowerShell 运行：

```powershell
py -3 -c "import secrets; print(secrets.token_hex(24))"
```

不要每次启动都生成新 Token，除非同时更新 ESP32。这个值不是 DeepSeek API Key。

# 6. 启动 V8 Gateway（每次使用）

双击 Start_Ballono_Gateway.bat。若需要手动启动，PowerShell（以实际路径为准）：

```powershell
cd C:\Ballono_14B
py -3 -u ballono_gateway_v8.py
```

没有 py 则用 `python -u ballono_gateway_v8.py`。

每出现一个提示，输入一项后回车：

| 顺序 | 终端提示 | 输入 |
|---|---|---|
| 1 | Enter DeepSeek API key: | 自己账号创建的 API Key（不回显） |
| 2 | Enter this computer WiFi IPv4 address (required): | ipconfig 获取的电脑 Wi-Fi IPv4 |
| 3 | Enter Ballono device token: | 5.3 生成的 Token（不回显） |

隐藏输入时没有文字甚至没有星号是正常现象。不要将密码放命令行参数中。

预期结果（示例 IP）：

```text
===== BALLONO AI GATEWAY V8 =====
Server running at http://192.168.1.100:8000
AI model: deepseek-flash
TTS voice: stella
Chat: ENABLED
Speech recognition: ENABLED
Voice dialogue: ENABLED
Speech synthesis: ENABLED
Image understanding: ENABLED (/vision)
Streaming PCM: ENABLED (...)
Device authentication: ENABLED
Waiting for requests...
```

保持终端窗口打开，结束时 Ctrl+C。不要做端口转发、绑定通配地址或对公网开放 8000。

## 6.1 Windows 防火墙（只在必要时）

如 Windows 首次弹出 Python 网络访问提示，只允许可信 **专用网络 Private**，不选择公用网络。

局域网其他设备访问失败时，先确认网络确实是个人/实验室专用；在 Windows 设置 → 网络和 Internet → Wi-Fi → 当前网络属性设为专用，**不要将公共网络设为专用，不要关闭整套防火墙**。

必要且有管理员权限时，用管理员 PowerShell 检查 Get-NetConnectionProfile，再添加仅本地子网放行的规则：

```powershell
New-NetFirewallRule -DisplayName "Ballono Gateway Private LAN" -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8000 -Profile Private -RemoteAddress LocalSubnet
```

研究结束后如不再需要，可以执行：

```powershell
Remove-NetFirewallRule -DisplayName "Ballono Gateway Private LAN"
```

机构管理电脑无权限则找管理员，不绕过管理策略。

## 6.2 先验证电脑（不需要 ESP32）

另开 PowerShell，将示例 IP 换成实际值：

```powershell
curl.exe --noproxy "*" --max-time 8 http://192.168.1.100:8000/
```

应看到包含如下字段的 JSON，实际还有更多字段：

```json
{"status":"online","service":"Ballono AI Gateway","version":"8","model":"deepseek-flash"}
```

这只证明 Gateway 监听成功，**还不能证明 DeepSeek 可正常生成回复或 ESP32 能连接**。

可双击 Test_Ballono_Gateway.bat，输入电脑 IP 和同一 Token，先完成免费检查：LAN GATEWAY: ONLINE (V8) 与 AUTH: OK。可选输入 y 执行真实 Chat/TTS 测试，产生少量 API 费用并重置对话记忆（仅在空闲台架测试时使用），不保存音频。

还可以让同一私有 Wi-Fi 下另一台电脑/手机访问上述 URL，以验证局域网互通。

# 7. 烧录 14B 固件与首次设备设置

## 7.1 烧录

1. D8 拨 OFF，D7 不按住。
2. 在 Arduino IDE 打开 Ballono_14B_Dual_Switch_Voice_Vision 文件夹内同名 .ino，该文件必须放在同名目录中。
3. 检查 XIAO_ESP32S3、COM、OPI PSRAM。
4. 点 ✓ Verify 编译，成功后点 → Upload 上传。
5. 如交接的是原开发者用过的板子，内部可能留有其 Wi-Fi 或 Token。交付前先备份需要的数据、获得所有者确认，然后启用 Tools → Erase All Flash Before Sketch Upload → Enabled（若有）上传本交接版本一次。**擦除会清除旧 flash 内容和 NVS。** 操作成功后恢复 Disabled，不反复清空。若不确定先询问原开发者；新 NVS 命名空间能避免自动加载旧配置，但不等于从物理 flash 擦掉旧凭证。

若上传失败：拔插 USB 数据线、关闭占用 COM 的串口程序、重新选端口。按 Seeed 官方 BOOT 方法：按住 BOOT，再连接 USB 或按 RESET，之后松开 BOOT，选出现的下载端口尝试上传；上传后 RESET 进入正常运行。切勿通电拔插 Sense 扩展板或功放电源。

## 7.2 首次串口设置（关键）

打开 Arduino IDE Serial Monitor（串口监视器）：
- 波特率 **115200**。
- 行结束符 **Newline（换行）**，不要选 No line ending。
- 没看到启动提示就按一次 RESET。

首次配置显示：

```text
===== BALLONO 14B: DUAL SWITCH VOICE + VISION =====
===== ONE-TIME NETWORK SETUP =====
WiFi SSID:
```

每显示一个提示，在串口输入框填写一项，按回车等待下一项。不要四项同时粘贴。

| 次序 | 提示 | 实际内容 |
|---|---|---|
| 1 | WiFi SSID | 自己的专用 Wi-Fi 名，区分大小写 |
| 2 | WiFi password | 该 Wi-Fi 的密码 |
| 3 | Gateway URL | http://实际电脑IPv4:8000，如 http://192.168.1.100:8000 |
| 4 | Ballono device token | 与 Gateway 相同的 Token |

程序不回显 Wi-Fi 密码、Token；串口软件输入框可能短暂显示，勿截屏泄露。SSID 最多 32 字节；Wi-Fi 密码 8–64 字节，建议普通 ASCII。仅在出现 Enter - to keep existing/default value. 时，才输入一个减号保留之前的值。首次没有旧值时输入实际信息，不要按空回车。

预期：

```text
Network configuration saved to local flash.
Connecting to WiFi...
ESP32 IP: 192.168.1.xxx
Background vision worker ready.
Commands:
...
Button mode: VOICE ONLY (camera OFF)
Playback mode: STREAMING
```

Preferences/NVS 持久存储配置，断电重启自动读取。电脑 Gateway 仍需运行。

换 Wi-Fi 或电脑 IP：D8 OFF，等待后台请求结束，在串口发送 w，按提示改设置，没变的字段按提示输入减号即可。无需刷代码。若还在首次配置循环，直接按提示完成，不先发送 w。

# 8. 逐项验收（必须按顺序）

使用成人声音和纯物体（红笔、杯子、纸片），相机勿对准人脸、姓名、屏幕、位置标签或路人。

| 测试 | 操作 | 通过标准 |
|---|---|---|
| 1 | D8 OFF；PC GET / | online, version 8 |
| 2 | ESP32 启动 | 有 ESP32 IP |
| 3 | 发送几次 - 降音量，再发 t | 中文测试语音、HTTP 200、Streaming playback finished |
| 4 | D8 OFF 发 r | 倒计时后说话；固定录音约 5 秒，收到纯语音回答 |
| 5 | D8 OFF 按住 D7 2–3 秒说“你好，你叫什么名字？”松开 | 自动上传、AI 回复，Vision used NO |
| 6 | D8 ON 朝向桌面物体，等 2–3 个周期 | Background frame、HTTP 200、物体描述；不会主动播报 |
| 7 | D8 ON，按住 D7 问“你看到的是什么颜色？”松开 | 语音+当前图像；Vision used by model: YES，结合清晰物体 |
| 8 | D8 OFF | 不再发起新图像上传，随后纯语音显示 Vision used NO；已有请求可能完成 |
| 9 | D8 OFF 说“我喜欢蓝色”，下一轮问“我喜欢什么颜色？” | 能结合刚才对话（近 4 轮） |
| 10 | D8 OFF 发 m | Session reset HTTP status: 200 / memory_turns 0 |
| 11 | 重启 ESP32，Gateway 不停 | 同网络自动连接、配置不再输入、按钮仍可用 |

语音典型串口片段（时间仅示例）：

```text
Audio priority: background vision paused.
RECORDING - release button to send!
Recorded bytes: 73600
Requesting /voice_audio_stream
HTTP status: 200
ASR time (ms): 650
Vision used by model: NO
Chat time (ms): 1000
TTS first-chunk time (ms): 850
PLAYING STREAMING BALLONO AUDIO...
Streaming playback finished!
```

当前有几秒对话延迟是已知现象。记录 ASR、Chat、TTS 与松手到播放时间，不以原实验室时延代表户外实际时延。后台约每 3 秒尝试一张，并非保证 3 秒完成推理。已有后台请求可能需完成后才能丢弃结果。

# 9. 串口命令速查

| 命令 | 功能 |
|---|---|
| t | 播放固定测试问候（TTS） |
| r | 固定 5 秒录音，纯语音回复，与 D8 无关 |
| v | 显示 D8 状态，不代替物理开关 |
| s | 流式/完整缓冲播放切换，默认流式 |
| m | 清空当前对话，开始新会话 |
| w | 修改 Wi-Fi、Gateway URL、Token（先关 D8） |
| + / - | 音量增减（默认 70%）；低音量开始，避免失真 |
| n | 开关安静音频归一化（默认开启） |
| ? | 打印菜单 |

**非技术人员使用：** 启动电脑 Gateway → 给 Ballono 供电 → 按住 D7 说话、松开等待回答 → 视觉需要时开启 D8。串口用于首次配置、诊断和测试。电脑仍然需要运行。

# 10. 常见问题：先定位是哪一层

| 现象 | 排查 |
|---|---|
| Python / py 不是内部命令 | 安装 Python 后打开新 PowerShell；试 python --version |
| WinError 10049 | 绑定了不是本机网卡的旧 IP；重新 ipconfig，输入当前 Wi-Fi IPv4 |
| WinError 10048 | 8000 已占用；Ctrl+C 停自己的旧 Gateway，不要同时运行多个版本 |
| 本机 GET 正常，ESP32 HTTP -1 / connection refused | 电脑与 ESP32 是否互通，Gateway 是否还在运行，电脑 IP 是否改变，Windows Private 本地子网规则 |
| HTTP 401 / Unauthorized | 两处 Token 不一致；D8 OFF，w 重配 |
| HTTP 502 / DeepSeek HTTP error | 本地请求已经到 Gateway，检查上游状态。401/403 可能 Key 或权限，402 可能余额，429 可能频率限制 |
| HTTP -11 / read Timeout | 先 D8 OFF，分别测试 t / r，查 Gateway 的 ASR、Chat、TTS 哪一步未完成 |
| ASR 有文字但 Chat 超时 | 用 tools/ballono_api_diagnostic.py 验证模型实际正文；仅 HTTP 200 响应头不能证明模型完成。先前 14C 曾遇到此问题，原因尚未确认 |
| PSRAM allocation FAILED / not detected | Tools → PSRAM → OPI PSRAM，确认 Sense |
| 找不到 ESP_I2S.h / I2S 编译错误 | Espressif Arduino-ESP32 3.x 核心，不误装第三方 I2S 库 |
| HTTP 200 无声音 | 检查功放 VIN/GND、D0/D1/D3、SD 默认使能、扬声器两端；先发 t，再 s 切换缓冲测试 |
| 声音小、播放重启 | 查供电、扬声器、模块设置，降低音量；不要并联多只扬声器、随意提高供电电压 |
| D7 一直录音 / 不触发 | 断电测常开脚，按住才连通 D7—GND，查面包板条带及 GPIO |
| D8 不工作 | 断电测公共端与开关，ON 导通 D8—GND；不插 SD 卡，查摄像头排线 |
| 画面模糊或倒置 | 调整相机方向、距离与光照；不声称单帧能准确判定快速游戏动作 |
| 重启仍是旧设置 | 新交接版采用新 NVS 命名空间；核对已烧录正确文件；D8 OFF 发 w |

需要独立测试 DeepSeek 时（有少量 API 费用、仅测试文字）：

```powershell
cd C:\Ballono_14B
py -3 -u tools\ballono_api_diagnostic.py
```

该程序询问 API Key（不回显），检查模型列表与 Chat 正文。模型列表正常但 Chat 不完成，应先排查上游响应，不要换扬声器或重做整套代码。仅验证局域网或 Token 时，使用 Test_Ballono_Gateway.bat 即可。

# 11. 安全与研究边界

- 当前 ESP32 到电脑使用明文 HTTP，Device Token 是认证而非加密。只在隔离、可信成人台架网络测试；不开放公网 8000、不做端口转发。
- V8 不主动把媒体写入文件，但控制台会显示语音识别文本、AI 回答、视觉描述，串口也可能显示描述。复制或截图可能形成数据记录。不能据此声称第三方 API 不保留数据。
- 该 Gateway 保障单台设备的单一活动会话，近 4 轮记忆，闲置约 15 分钟后在访问时检查过期。新会话前 D8 OFF 发 m 确认 200，避免多个参与者混用记忆。
- 正式儿童实验前完成机构伦理审批、监护人知情同意及儿童本人意愿确认；明确第三方 AI 处理、保留、删除和权限，关注旁观者数据，确保操作合规。物理 OFF 只停止新上传，无法撤回已发内容。
- 先在桌面静止台架测试，再考虑装入气球；机械、供电、缠绕/螺旋桨及户外运行需独立安全评估，不属于本固件验证范围。
- Ballono 是玩耍同伴，而不是可靠的安全监督员或绝对公正的裁判。不能用视觉模型代替成人监护。

# 12. 下一步独立开发（本次不做）

1. 首先完整复现本地版本，记录版本和 TEST_CHECKLIST.md 的结果。保留 14B/V8 回退副本。
2. 改善自然交流：测各阶段延迟、音量、麦克风距离，再选择局部优化，不同时改协议和模型。
3. 主动游戏伙伴：独立实验分支增加观察事件去重、适当发言、游戏规则协商。让儿童自发创造游戏，不预设固定玩法；证据不足先询问或保持安静，成人测试通过后考虑正式研究。
4. 之后再由上海团队独立配置自己的云/实验网络与 HTTPS。本包不包含个人阿里云账号、地址、凭证或未完成方案。

把本指南、AI_HANDOVER.md、.ino 和 ballono_gateway_v8.py 一起给 AI。每次只改一个模块，要求完整文件、变更说明、自测和回退方案，绝不透露个人凭证。

# 参考文档

- [Seeed Studio XIAO ESP32-S3 Sense 中文入门和引脚](https://wiki.seeedstudio.com/cn/xiao_esp32s3_getting_started/)
- [Seeed Studio 外设引脚复用：麦克风、摄像头、SD](https://wiki.seeedstudio.com/xiao_esp32s3_pin_multiplexing/)
- [Espressif Arduino-ESP32 安装](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)；[中国下载镜像与故障排查](https://docs.espressif.com/projects/arduino-esp32/en/latest/troubleshooting.html)
- [Analog Devices MAX98357A 芯片与数据手册](https://www.analog.com/en/products/MAX98357A.html)，模块板级配置须核对实物。
- [Microsoft Learn New-NetFirewallRule](https://learn.microsoft.com/powershell/module/netsecurity/new-netfirewallrule)
- [DeepSeek 开放平台](https://platform.deepseek.com/)，模型和多模态/ASR/TTS 权限以实际账号验证为准。
