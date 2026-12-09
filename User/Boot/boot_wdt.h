#ifndef BOOT_WDT_H
#define BOOT_WDT_H

/* 启动BOOT驻留阶段的非阻塞WDT定时。 */
void boot_wdt_init(void);

/* 主循环周期调用；到达有效开放窗口后完成一次WDT服务。 */
void boot_wdt_task(void);

#endif /* BOOT_WDT_H */
