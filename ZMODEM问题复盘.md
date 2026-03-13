# ZMODEM 问题复盘

## 1. 复盘范围

这份文档只复盘当前工程里 **ZMODEM 下载链路** 的问题，基于：

- 当前仓库中的 Bootloader 代码
- 当前 `boot_zmodem.c` 的实际实现
- 当前工程已有的调试输出设计

本文不复盘 XMODEM/YMODEM，也不讨论 APP 工程本身，因为当前目录里没有独立 APP 工程源码。

## 2. 问题现象

昨天排查的 ZMODEM 问题，核心现象不是“文件主体收不到”，而是：

- 文件数据主体可以正常接收
- W25Q64 或 APP A 的写入主体阶段基本正常
- 传输结束后，**会话收尾不稳定**
- 某些上位机工具不会严格按标准流程在 `ZEOF` 后立刻发 `ZFIN`
- 有的上位机会重复发 `ZEOF`
- 结果就是 Bootloader 端看起来像“卡在收尾阶段”

用户侧常见表现通常是：

- 文件已经发送完
- Bootloader 没有立即结束会话
- 没有及时回到菜单
- 没有按预期复位
- 或者表现为不断有握手/收尾帧往返

## 3. 当时的判断

当时需要先区分两个阶段：

### 3.1 文件正文阶段

正文阶段主要涉及：

- `ZRQINIT / ZRINIT`
- `ZFILE`
- `ZDATA`
- 数据子包 CRC
- 页缓存写入

从当前代码结构看，这一段主要由这些函数负责：

- `BootZModem_Start()`
- `BootZModem_ProcessBytes()`
- `ZmService()`
- `ZmHandleHeader()`
- `ZmHandleData()`
- `ZmWriterAppend()`
- `ZmWriterFlush()`

### 3.2 会话收尾阶段

真正的问题集中在：

- `ZEOF`
- `ZFIN`
- 最终的 `"OO"` 结束序列

也就是当前代码中的：

- `ZmHandleHeader()` 里 `ZM_ZEOF` 分支
- `ZmHandleHeader()` 里 `ZM_ZFIN` 分支
- `ZmHandleOO()`
- `ZmFinish()`

## 4. 问题根因

根因可以概括为一句话：

> **不同 ZMODEM 发送端在收尾阶段行为不完全一致，而 Bootloader 不能只假设对端一定严格按“ZEOF -> ZFIN -> OO”这条理想路径执行。**

更具体地说：

### 4.1 理想流程

标准理想流程通常是：

1. 发送端完成正文发送
2. 发送 `ZEOF`
3. 接收端确认文件结束
4. 发送端再发 `ZFIN`
5. 接收端回复 `ZFIN`
6. 发送端补 `"OO"`
7. 会话结束

### 4.2 实际上位机行为并不统一

当前代码里的注释已经明确写了一个真实兼容性事实：

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L694) 附近：

- `SSCOM` 这类发送端可能 **只重复发送 `ZEOF`**
- 并 **不主动发送 `ZFIN`**

这就导致：

- 如果接收端死等 `ZFIN`
- 会话就会停在“文件已经写完，但协议还没真正结束”的状态

### 4.3 Bootloader 端不能在 ZEOF 后立刻输出普通提示文本

当前代码在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L705) 明确保留了这个约束：

- `ZEOF` 之后仍处于协议收尾阶段
- 这时不能向串口插入普通菜单文本

否则会污染 ZMODEM 收尾握手流，进一步把问题放大。

## 5. 当前代码里的解决思路

当前 `boot_zmodem.c` 已经不是“只支持理想标准流程”的实现，而是做了兼容性收尾处理。

### 5.1 首次 ZEOF 只做一次真正落盘

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L681)：

- 第一次收到 `ZEOF`
  - 调用 `ZmWriterFinalize()`
  - 设置 `file_completed = 1`
- 后续重复 `ZEOF`
  - 不再重复落盘
  - 只记为重复 EOF

这避免了：

- 重复 finalize
- 重复写元数据
- 重复写尾页

### 5.2 收到 ZEOF 后不直接结束，而是继续握手

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L703)：

- 如果只是正常首次 EOF
- Bootloader 会继续发 `ZRINIT`
- 保持自己处于可继续收尾握手的状态

这表示当前策略是：

- “文件结束”不等于“会话结束”
- 文件已经完整，不代表上位机收尾已经完成

### 5.3 对 SSCOM 的重复 ZEOF 做兼容

当前代码定义了：

- `ZM_SCOMM_EOF_FIN_THRESHOLD`

含义是：

- 如果收到的 `ZEOF` 达到一定次数
- 就推断对端可能不会再主动发 `ZFIN`
- Bootloader 自己主动发一个 `ZFIN`

对应代码在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L694) 到 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L701)。

这一步是昨天问题的关键兼容修复点。

### 5.4 正常收到 ZFIN 时，进入等待 OO 状态

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L713)：

