/* Pending self-update files (PSP/PSPURP/pending/<name> -> PSPURP's folder/<name>), host-testable (tests/test_pending.c).
 * Each file: the current one renamed to <name>.upd-old (its clusters untouched), the new one moved in, the old one
 * deleted only after that worked (keep_old, the EBOOT: kept as EBOOT.PBP.old, as before); a failed move puts the old
 * one back; a cut-off apply (power off, crash) is put right by pending_old_recover() on the next boot / apply.
 * Needs sceIo* (pspiofilemgr.h), string.h, strings.h, stdio.h; logs via PENDING_LOG(fmt, ...) if defined. */
#pragma once
/* the suffix of a file put aside (EBOOT.PBP keeps its ".old" for good); not ".old": dev tools keep their own
 * <name>.old backups in that folder (psplink-host card-install.sh, dev.txt.old) */
#define PENDING_ASIDE ".upd-old"
#ifndef PENDING_LOG
#define PENDING_LOG(...) ((void)0)
#endif

static int pending_exists(const char *p) { SceIoStat st; return sceIoGetstat(p, &st) >= 0; }

/* rename, else copy to <dst>.new and rename that into place: a copy cut off (card full, power) never leaves a
 * half-written dst, only a .new that the next boot removes */
static int move_file(const char *src, const char *dst) {
	if (sceIoRename(src, dst) >= 0) return 0;
	char tmp[360];
	snprintf(tmp, sizeof tmp, "%s.new", dst);
	SceUID in = sceIoOpen(src, PSP_O_RDONLY, 0);
	if (in < 0) return in;
	SceUID out = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	if (out < 0) { sceIoClose(in); return out; }
	static char buf[32768];
	int n, r = 0;
	while ((n = sceIoRead(in, buf, sizeof buf)) > 0)
		if (sceIoWrite(out, buf, n) != n) { r = -1; break; }
	sceIoClose(in);
	if (sceIoClose(out) < 0) r = -1;
	if (n < 0) r = n;
	if (r < 0) { sceIoRemove(tmp); return r; }
	sceIoRemove(dst);
	if ((r = sceIoRename(tmp, dst)) < 0) { sceIoRemove(tmp); return r; }
	sceIoRemove(src);
	return 0;
}

/* src -> dst with dst's current file kept as dst.upd-old until the new one is in; keep_old: kept as dst.old for good.
 * Returns move_file's result (< 0: dst is the old file again, src still in pending/) */
static int pending_put(const char *src, const char *dst, int keep_old) {
	char old[360];
	snprintf(old, sizeof old, "%s%s", dst, keep_old ? ".old" : PENDING_ASIDE);
	int aside = 0;
	if (pending_exists(dst)) {
		sceIoRemove(old);
		int a = sceIoRename(dst, old);
		aside = a >= 0;
		if (!aside) PENDING_LOG("usb: pending %s: current one not put aside (%d), replaced in place", dst, a);
	}
	int r = move_file(src, dst);
	PENDING_LOG("usb: pending %s -> %s: %d%s", src, dst, r, aside ? " (old one aside)" : "");
	if (r < 0) {
		if (aside) PENDING_LOG("usb: pending %s not moved: the old one put back: %d", dst, sceIoRename(old, dst));
		return r;
	}
	if (aside && !keep_old) sceIoRemove(old);
	return r;
}

/* <name>.upd-old (or EBOOT.PBP.old) in PSPURP's folder dir = a file pending_put put aside. Cut off before the move:
 * no <name>, the old one goes back (the pending file is still in pending/ and is applied again). After it: <name> is
 * complete (move_file never leaves a half-written one), the .upd-old goes; EBOOT.PBP.old is kept on purpose, other
 * *.old files (dev backups) are never touched. Returns how many it put back. */
static int pending_old_recover(const char *dir) {
	SceUID d = sceIoDopen(dir);
	if (d < 0) return 0;
	SceIoDirent e;
	char names[16][64];
	int n = 0, back = 0;
	const int al = sizeof PENDING_ASIDE - 1;
	memset(&e, 0, sizeof e);
	while (n < 16 && sceIoDread(d, &e) > 0) {
		int l = strlen(e.d_name);
		if (!FIO_S_ISDIR(e.d_stat.st_mode) && e.d_name[0] != '.' && l < 64 &&
		    ((l > al && !strcasecmp(e.d_name + l - al, PENDING_ASIDE)) || !strcasecmp(e.d_name, "EBOOT.PBP.old")))
			snprintf(names[n++], 64, "%s", e.d_name);
		memset(&e, 0, sizeof e);
	}
	sceIoDclose(d);
	for (int i = 0; i < n; i++) {
		char old[340], base[340];
		int eb = !strcasecmp(names[i], "EBOOT.PBP.old");
		snprintf(old, sizeof old, "%s/%s", dir, names[i]);
		snprintf(base, sizeof base, "%s/%.*s", dir, (int)strlen(names[i]) - (eb ? 4 : al), names[i]);
		if (!pending_exists(base)) {
			int r = sceIoRename(old, base);
			back += r >= 0;
			PENDING_LOG("boot: %s missing (update cut off): old one put back: %d", base, r);
		} else if (!eb) PENDING_LOG("boot: %s replaced: old one removed: %d", base, sceIoRemove(old));
	}
	return back;
}
