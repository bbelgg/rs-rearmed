// Small helpers for an edit of one of the game's files (rc_asset.h): a value in a JSON text, by its path, and a part of
// a Wwise sound bank, by its four letters. All of it is here, in C for the mod's own library: nothing of it is asked of
// the runtime, so it works in any version.
//
//   static int edit(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
//     size_t len;
//     char *text = rc_json_replace((const char *)in, n, "Audio/TimeFactor", "2.0", &len);
//     if (!text) return -1;  // no such value: the edit is skipped, with a log line
//     rc_asset_set(out, text, len);
//     free(text);
//     return 1;
//   }
//
// A path is names with '/' between them, as the text has them (their case too), from the outermost; in a list, a number
// from 0: "Static/Chords/Entries/3/Name". An empty path is the whole text. A name with a '/' in it can't be asked for.
#ifndef RC_ASSET_HELP_H
#define RC_ASSET_HELP_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// --- JSON: these three give the place after what is at i, n at the text's end; the last two 0 when it isn't whole
static inline size_t rc_json_space_(const char *t, size_t n, size_t i) {
  while (i < n && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n')) i++;
  return i;
}
static inline size_t rc_json_string_(const char *t, size_t n, size_t i) {
  for (i++; i < n; i++) {
    if (t[i] == '\\') i++;
    else if (t[i] == '"') return i + 1;
  }
  return 0;
}
static inline size_t rc_json_value_(const char *t, size_t n, size_t i) {
  const size_t from = i;
  size_t depth = 0;
  while (i < n) {
    const char c = t[i];
    if (c == '"') {
      if (!(i = rc_json_string_(t, n, i))) return 0;
    } else if (c == '{' || c == '[') {
      depth++, i++;
    } else if (c == '}' || c == ']') {
      if (!depth) break;
      depth--, i++;
    } else if (depth || !(c == ',' || c == ':' || c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
      i++;
      if (!depth) continue;  // a number or a word: to its end
    } else {
      break;
    }
    if (!depth) return i;
  }
  return depth || i == from ? 0 : i;
}

// The value at path in the n bytes of text: where it begins, and its length in *len, a string's with its quotes. NULL
// when there is none.
static inline const char *rc_json_find(const char *text, size_t n, const char *path, size_t *len) {
  size_t i = n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3) ? 3 : 0;
  i = rc_json_space_(text, n, i);
  while (*path) {
    const size_t k = strcspn(path, "/");
    const char open = i < n ? text[i] : 0;
    size_t left = 0;  // in a list, how many values are before it
    if (open == '[') {
      if (!k || k > 9 || strspn(path, "0123456789") != k) return NULL;
      left = (size_t)strtoul(path, NULL, 10);
    } else if (open != '{') {
      return NULL;
    }
    for (i = rc_json_space_(text, n, i + 1);; i = rc_json_space_(text, n, i + 1)) {
      int is = !left;
      if (i >= n || text[i] == ']' || text[i] == '}') return NULL;
      if (open == '{') {
        const size_t name = i + 1, end = text[i] == '"' ? rc_json_string_(text, n, i) : 0;
        if (!end) return NULL;
        is = end - 1 - name == k && !memcmp(text + name, path, k);
        i = rc_json_space_(text, n, end);
        if (i >= n || text[i] != ':') return NULL;
        i = rc_json_space_(text, n, i + 1);
      } else {
        left--;
      }
      if (is) break;
      if (!(i = rc_json_value_(text, n, i))) return NULL;
      i = rc_json_space_(text, n, i);
      if (i >= n || text[i] != ',') return NULL;
    }
    path += k + (path[k] == '/');
  }
  const size_t end = rc_json_value_(text, n, i);
  if (!end) return NULL;
  *len = end - i;
  return text + i;
}

// The text with the value at path replaced by `value`, itself JSON ("2.0", "\"a string\"", "[1, 2]") and put in as it
// is: malloc'ed with a NUL after it, *out_n bytes. NULL when there is no such value.
static inline char *rc_json_replace(const char *text, size_t n, const char *path, const char *value, size_t *out_n) {
  size_t was = 0;
  const char *at = rc_json_find(text, n, path, &was);
  const size_t k = strlen(value), before = at ? (size_t)(at - text) : 0;
  char *out = at ? (char *)malloc(n - was + k + 1) : NULL;
  if (!out) return NULL;
  memcpy(out, text, before);
  memcpy(out + before, value, k);
  memcpy(out + before + k, at + was, n - before - was);
  *out_n = n - was + k;
  out[*out_n] = 0;
  return out;
}

// The first chunk `id` ("HIRC", "DIDX", "DATA") of a Wwise sound bank (.bnk) of n bytes: its contents, after the four
// letters and the size, and their length in *len. NULL when there is none, or the bank is cut short.
static inline const uint8_t *rc_bnk_find(const uint8_t *bank, size_t n, const char *id, size_t *len) {
  for (size_t i = 0; n - i >= 8;) {
    const uint8_t *p = bank + i;
    const size_t k = (size_t)p[4] | (size_t)p[5] << 8 | (size_t)p[6] << 16 | (size_t)p[7] << 24;
    if (k > n - i - 8) return NULL;
    if (!strncmp((const char *)p, id, 4)) {
      *len = k;
      return p + 8;
    }
    i += 8 + k;
  }
  return NULL;
}

#endif
