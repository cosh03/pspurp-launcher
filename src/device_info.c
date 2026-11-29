/* Device report, platform-neutral half (see device.h). MIT. */
#include "device.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *device_model_name(int m) {
	switch (m) {
	case 0: return "PSP-1000";
	case 1: return "PSP-2000";
	case 2: case 3: case 6: case 8: return "PSP-3000";
	case 4: return "PSP Go (N1000)";
	case 10: return "PSP Street (E1000)";
	default: return "Unknown";
	}
}

int device_ram_mb(int m) {
	if (m == 0) return 32;
	if (m >= 1 && m <= 10) return 64;
	return 0;
}

void device_firmware_text(unsigned v, char *out, int len) {
	if (!v) { snprintf(out, len, "unknown"); return; }
	snprintf(out, len, "%u.%u%u", (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF);
}

int device_cfw_family(const DeviceInfo *d) {
	if (d->ark_linked) return CFW_ARK;
	if (!d->hen_linked) return d->emulator ? CFW_NONE : CFW_UNKNOWN;
	switch (d->hen_version) {
	case 0x1003: case 0x1004: return CFW_PRO;   /* PRO-C (0x1003, UNCERTAIN), PRO-D (0x1004) */
	case 0x2000: return CFW_ME;    /* (L)ME reports its own number; UNCERTAIN, shown raw as well */
	default: return CFW_OTHER;
	}
}

void device_cfw_text(const DeviceInfo *d, char *out, int len) {
	switch (device_cfw_family(d)) {
	case CFW_ARK:
		/* ARK: sctrlSEGetVersion = major, sctrlHENGetVersion = minor, sctrlHENGetMinorVersion = micro */
		snprintf(out, len, "ARK-%d %d.%d.%d", d->se_version ? d->se_version : 4, d->se_version ? d->se_version : 4,
		         d->hen_version, d->hen_minor);
		break;
	case CFW_PRO: snprintf(out, len, d->hen_version == 0x1004 ? "PRO-D" : "PRO"); break;
	case CFW_ME: snprintf(out, len, "ME / LME"); break;
	case CFW_NONE: snprintf(out, len, d->emulator ? "Emulator" : "None"); break;
	case CFW_OTHER: snprintf(out, len, "Custom firmware (0x%X)", (unsigned)d->hen_version); break;
	default: snprintf(out, len, "Unknown"); break;
	}
}

static void inf_text(int v, char *out, int len) {
	snprintf(out, len, "Infinity %d.%d.%d", (v >> 24) & 0x7F, (v >> 12) & 0xFFF, v & 0xFFF);
}

static const char *find_bytes(const char *h, int hl, const char *n) {
	int nl = (int)strlen(n);
	for (int i = 0; i + nl <= hl; i++)
		if (!memcmp(h + i, n, nl)) return h + i;
	return NULL;
}

void device_parse_inf_config(DeviceInfo *d, const char *buf, int len) {
	d->inf_config = 1;
	d->inf_compat[0] = 0;
	const char *k = find_bytes(buf, len, "inf_boot_compat_path");
	if (!k) return;
	int rest = len - (int)(k - buf);
	/* the value follows its name; an unpicked CFW is stored as "" */
	if (find_bytes(k, rest < 96 ? rest : 96, "procompat")) snprintf(d->inf_compat, sizeof d->inf_compat, "pro");
	else if (find_bytes(k, rest < 96 ? rest : 96, "mecompat")) snprintf(d->inf_compat, sizeof d->inf_compat, "me");
}

int device_permanence(const DeviceInfo *d, char *how, int len) {
	how[0] = 0;
	const char *pick = !strcmp(d->inf_compat, "pro") ? " (boots PRO)" : !strcmp(d->inf_compat, "me") ? " (boots ME)" : "";
	if (d->inf_linked) {               /* Infinity boots the CFW on every power-on */
		inf_text(d->inf_version, how, len);
		snprintf(how + strlen(how), len - (int)strlen(how), "%s", pick);
		return PERM_YES;
	}
	if (d->inf_installed) {            /* installed in flash0; is a CFW picked in its Configuration page? */
		if (d->inf_compat[0]) { snprintf(how, len, "Infinity%s", pick); return PERM_YES; }
		if (d->inf_config) {
			snprintf(how, len, "Infinity installed, no CFW picked yet (start Infinity again, pick PRO)");
			return PERM_NO;
		}
		snprintf(how, len, "Infinity installed (its settings could not be read)");
		return PERM_UNKNOWN;
	}
	int fam = device_cfw_family(d);
	if (fam == CFW_ARK) {
		if (!strcmp(d->ark_exploit, "cIPL")) { snprintf(how, len, "cIPL"); return PERM_YES; }
		if (!strcmp(d->ark_exploit, "Infinity")) { snprintf(how, len, "Infinity"); return PERM_YES; }
		if (!strcmp(d->ark_exploit, "DC")) { snprintf(how, len, "Despertar del Cementerio"); return PERM_UNKNOWN; }
		snprintf(how, len, "Live loader (run again after a reboot)");
		return PERM_NO;
	}
	if (fam == CFW_PRO || fam == CFW_ME) {
		/* PRO/ME on 6.61 are temporary unless Infinity (or a cIPL flasher, e.g. ARK's CustomIPL with
		 * CIPL660.PRO / .LME) boots them. The cIPL case can't be told apart from here. */
		snprintf(how, len, fam == CFW_PRO ? "Fast Recovery (run again after a reboot)" : "Launcher (run again after a reboot)");
		return PERM_NO;
	}
	return PERM_UNKNOWN;
}

/* JSON string with escapes (ASCII control chars dropped) */
static int jstr(char *o, int room, const char *s) {
	int n = 0;
	if (n < room) o[n] = '"';
	n++;
	for (; s && *s; s++) {
		unsigned char c = (unsigned char)*s;
		if (c < 0x20) continue;
		if (c == '"' || c == '\\') { if (n < room) o[n] = '\\'; n++; }
		if (n < room) o[n] = (char)c;
		n++;
	}
	if (n < room) o[n] = '"';
	n++;
	return n;
}

#define APPEND(...) do { int _r = snprintf(out + n, n < len ? len - n : 0, __VA_ARGS__); if (_r > 0) n += _r; } while (0)
#define APPEND_STR(s) do { n += jstr(out + n, n < len ? len - n : 0, (s)); } while (0)
#define TRI(v) ((v) < 0 ? "null" : (v) ? "true" : "false")

int device_json(const DeviceInfo *d, char *out, int len) {
	int n = 0;
	char fw[16], cfw[64], how[64], gen[16];
	device_firmware_text(d->devkit, fw, sizeof fw);
	device_cfw_text(d, cfw, sizeof cfw);
	int perm = device_permanence(d, how, sizeof how);
	if (d->model >= 0) snprintf(gen, sizeof gen, "%02dg", d->model + 1); else gen[0] = 0;
	APPEND("{\n  \"version\": 1,\n  \"writer\": ");
	APPEND_STR(d->writer);
	APPEND(",\n  \"time\": ");
	APPEND_STR(d->time_iso);
	APPEND(",\n  \"unix_time\": %lu,\n  \"model\": {\"code\": %d, \"generation\": ", d->unix_time, d->model);
	APPEND_STR(gen);
	APPEND(", \"name\": ");
	APPEND_STR(device_model_name(d->model));
	APPEND(", \"ram_mb\": %d},\n", device_ram_mb(d->model));
	APPEND("  \"firmware\": {\"version\": ");
	APPEND_STR(fw);
	APPEND(", \"devkit\": \"0x%08X\"},\n", d->devkit);
	APPEND("  \"cfw\": {\"name\": ");
	APPEND_STR(cfw);
	static const char *FAM[] = {"unknown", "none", "ark", "pro", "me", "other"};
	APPEND(", \"family\": \"%s\", \"hen_version\": %d, \"hen_minor\": %d, \"ark_loader\": ",
	       FAM[device_cfw_family(d)], d->hen_linked ? d->hen_version : -1, d->hen_linked ? d->hen_minor : -1);
	APPEND_STR(d->ark_linked ? d->ark_exploit : "");
	APPEND(", \"infinity\": ");
	if (d->inf_linked) {
		char iv[32];
		snprintf(iv, sizeof iv, "%d.%d.%d", (d->inf_version >> 24) & 0x7F, (d->inf_version >> 12) & 0xFFF, d->inf_version & 0xFFF);
		APPEND_STR(iv);
	} else if (d->inf_installed) APPEND_STR("installed");
	else APPEND("null");
	APPEND(", \"infinity_cfw\": ");
	APPEND_STR(d->inf_compat);
	APPEND(", \"permanent\": %s, \"how\": ", TRI(perm));
	APPEND_STR(how);
	APPEND("},\n");
	APPEND("  \"memory\": {\"user_free_kb\": %ld, \"user_max_block_kb\": %ld, \"heap_kb\": %ld},\n",
	       d->user_free_kb, d->user_max_kb, d->heap_kb);
	APPEND("  \"battery\": {\"present\": %s, \"percent\": %d, \"charging\": %s, \"ac_power\": %s},\n",
	       TRI(d->battery_present), d->battery_percent, TRI(d->battery_charging), TRI(d->ac_power));
	APPEND("  \"memory_stick\": {\"free_mb\": %.0f, \"total_mb\": %.0f},\n", d->ms_free_mb, d->ms_total_mb);
	APPEND("  \"emulator\": %s\n}\n", d->emulator ? "true" : "false");
	return n < len ? n : -1;
}

/* ---------------------------------------------------------------- staged.json */
static void copy_str(const char *s, const jtok *t, int n, int obj, const char *key, char *out, int max) {
	int k = json_get(s, t, n, obj, key);
	out[0] = 0;
	if (k >= 0 && t[k].type == J_STR) json_str(s, &t[k], out, max);
}

int staged_parse(Staged *st, const char *s, int len) {
	memset(st, 0, sizeof *st);
	jtok t[160];
	int n = json_parse(s, len, t, 160);
	if (n <= 0 || t[0].type != J_OBJ) return -1;
	int items = json_get(s, t, n, 0, "items");
	if (items < 0 || t[items].type != J_ARR) return -2;
	int i = items + 1;
	for (int k = 0; k < t[items].size && i < n; k++, i = json_next(t, n, i)) {
		if (t[i].type != J_OBJ || st->count >= MAX_STAGED) continue;
		StagedItem *it = &st->items[st->count];
		copy_str(s, t, n, i, "action", it->action, sizeof it->action);
		copy_str(s, t, n, i, "tool", it->tool, sizeof it->tool);
		copy_str(s, t, n, i, "version", it->version, sizeof it->version);
		copy_str(s, t, n, i, "eboot", it->eboot, sizeof it->eboot);
		copy_str(s, t, n, i, "xmb_title", it->xmb_title, sizeof it->xmb_title);
		int b = json_get(s, t, n, i, "min_battery");
		it->min_battery = b >= 0 ? (int)json_int(s, &t[b], 75) : 75;
		if (it->min_battery < 75) it->min_battery = 75;   /* never lower than the tools ask for */
		if (it->action[0] && it->eboot[0]) st->count++;
	}
	return 0;
}

const StagedItem *staged_find(const Staged *st, const char *action) {
	for (int i = 0; i < st->count; i++)
		if (!strcmp(st->items[i].action, action)) return &st->items[i];
	return NULL;
}

int staged_is_updater(const StagedItem *it) {
	static const char tail[] = "/PSP/GAME/UPDATE/EBOOT.PBP";
	size_t l = strlen(it->eboot), t = sizeof tail - 1;
	if (l < t) return 0;
	for (size_t i = 0; i < t; i++) {
		char c = it->eboot[l - t + i];
		if (c >= 'a' && c <= 'z') c -= 32;
		if (c != tail[i]) return 0;
	}
	return 1;
}
