# TLE9954 单槽 LIN Bootloader

## 当前有效工程

- Keil 工程：`TLE9954_BOOT_FAST_TEST/TLE995x_FOC.uvprojx`
- 当前目标：`TLE9954_BOOT`
- BOOT：`0x12000000..0x12002FFF`，12 KB
- APP：`0x12003000..0x120107FF`，54 KB
- UDATA：`0x12010800..0x12010FFF`，保存升级状态和 APP 有效元数据
- 开发阶段 BootROM 配置保持 `NAC=0x06`

`TLE9954_BOOT`、`TLE9954_BOOT_v0` 和 `回退备份` 保留为历史/回退工程，不能与当前有效工程混用。

## 当前启动与升级流程

1. 无升级请求时检查 APP 向量和 UDATA 有效元数据，合法后写入 `BJMP` 并跳转 APP。
2. APP 收到 `0x10 02` 后先发送肯定响应，再写入一次性 BOOT 请求并软件复位。
3. BOOT 消费升级请求，初始化最小 LIN 从机，只接收诊断请求 `0x3C` 并通过 `0x3D` 响应。
   两个诊断ID均使用Classic Checksum（仅数据字节参与计算）；V2快速数据ID `0x3B`使用Enhanced Checksum。
4. 升级顺序为 `0x10 02 → 0x31 → 0x34 → 0x36 → 0x37 → 0x11 01`。
5. `0x31` 先使 APP 无效，再擦除 27 个 APP 扇区。
6. `0x36` 每块携带最多 64 字节数据，在主循环写入 Flash 并立即读回校验。
7. `0x37` 校验总长度及 CRC32，成功后写入 `APPV` 有效元数据。
8. `0x11 01` 肯定响应发送完成后复位；BOOT 再次校验并启动新 APP。

## 当前参与 BOOT 构建的业务文件

- `boot_main.c`：启动决策、APP 向量检查和跳转。
- `boot_lin.c`：最小 LIN 从机、`0x3C/0x3D` 和 LIN-TP 重组。
- `boot_uds.c`：会话、`0x31` 擦除任务、SWD/BSL接口管理及服务分发。
- `boot_flash.c`：地址边界、扇区擦除、64 字节页写入、读回、CRC 和元数据。
- `boot_wdt.c`：非阻塞看门狗维护。
- `boot_swd.c`：BootROM Interface Management封装；文件名保留兼容，当前同时管理SWD与BSL。
- `UDS_service/`：`0x11/0x34/0x36/0x37` 独立服务模块。

## SWD与BootROM BSL接口管理

接口管理只允许在编程会话已经建立且`0x27`安全访问已经解锁时执行；
Flash擦除、下载、页写入或最终提交期间返回`NRC 0x22`。BOOT先通过`0x3D`
完整发送`0x71`肯定响应，随后在LINUART `EOFTSEQ`事件中提交BootROM请求并复位。

| 对象 | Routine ID | 关闭请求 | 恢复请求 |
|---|---:|---|---|
| SWD | `F1A0` | `19 05 31 01 F1 A0 01 AA` | `19 05 31 01 F1 A0 02 AA` |
| BootROM BSL | `F1A1` | `19 05 31 01 F1 A1 01 AA` | `19 05 31 01 F1 A1 02 AA` |

接口号为SWD `0x01`、BSL `0x10`；BootROM操作码为关闭`0x50`、恢复`0xFF`。
其中首字节`0x19`为当前BOOT与APP统一的诊断NAD。肯定响应只表示
BOOT已接受并武装操作，不表示复位后的硬件状态已经验证。

警告：恢复接口使用BootROM高风险操作码`0xFF`，可能擦除当前Flash。恢复SWD后应
立即使用J-Link重烧完整合并HEX；恢复BSL必须先在可牺牲样板验证，再开放上位机按钮。
开发阶段继续保持`NAC=0x06`，不得因为增加接口管理命令而修改NAC。

## 已验证与待验证

已完成板上主流程：APP 普通 LIN、APP 进入 BOOT、真实擦除、完整固件写入、Flash CRC、有效标志、ECU 复位及升级后 APP 恢复通信。关键阶段断电后能够停留在 BOOT并从头重新升级。

仍需完成正式验收：冷启动/循环压力测试、乱序和超时等异常传输测试、量产安全访问方案、自动一键升级、发布版本管理。当前约 5 分钟升级速度先作为稳定基线保留。

## 烧录规则

- Keil Flash Download 只选择 **Erase Sectors**，禁止 **Erase Full Chip**。
- BOOT 与 APP 分别烧录各自 HEX，不进行整片擦除。
- 修改启动、移交、LIN 或 Flash 代码后，必须重新验证冷上电以及 APP 的 `0x18/0x19`。
