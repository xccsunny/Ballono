# 🎈 Ballono: A Floating Companion

**A Floating Companion Mediating Children's Personal and Shared Play in Outdoor Spaces**

Ballono 是一个面向儿童户外自由游戏的浮游陪伴机器人研究项目，探索具身 AI 如何参与儿童的个人游戏与多人游戏，并促进儿童之间的互动、协作和创造力。

Ballono 不预先规定游戏内容，而是尝试理解、参与并支持孩子们自发创造的游戏。

## Current Version

**Step 14B + Gateway V8**

原始版本已完成实物测试。本仓库为移除个人网络凭据后的开发交接版本，需要在新设备上重新验收。

## 功能开发进度

### 已跑通

- [x] ESP32 Wi-Fi 通信
- [x] AI 语音识别
- [x] AI 自然语言对话
- [x] 扬声器语音回复
- [x] 流式音频播放
- [x] 独立语音交互按钮
- [x] 独立摄像头拨动开关
- [x] 摄像头周期性图像采集
- [x] AI 场景理解
- [x] 结合语音与图像的多模态对话
- [x] 短期对话记忆

### 后续开发

- [ ] 根据视觉观察主动发起交流
- [ ] 理解儿童自发创造的游戏
- [ ] 参与游戏及协商游戏规则
- [ ] 在适当情况下担任游戏裁判
- [ ] 多人游戏中的自然交互
- [ ] 降低 AI 对话延迟
- [ ] 改善音量与户外拾音
- [ ] 手机热点与无电脑部署
- [ ] 户外用户实验准备

## System Architecture

```mermaid
flowchart TD
    A[Children] <-->|Speech and Play| B[Ballono]
    B --> C[XIAO ESP32-S3 Sense]
    D[Voice Button D7] --> C
    E[Camera Switch D8] --> C
    C <-->|Wi-Fi| F[Python Gateway V8]
    F <-->|HTTPS API| G[DeepSeek]
    C --> H[MAX98357A Amplifier]
    H --> I[Speaker]
```

当前版本需要一台电脑运行 Python Gateway。
手机热点与云服务器方案属于后续开发任务。

## Hardware

| Component | Specification |
|---|---|
| Microcontroller | Seeed Studio XIAO ESP32-S3 Sense |
| Camera | XIAO Sense Camera |
| Microphone | Built-in PDM Microphone |
| Audio Amplifier | MAX98357A I2S |
| Speaker | 8Ω / 2W / 28mm |
| Voice Button | D7 / GPIO44 |
| Camera Switch | D8 / GPIO7 |

## Getting Started

首次接手项目的开发者，请先阅读：

1. [完整部署教程](DEPLOYMENT_GUIDE.md)
2. [功能验收清单](TEST_CHECKLIST.md)
3. [AI 开发交接说明](AI_HANDOVER.md)

也可以下载整个仓库，解压后双击 `START_HERE.html`，通过浏览器阅读图文部署教程。

### 启动 Gateway

Windows 用户双击：

`Start_Ballono_Gateway.bat`

也可以通过 PowerShell 启动：

```powershell
python -u ballono_gateway_v8.py
```

按照部署教程配置自己的 API Key、Wi-Fi IP 和 Device Token。

## Repository Structure

```text
Ballono/
├── Ballono_14B_Dual_Switch_Voice_Vision/
│   └── Ballono_14B_Dual_Switch_Voice_Vision.ino
├── tools/
├── ballono_gateway_v8.py
├── Start_Ballono_Gateway.bat
├── Generate_Device_Token.bat
├── Test_Ballono_Gateway.bat
├── START_HERE.html
├── DEPLOYMENT_GUIDE.md
├── AI_HANDOVER.md
├── TEST_CHECKLIST.md
└── README.md
```

## Development Guidelines

- 保留 main 分支作为稳定开发基线。
- 新功能应在独立开发分支中实现和测试。
- 每次修改记录具体功能、测试结果和已知问题。
- 使用 AI 辅助开发前，先提供 AI_HANDOVER.md 作为项目背景。
- 不上传 API Key、Wi-Fi 密码或其他真实认证凭据。
- 未完成研究伦理、安全及数据处理审核前，仅进行成人台架测试。
- 不在 GitHub 中存储儿童实验的原始音视频或个人信息。

## Research Vision

Rather than designing games for children, Ballono explores how a floating robotic companion can become part of the games children create themselves.

The research focuses on child-led play, embodied AI, spontaneous interaction, shared experiences, and human-robot interaction in outdoor environments.

## License and Access

Private research repository.
Currently intended for authorized project collaborators only.
