/* Minimal JSON tokenizer (jsmn-style: flat token array, no allocation). MIT. */
#include "json.h"
#include <string.h>

static int new_tok(jtok *t, int *n, int max, jtype type, int start, int parent) {
	if (*n >= max) return -1;
	jtok *k = &t[*n];
	k->type = type; k->start = start; k->end = -1; k->size = 0; k->parent = parent;
	return (*n)++;
}

int json_parse(const char *s, int len, jtok *t, int max) {
	int n = 0, cur = -1; /* cur = innermost open container */
	int i = 0;
	while (i < len) {
		char c = s[i];
		switch (c) {
		case '{': case '[': {
			int k = new_tok(t, &n, max, c == '{' ? J_OBJ : J_ARR, i, cur);
			if (k < 0) return JSON_NOMEM;
			if (cur >= 0) t[cur].size++;
			cur = k; i++;
			break;
		}
		case '}': case ']': {
			jtype want = c == '}' ? J_OBJ : J_ARR;
			/* a key string's parent is the object; walk up from cur to the container */
			while (cur >= 0 && (t[cur].type != want || t[cur].end >= 0)) {
				if (t[cur].type == J_OBJ || t[cur].type == J_ARR) return JSON_BAD;
				cur = t[cur].parent;
			}
			if (cur < 0) return JSON_BAD;
			t[cur].end = i + 1;
			cur = t[cur].parent;
			/* if we closed a value of a key, step past the key */
			if (cur >= 0 && t[cur].type == J_STR) cur = t[cur].parent;
			i++;
			break;
		}
		case '"': {
			int start = ++i;
			while (i < len && s[i] != '"') {
				if (s[i] == '\\') i++;
				i++;
			}
			if (i >= len) return JSON_BAD;
			int k = new_tok(t, &n, max, J_STR, start, cur);
			if (k < 0) return JSON_NOMEM;
			t[k].end = i;
			if (cur >= 0) t[cur].size++;
			i++;
			/* a string followed by ':' is a key: its value becomes its child */
			int j = i;
			while (j < len && (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n')) j++;
			if (j < len && s[j] == ':' && cur >= 0 && t[cur].type == J_OBJ) {
				cur = k; i = j + 1;
			} else if (cur >= 0 && t[cur].type == J_STR) {
				cur = t[cur].parent; /* value of a key done */
			}
			break;
		}
		case ' ': case '\t': case '\r': case '\n': case ',': case ':':
			i++;
			break;
		default: { /* number, true, false, null */
			int start = i;
			while (i < len && !strchr(" \t\r\n,:]}", s[i])) i++;
			int k = new_tok(t, &n, max, J_PRIM, start, cur);
			if (k < 0) return JSON_NOMEM;
			t[k].end = i;
			if (cur >= 0) t[cur].size++;
			if (cur >= 0 && t[cur].type == J_STR) cur = t[cur].parent;
			break;
		}
		}
	}
	if (cur >= 0) return JSON_BAD;
	return n;
}

int json_next(const jtok *t, int n, int i) {
	int end = t[i].end;
	int j = i + 1;
	if (t[i].type == J_STR && j < n && t[j].parent == i) {
		/* a key: skip its value */
		return json_next(t, n, j);
	}
	if (t[i].type == J_OBJ || t[i].type == J_ARR) {
		while (j < n && t[j].start < end) j++;
	}
	return j;
}

int json_eq(const char *s, const jtok *k, const char *str) {
	int l = (int)strlen(str);
	return k->type == J_STR && k->end - k->start == l && !strncmp(s + k->start, str, l);
}

int json_get(const char *s, const jtok *t, int n, int obj, const char *key) {
	if (obj < 0 || t[obj].type != J_OBJ) return -1;
	int i = obj + 1;
	for (int m = 0; m < t[obj].size && i < n; m++) {
		if (json_eq(s, &t[i], key) && i + 1 < n && t[i + 1].parent == i) return i + 1;
		i = json_next(t, n, i);
	}
	return -1;
}

static int hexval(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

int json_str(const char *s, const jtok *k, char *out, int max) {
	int o = 0;
	if (max <= 0) return 0;
	if (k->type == J_PRIM) {
		int l = k->end - k->start;
		if (l > max - 1) l = max - 1;
		memcpy(out, s + k->start, l);
		out[l] = 0;
		return l;
	}
	if (k->type != J_STR) { out[0] = 0; return 0; }
	for (int i = k->start; i < k->end && o < max - 1; i++) {
		char c = s[i];
		if (c != '\\') { out[o++] = c; continue; }
		if (++i >= k->end) break;
		c = s[i];
		switch (c) {
		case 'n': out[o++] = '\n'; break;
		case 't': out[o++] = '\t'; break;
		case 'r': break;
		case 'b': case 'f': break;
		case 'u': {
			unsigned cp = 0;
			if (i + 4 >= k->end) { i = k->end; break; }
			for (int h = 1; h <= 4; h++) {
				int v = hexval(s[i + h]);
				cp = cp * 16 + (v < 0 ? 0 : v);
			}
			i += 4;
			/* surrogate pair */
			if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < k->end && s[i + 1] == '\\' && s[i + 2] == 'u') {
				unsigned lo = 0;
				for (int h = 3; h <= 6; h++) {
					int v = hexval(s[i + h]);
					lo = lo * 16 + (v < 0 ? 0 : v);
				}
				if (lo >= 0xDC00 && lo < 0xE000) {
					cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
					i += 6;
				}
			}
			if (cp < 0x80) { out[o++] = (char)cp; }
			else if (cp < 0x800) {
				if (o + 2 >= max) { i = k->end; break; }
				out[o++] = (char)(0xC0 | (cp >> 6)); out[o++] = (char)(0x80 | (cp & 0x3F));
			} else if (cp < 0x10000) {
				if (o + 3 >= max) { i = k->end; break; }
				out[o++] = (char)(0xE0 | (cp >> 12)); out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
				out[o++] = (char)(0x80 | (cp & 0x3F));
			} else {
				if (o + 4 >= max) { i = k->end; break; }
				out[o++] = (char)(0xF0 | (cp >> 18)); out[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
				out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[o++] = (char)(0x80 | (cp & 0x3F));
			}
			break;
		}
		default: out[o++] = c; break; /* \" \\ \/ */
		}
	}
	out[o] = 0;
	return o;
}

long json_int(const char *s, const jtok *k, long def) {
	if (!k || k->type != J_PRIM) return def;
	long v = 0;
	int i = k->start, neg = 0;
	if (s[i] == '-') { neg = 1; i++; }
	if (i >= k->end || s[i] < '0' || s[i] > '9') return def;
	for (; i < k->end && s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + (s[i] - '0');
	return neg ? -v : v;
}
