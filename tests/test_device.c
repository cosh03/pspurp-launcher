/* Host test (gcc): device report JSON, CFW naming/permanence, staged.json. Run: tests/run.sh */
#include "../src/device.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static DeviceInfo base(void) {
	DeviceInfo d;
	memset(&d, 0, sizeof d);
	d.model = 10;
	d.devkit = 0x06060110;
	d.hen_linked = 1;
	d.hen_version = 0x1003;
	d.user_free_kb = 1800;
	d.battery_present = 1;
	d.battery_percent = 82;
	d.ac_power = 1;
	strcpy(d.time_iso, "2026-11-29T14:05:00");
	strcpy(d.writer, "PSPURP Launcher 1.1 \"test\"");
	return d;
}

int main(void) {
	char buf[2048], how[64], t[64];
	DeviceInfo d = base();
	device_firmware_text(d.devkit, t, sizeof t);
	assert(!strcmp(t, "6.61"));
	device_firmware_text(0x06030910, t, sizeof t);
	assert(!strcmp(t, "6.39"));
	assert(!strcmp(device_model_name(10), "PSP Street (E1000)") && device_ram_mb(10) == 64);
	assert(!strcmp(device_model_name(0), "PSP-1000") && device_ram_mb(0) == 32);
	assert(!strcmp(device_model_name(8), "PSP-3000") && !strcmp(device_model_name(4), "PSP Go (N1000)"));
	assert(device_ram_mb(-1) == 0 && !strcmp(device_model_name(-1), "Unknown"));

	/* owner's PSP: Street, PRO via Fast Recovery -> not permanent */
	assert(device_cfw_family(&d) == CFW_PRO);
	assert(device_permanence(&d, how, sizeof how) == PERM_NO);
	d.hen_version = 0x1004;
	device_cfw_text(&d, t, sizeof t);
	assert(!strcmp(t, "PRO-D"));
	/* Infinity loaded -> permanent */
	d.inf_linked = 1;
	d.inf_version = (2 << 24) | (0 << 12) | 5;
	assert(device_permanence(&d, how, sizeof how) == PERM_YES && !strcmp(how, "Infinity 2.0.5"));
	/* ARK-4 live vs cIPL */
	d = base();
	d.ark_linked = 1;
	d.hen_version = 20;
	d.hen_minor = 69;
	strcpy(d.ark_exploit, "Live");
	device_cfw_text(&d, t, sizeof t);
	assert(!strcmp(t, "ARK-4 4.20.69"));
	d.se_version = 5; d.hen_version = 2; d.hen_minor = 3;
	device_cfw_text(&d, t, sizeof t);
	assert(!strcmp(t, "ARK-5 5.2.3"));
	assert(device_permanence(&d, how, sizeof how) == PERM_NO);
	strcpy(d.ark_exploit, "cIPL");
	assert(device_permanence(&d, how, sizeof how) == PERM_YES);
	strcpy(d.ark_exploit, "Infinity");
	assert(device_permanence(&d, how, sizeof how) == PERM_YES);
	/* emulator: nothing linked */
	d = base();
	d.hen_linked = 0;
	d.emulator = 1;
	d.model = -1;
	assert(device_cfw_family(&d) == CFW_NONE);

	d = base();
	int n = device_json(&d, buf, sizeof buf);
	assert(n > 0);
	puts(buf);
	assert(strstr(buf, "\"name\": \"PSP Street (E1000)\""));
	assert(strstr(buf, "\"generation\": \"11g\""));
	assert(strstr(buf, "\"version\": \"6.61\""));
	assert(strstr(buf, "\"family\": \"pro\""));
	assert(strstr(buf, "\"permanent\": false"));
	assert(strstr(buf, "\\\"test\\\""));
	assert(device_json(&d, buf, 100) == -1);

	const char *S = "{\"version\":1,\"items\":[{\"action\":\"persist\",\"tool\":\"Infinity\",\"version\":\"2.0.5\","
	                "\"eboot\":\"ms0:/PSP/GAME/UPDATE/EBOOT.PBP\",\"xmb_title\":\"Infinity\",\"min_battery\":50},"
	                "{\"action\":\"update\",\"tool\":\"ARK-4\"},{\"x\":1}]}";
	Staged st;
	assert(staged_parse(&st, S, (int)strlen(S)) == 0);
	assert(st.count == 1);   /* the update item has no eboot */
	const StagedItem *p = staged_find(&st, "persist");
	assert(p && !strcmp(p->tool, "Infinity") && p->min_battery == 75);
	assert(!staged_find(&st, "update"));
	assert(staged_is_updater(p));
	StagedItem u = *p;
	snprintf(u.eboot, sizeof u.eboot, "ms0:/psp/game/update/eboot.pbp");
	assert(staged_is_updater(&u));
	snprintf(u.eboot, sizeof u.eboot, "ms0:/PSP/GAME/CustomIPL/EBOOT.PBP");
	assert(!staged_is_updater(&u));
	snprintf(u.eboot, sizeof u.eboot, "EBOOT.PBP");
	assert(!staged_is_updater(&u));
	assert(staged_parse(&st, "[]", 2) < 0);
	/* Infinity installed in flash, PRO picked in its Configuration page, not linked */
	DeviceInfo e;
	memset(&e, 0, sizeof e);
	e.model = -1;
	e.inf_installed = 1;
	char ihow[96];
	assert(device_permanence(&e, ihow, sizeof ihow) == PERM_UNKNOWN);
	static const char CFG[] = "INF\x01\x01\0\0\0\x30\0\0\0\x2a\0\0\0inf_boot_compat_path\0flash0:/kd/procompat.bin";
	device_parse_inf_config(&e, CFG, sizeof CFG - 1);
	assert(!strcmp(e.inf_compat, "pro"));
	assert(device_permanence(&e, ihow, sizeof ihow) == PERM_YES && strstr(ihow, "PRO"));
	assert(device_json(&e, buf, sizeof buf) > 0 && strstr(buf, "\"infinity\": \"installed\"") && strstr(buf, "\"permanent\": true"));
	static const char CFG2[] = "INF\x01\x01\0\0\0inf_boot_compat_path\0\0";
	device_parse_inf_config(&e, CFG2, sizeof CFG2 - 1);
	assert(!e.inf_compat[0] && device_permanence(&e, ihow, sizeof ihow) == PERM_NO);
	e.inf_linked = 1; e.inf_version = (2 << 24) | (3 << 0);
	device_parse_inf_config(&e, CFG, sizeof CFG - 1);
	assert(device_permanence(&e, ihow, sizeof ihow) == PERM_YES && !strcmp(ihow, "Infinity 2.0.3 (boots PRO)"));
	puts("device tests ok");
	return 0;
}
