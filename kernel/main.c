/* Tandem OS - kernel entry and main loop */
#include "os.h"

void tandem_main(void) {
    klog("Tandem OS kernel " TANDEM_VERSION " \"Clawd\" on %s - %s", plat_name(), cpu_brand);
    fs_init();
    gui_register();
    boot_step("processor cores", cores_init);
    boot_step("apps and programs", plat_load_apps);
    web_register();
    fox_register();
    guard_register();
    linux_register();
    temple_register();
    dos_register();
    craft_register();
    vr_register();
    emu_register();
    eilik_register();
    if (W >= TBW + 40) tb_register();
    boot_step("saved files", disk_load);
    boot_step("packages", poj_boot);
    step_report();

    boot_menu();
    char b[160];
    boot_log("\x01" "1TandemBoot\x01" "0 handed over to the TK core");
    fmt(b, sizeof b, "  cpu: %s (%s)", cpu_brand, cpu_vendor); boot_log(b);
    fmt(b, sizeof b, "  memory: %u MiB usable, kernel heap %u MiB", mem_total >> 20, heap_total() >> 20); boot_log(b);
    fmt(b, sizeof b, "  platform: %s, display %dx%d 32bpp", plat_name(), W, H); boot_log(b);
    boot_log(starts(plat_name(), "PC") ? "  devices: IDT, 8259 PIC, PIT 100 Hz, PS/2 keyboard + mouse, COM1"
                                       : "  devices: UEFI GOP display, USB keyboard + pointer, firmware timer, serial");
    boot_log("  ramfs: / mounted, launchd plists and tinit units loaded");
    init_boot(boot_log);
    boot_log("\x01" "2[  OK  ]\x01" "0 Reached graphical desktop");
    if (sizeof(void *) == 4) sleep_ticks(30);

    ui_init();
    disk_settings();
    me_load();
    theme_load();
    boot_step("server", serve_boot);
    if (!me.done && sizeof(void *) == 8) setup_start();
    {
        char ev[200];
        fmt(ev, sizeof ev, "{\"event\":\"ready\",\"os\":\"Tandem OS " TANDEM_VERSION "\",\"boot\":\"%s\",\"screen\":[%d,%d]}",
            boot_mode == 0 ? "dual" : boot_mode == 1 ? "tk" : "mach", W, H);
        agent_event(ev);
    }

    snd_play(SND_START);
    u32 lastf = 0;
    int mbl = 0;
    for (;;) {
        int k;
        while ((k = kb_get()) >= 0) ui_key(k);
        int dx, dy, bt;
        while (ms_get(&dx, &dy, &bt)) {
            if (dx || dy) ui_move(mx + dx, my + dy);
            if ((bt & 1) != mbl) { mbl = bt & 1; ui_button(mbl); }
        }
        net_poll();
        netcmd_tick();
        anet_tick();
        serve_tick();
        disk_tick();
        upd_tick();
        snd_beat();
#ifdef TANDEM_CHAOS
        chaos_tick();
#endif
        setup_tick();
        power_tick();
        tb_tick();
        bat_tick();
        sched_run();
        int lb = linux_tick(); lb |= temple_tick(); lb |= vr_tick(); lb |= fox_running();
        { static int was; char ip[16]; int on = net_online(ip) == 1; if (on && !was) toast("Online", ip); if (on != was) { was = on; redraw = 1; } }
        if ((redraw && !serve_screen() && (power_now == 2 || ticks - lastf >= 2)) || ticks - lastf >= (serve_screen() ? 100u : power_doze() ? 200u : 25u)) {
            u64 t0 = cycles();
            redraw = 0;
            ui_frame();
            proc_charge("com.tandem.WindowServer", (u32)((cycles() - t0) >> 8));
            lastf = ticks;
        }
        if (prog_busy() || lb || serve_busy() || (power_now == 2 && app_gaming())) plat_poll(); else plat_idle();
    }
}
