# Ballono 14B 交接验收表

仅限成人台架测试、不含个人信息的物体；不记录真实密钥、Wi-Fi 密码、儿童数据或其他个人信息。按照 DEPLOYMENT_GUIDE.md 执行。未完成的项目写“未测”或“失败”，不要猜测。

- 日期／测试者：
- Windows 版本：
- Python 版本：
- Arduino IDE 版本：
- Arduino-ESP32 core 版本：
- XIAO 板型、PSRAM 选项：
- 私有网络类型（不写密码）：
- 固件与 Gateway 版本：
- 模型及语音接口：

| 项目 | PASS/FAIL/未测 | 脱敏备注 |
|---|---|---|
| 接线、供电、安全检查 | | |
| Gateway GET / version 8 | | |
| 正确 Token 可认证、缺 Token 拒绝 | | |
| ESP32 首次配置，断电可读配置 | | |
| t 流式 TTS 正常出声 | | |
| r 固定录音纯语音回复 | | |
| D7 按住录音、松开上传 | | |
| D8 ON 周期性视觉描述（非个人物体） | | |
| D8 ON 语音+图像，Vision used YES | | |
| D8 OFF 不再开始新上传（在途请求可能完成） | | |
| s 缓冲模式回退并恢复流式 | | |
| m 会话清空 | | |
| 断电及同 Wi-Fi 连接恢复 | | |
| 欠佳信号下失败可恢复（成人台架） | | |

## 时延记录（成人测试，至少 5 次纯语音、5 次视觉语音）

所有单位 ms。松开按钮到第一声优先用独立观测计时：串口 Request to playback start 仅测 HTTP 请求启动到播放开始，不一定包括松手后的本地摄像头初始化时间。

| 模式 | ASR | Chat | TTS first chunk | Request to playback start | 松手到第一声 | 是否失败 |
|---|---:|---:|---:|---:|---:|---|
| Voice 1 | | | | | | |
| Voice 2 | | | | | | |
| Voice 3 | | | | | | |
| Voice 4 | | | | | | |
| Voice 5 | | | | | | |
| Voice+vision 1 | | | | | | |
| Voice+vision 2 | | | | | | |
| Voice+vision 3 | | | | | | |
| Voice+vision 4 | | | | | | |
| Voice+vision 5 | | | | | | |

**交接通过标准：** 在自己的电脑与网络复现主要功能，知道如何停止 Gateway、关闭相机、清会话及重配 IP。失败要记录第一个失败层、脱敏错误码和环境；未经伦理、安全、第三方数据处理流程审查，不开始正式儿童研究。
