TLE9954 BOOT 暖复位/LIN无响应诊断版
====================================

一、用途

本工程由 TLE9954_BOOT_20261109 复制而来，只用于定位：
APP已经响应第一次10 02，但暖复位后BOOT不响应第二次10 02的问题。
正式BOOT工程未修改。

编译输出文件：Objects\TLE9954_BOOT_DIAG.hex


二、诊断寄存器

APP写入BOOT请求时：
PMU->GPUDATA0.reg = 0x424F4F54
PMU->GPUDATA1.reg = 0xBDB0B0AB
PMU->GPUDATA2.reg = 0x00010002

BOOT确认并清除上述请求后，诊断版写入：
PMU->GPUDATA1.reg = 0x44494147（DIAG）
PMU->GPUDATA2.reg = 启动阶段码

阶段码：
0xB0070001：已进入BOOT main，并识别到APP升级请求
0xB0070010：准备执行boot_wdt_init
0xB0070011：boot_wdt_init执行完成
0xB0070020：准备执行boot_lin_init
0xB0070021：boot_lin_init执行完成
0xB0070030：已进入BOOT主循环


三、测试步骤

1. 编译本诊断工程，将 Objects\TLE9954_BOOT_DIAG.hex 通过LINK烧入BOOT分区。
2. 使用正式APP，运行30次升级耐久脚本。
3. 一旦出现“BOOT 10 02没有最终响应”，立即停止，不要断电、不要复位。
4. 使用LINK/SWD以“不复位芯片”的方式连接并暂停CPU。
5. 在Keil Watch窗口读取：
   PMU->GPUDATA0.reg
   PMU->GPUDATA1.reg
   PMU->GPUDATA2.reg
   boot_diag_stage
   PC
6. 保存这些数值和PC所在函数，再决定修改WDT、LIN初始化或复位流程。

推荐使用J-Link Commander直接读取，避免Keil自动复位：

启动：D:\Mywork\Keil_v5\ARM\Segger\JLink.exe

依次输入：
device TLE9954EQA40
si SWD
speed 1000
connect
halt
mem32 0x400000F0 3
regs

物理地址：
0x400000F0 = GPUDATA0
0x400000F4 = GPUDATA1
0x400000F8 = GPUDATA2

禁止输入 r、reset、loadfile、erase；这些命令会破坏故障现场。


四、结果解释

仍为BOOT请求三元组：可能尚未进入BOOT main，重点检查复位/SystemInit/WDT。
最后阶段为0xB0070010：卡在boot_wdt_init。
最后阶段为0xB0070011或0xB0070020：进入了WDT阶段，但未完成LIN初始化。
最后阶段为0xB0070021：LIN初始化已返回，尚未进入主循环。
最后阶段为0xB0070030：BOOT已经进入主循环，重点检查LIN中断、NVIC、收发器和看门狗复位。

注意：PMU保留寄存器掉电后会丢失，因此发生故障后不能先断电。
