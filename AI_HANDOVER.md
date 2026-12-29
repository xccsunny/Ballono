# Ballono 14B | 给 AI 与后续开发者的项目上下文

## 项目与目标

Ballono: A Floating Companion Mediating Children Personal and Shared Play in Outdoor Spaces。面向户外儿童个人和多人开放式玩耍，目标是 HCI/HRI 研究（例如 DIS），不是预设规则的游戏应用。儿童自己发明活动、邀请 Ballono、协商规则；自由探索、参与和人与人互动是重点。机器人性格友好、好奇、简短中文发言。游戏中“裁判”是可由儿童协商的参与角色，不是一定要判定获胜者/固定玩法，也不是监护员。

## 已验证及边界（2026-12-29）

原开发者实物已跑通 Step 14B + Gateway V8：物理语音按钮、纯语音问答、扬声器、PCM 流式播放、摄像头开关、周期 JPEG 观察、语音+当前图像对话与近 4 轮记忆。当前后台图像的 AI 描述只输出到串口，不会自动说话；主动游戏/事件裁判尚未跑通。以前的 14C/open-play 尝试发生 Chat TimeoutError，语音识别和合成曾正常、文本对话生成成为瓶颈；直接诊断曾收到 HTTP 200 响应头但正文等待。原因未充分定位，已回退到能运行的 14B/V8。因此不要把 14C 或 V9 当成已验证版本，不直接合并自动发言逻辑，也不把所有问题都归因于硬件/网络。

交接版 14B/V8 只调整网络默认值、提示、新 NVS 命名空间；未改变交互、I2S、相机或协议逻辑。辅助脚本和指南为新增。新机器与实际固件须验收。云端部分不在本次交付范围；电脑作为本地 Gateway 必须运行。

## 实物与配置

- XIAO ESP32-S3 Sense，Arduino-ESP32 3.x，OPI PSRAM，串口 115200、Newline。内置 PDM mic CLK GPIO42 / DATA GPIO41。
- MAX98357A：D0/GPIO1 BCLK，D1/GPIO2 LRC，D3/GPIO4 DIN；单只 8Ω 2W 扬声器；VIN/GND 按模块及实物台架供电。差分 SPK+/SPK− 均不得接 GND。
- D7/GPIO44 常开按住说话按钮到 GND，内部上拉；D8/GPIO7 保持状态视觉开关到 GND，LOW 为 ON，勿使用 SD 卡。
- Wi-Fi、Gateway URL、Device Token 存于 Preferences/NVS 命名空间 ballono-14b，config 键（四行记录），w 修改，无需编辑代码。换命名空间并不是从 flash 物理清除旧密钥；物理交付前如有个人凭证应经确认后全擦除再烧录。
- Python 标准库 HTTP server，绑定实际私有 Wi-Fi IPv4、8000 端口，使用 getpass 输入 API Key 和 Token；固件不持有 API Key。每位开发者按 DeepSeek 开放平台协议使用和保管独立授权的 API Key，不共享或公开个人 Key；禁止将真实凭证提交给 AI、代码仓库或日志。明文 HTTP 仅成人可信隔离台架网络使用，不公网部署。
- Gateway V8 仅单设备/单会话，近 4 轮；闲置约 15 分钟在后续访问时检查过期。显式 POST /session/reset 或串口 m。旧图像不存入会话历史，但 Gateway 控制台及 Arduino 串口可能显示识别文本/视觉描述。

## API 与协议兼容性

| POST 路径（均要求 X-Ballono-Token） | 格式 |
|---|---|
| /chat | JSON {"message":"..."}，回复 reply/memory_turns |
| /asr | 16 kHz 单声道 PCM16 LE，返回 text/duration_ms/asr_time_ms |
| /voice | 同录音，返回 ASR+Chat JSON |
| /voice_audio | 同录音，返回 24kHz 单声道 PCM16，有 Content-Length |
| /tts | JSON {"text":"..."}，返回完整 PCM |
| /vision | image/jpeg，单帧 JPEG，返回 description/vision_time_ms |
| /voice_vision_audio | application/octet-stream，BLN1 envelope，返回完整 PCM |
| /tts_stream | TTS 流式 |
| /voice_audio_stream | 语音对话流式 |
| /voice_vision_audio_stream | 语音+图像流式 |
| /session/reset | JSON {}，清空历史 |

GET / 不要求 Token，只返回状态（version "8"）。设备 Token 认证是 HTTP header，不是加密。

BLN1 请求格式：12 byte header = 4 ASCII bytes "BLN1" + uint32 LE PCM byte length + uint32 LE JPEG length，随后原始 PCM + JPEG。PCM 最大 320000 bytes (~10s)，JPEG 最大 512 KiB。每张图像 VGA 640×480，JPEG quality=12。

BLPCM1 流式返回：HTTP 200，X-Audio-Framing: BLPCM1，关闭连接分隔响应；内部一帧 = uint32 LE 长度（偶数、最大 8192）+ PCM payload。长度 0 正常结束；0xffffffff 表示失败/截断。不是 HTTP chunked framing；不能把帧长度当作 PCM。完整缓冲模式的音频不能混入帧头。

关键响应头：X-Audio-Sample-Rate: 24000、X-Audio-Bits: 16、X-Audio-Channels: 1、X-ASR-Time-Ms、X-Chat-Time-Ms、X-TTS-Time-Ms（buffered）、X-TTS-First-Chunk-Ms（stream）、X-Vision-Used: 0/1、X-Conversation-Turns。

Gateway urllib.request 调用已经在原账号上运行的 https://api.deepseek.com/chat/completions、/v1/tools/asr、/v1/tools/tts，model deepseek-flash、thinking disabled、voice stella；功能和权限取决于实际账号，先验收，不擅自切换提供商。单次上游请求 timeout=60s；固件语音 HTTP read timeout 65000ms、后台视觉 timeout=20000ms。视觉约 3 秒尝试一次；最多一个排队/在途图像任务。语音开始时暂停新的图像采集，开关 OFF 作废新/未发送图像和旧结果，但不能撤回已开始的请求。播放环形缓存约 64 KiB PSRAM，初始 300ms；保留缓冲模式 s 为流式问题回退。

## 后续开发要求

1. 先读 DEPLOYMENT_GUIDE.md 和源码，按 TEST_CHECKLIST.md 逐项复现。保留原始工作基线，新功能在分支或副本中开发。没有实测的数据、硬件能力及模型表现不当作已验证。
2. 先收集去标识化 V8/ESP32 错误码和分阶段时延，识别局域网/ASR/Chat/TTS/播放。禁止要求用户把私密 Key、Token、Wi-Fi 密码或儿童图像上传给 AI。
3. 每次只改一个模块，提供完整文件、具体变更说明、回退方法、模拟与实物验证。保留 D7/D8 行为、语音优先、V8 API 契约与声音格式。
4. 优先研究儿童自主的开放式游戏规则协商、观察事件稳定性、发言节制、不确定时询问或保持安静。不是连续视频追踪，不应过度自信裁定输赢，也不进行身份/年龄/情绪等个人推断。不代替成人安全监护。
5. OFF 停止新图像采集/上传；明确停止交互与会话 reset。未经伦理/安全审核、监护人同意、儿童本人意愿确认和第三方数据处理核查，仅成年人及非个人物体台架测试。
6. 目标是户外自然使用，但先保证本地原型；云/手机自治是独立未来任务，不是已完成能力。本包不复用原开发者个人账号、公网 IP、密钥或云方案。

请先指导我完成本地复现，提供短命令和预期输出，等待我反馈再继续。不要要求我从零写代码，也不要在尚未诊断之前做大范围重构。
