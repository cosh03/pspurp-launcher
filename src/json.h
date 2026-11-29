/* Minimal JSON tokenizer: flat token array, keys own their value (value.parent = key). MIT. */
#ifndef PSPURP_JSON_H
#define PSPURP_JSON_H

typedef enum { J_OBJ, J_ARR, J_STR, J_PRIM } jtype;
typedef struct { jtype type; int start, end, size, parent; } jtok;

#define JSON_NOMEM (-1)
#define JSON_BAD (-2)

/* Tokenizes s[0..len); returns the token count or JSON_NOMEM / JSON_BAD. */
int json_parse(const char *s, int len, jtok *t, int max);
/* Index of the token after t[i] and everything inside it (for a key: after its value). */
int json_next(const jtok *t, int n, int i);
/* Value token of key in object obj, or -1. */
int json_get(const char *s, const jtok *t, int n, int obj, const char *key);
int json_eq(const char *s, const jtok *k, const char *str);
/* Unescaped UTF-8 copy of a string (or primitive) token; returns its length. */
int json_str(const char *s, const jtok *k, char *out, int max);
long json_int(const char *s, const jtok *k, long def);

#endif