- 收到 `ZFIN`
- Bootloader 回 `ZFIN`
- 然后把状态切到 `ZM_STAGE_WAIT_OO`
- 等待对端最终发来的 `"OO"`

### 5.5 OO 收齐后才真正 Finish

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L829)：

- `ZmHandleOO()` 会逐字节消费 `"OO"`
- 只有 `oo_count == 0` 时才调用 `ZmFinish()`

这保证了：

- 会话结束点清晰
- 不会在还没收完收尾字符时误判结束

### 5.6 加了超时兜底

在 [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L274)：

- 如果已经进入 `WAIT_OO`
- 但长时间没有等到完整 `"OO"`
- 会触发超时结束

这属于兜底保护，避免无限挂死。

## 6. 当前代码状态下的实际收尾策略

现在的收尾策略可以简化成下面这套：

### 路径 A：标准发送端

1. 收到 `ZEOF`
2. 完成文件 finalize
3. 回复 `ZRINIT`
4. 收到 `ZFIN`
5. 回复 `ZFIN`
6. 收到 `"OO"`
7. `ZmFinish()`

### 路径 B：只重复 ZEOF 的发送端

1. 收到 `ZEOF`
2. 完成文件 finalize
3. 继续等
4. 又收到重复 `ZEOF`
5. 重复次数达到阈值
6. Bootloader 主动发 `ZFIN`
7. 进入 `WAIT_OO`
8. 收到 `"OO"` 或等到超时
9. `ZmFinish()`

这正是对昨天问题的兼容处理。

## 7. 这个问题为什么容易被误判

这个问题很容易被误判成下面几类：

### 7.1 误判成串口波特率不稳

因为症状看起来像：

- 传输末尾卡住
- 有时成功有时失败

但核心并不在波特率，而在 **协议收尾状态机和上位机兼容性**。

### 7.2 误判成文件没写完

实际上很多时候：

- 正文已经写完
- 镜像内容已经落盘
- 卡的是最后的会话结束握手

### 7.3 误判成普通打印打断协议

这类风险确实存在，所以当前代码刻意避免在 `ZEOF` 后立即打印普通菜单文本。  
但昨天那个核心问题不是“多打印了一句”，而是“对端根本不按标准继续发 ZFIN”。

## 8. 当前代码里为定位问题保留了哪些调试手段

当前 `boot_zmodem.c` 里已经保留了专门的调试摘要：

- `ZmTraceAppend()`
- `ZmTraceDump()`
- `ZmPrintSummary()`

输出内容包括：

- 收到的头帧类型
- EOF 次数
- ZFIN 次数
- 发了多少次 `ZRINIT`
- 发了多少次 `ZRPOS`
- 发了多少次 `ZFIN`
- 当前累计接收长度

这类输出就是为了定位昨天这种“正文没问题，收尾卡住”的协议阶段问题。

## 9. 当前问题是否已经“彻底没风险”

不能这么说。

更准确的说法是：

> **当前代码已经针对“重复 ZEOF、不主动发 ZFIN”的典型兼容性问题做了明确处理，但 ZMODEM 仍然是三种协议里最复杂、最依赖上位机行为一致性的路径。**

当前仍然存在的现实风险：

- 不同串口工具的 ZMODEM 实现差异
- 某些工具对 `rz`/`ZRINIT` 的响应行为不同
- 收尾阶段如果对端既不发 `ZFIN`，也不补 `"OO"`，最终只能依赖超时兜底
- 如果串口工具混入普通文本，仍可能污染协议流

## 10. 当前工程里与昨天问题直接相关的关键代码点

建议重点看这些位置：

- ZEOF 处理: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L676)
- SSCOM 兼容收尾: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L694)
- ZFIN 处理: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L713)
- OO 处理: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L829)
- 收尾完成: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L807)
- 完成标志回传给菜单层: [boot_zmodem.c](/h:/00_嵌入式项目/01_FreeRTOS程序_智能家居/OTA_F103%20-0313/F1-bootloader/Drivers/Hardware/boot_zmodem.c#L290)

## 11. 结论

昨天的 ZMODEM 问题，本质上是：

- **正文传输成功**
- **收尾握手不稳定**
- **不同上位机实现差异导致 `ZEOF -> ZFIN -> OO` 这条链路不总是完整发生**

当前工程中的处理策略已经明确变成：

- 第一次 `ZEOF` 只 finalize 一次
- 重复 `ZEOF` 不重复写数据
- 对只发 `ZEOF` 的上位机做兼容
- 必要时 Bootloader 主动发 `ZFIN`
- 最终通过 `OO` 或超时结束会话

如果后续还要继续提升稳定性，优先方向不是再改正文写入，而是：

- 继续围绕收尾状态机做抓包和实测
- 固定一套稳定的上位机工具与参数
- 保留并利用现有 `ZM` / `ZMSTAT` 调试输出
