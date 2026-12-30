#include "recipe_share.h"
#include "fm_base64url.h"
#include <string.h>

int FM_RecipeShare_decode(struct FM_RecipeShare *work, const uint8_t *bytes,
                          size_t length, char *json, size_t capacity)
{
    if (!work || !bytes || !json || !capacity || !length)
        return -1;

    heatshrink_decoder_reset(&work->decoder);
    size_t input = 0;
    size_t output = 0;
    do {
        size_t accepted;
        if (heatshrink_decoder_sink(&work->decoder, (uint8_t *)(bytes + input),
                                     length - input, &accepted) < 0)
            return -1;
        input += accepted;

        size_t produced;
        if (heatshrink_decoder_poll(&work->decoder, (uint8_t *)json + output,
                                     capacity - output, &produced) < 0)
            return -1;
        output += produced;
        if (output == capacity || (!accepted && !produced))
            return -1;
    } while (input < length ||
             heatshrink_decoder_finish(&work->decoder) != HSDR_FINISH_DONE);

    json[output] = 0;
    if (!output || strlen(json) != output)
        return -1;
    return (int)output;
}

static int url_char(uint8_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

int FM_RecipeShare_decodeUrl(struct FM_RecipeShare *work, const uint8_t *url,
                             size_t length, char *json, size_t capacity,
                             char settings_id[FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY])
{
    static const char settings_prefix[] = FM_RECIPE_SHARE_SETTINGS_URL_PREFIX;
    static const char bundle_prefix[] = FM_RECIPE_SHARE_BUNDLE_URL_PREFIX;
    size_t prefix = sizeof(FM_RECIPE_SHARE_URL_PREFIX) - 1;
    size_t end = length;

    if (!work || !url || !json || !capacity || !settings_id)
        return -1;
    settings_id[0] = 0;

    if (length > sizeof(settings_prefix) - 1 &&
        !memcmp(url, settings_prefix, sizeof(settings_prefix) - 1)) {
        prefix = sizeof(settings_prefix) - 1;
        end = prefix;
        while (end < length && url_char(url[end]))
            ++end;
        if (length - end <= 4 || memcmp(url + end, "&id=", 4))
            return -1;
        const size_t id_size = length - end - 4;
        if (id_size >= FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY)
            return -1;
        for (size_t i = 0; i < id_size; ++i)
            if (!url_char(url[end + 4 + i]))
                return -1;
        memcpy(settings_id, url + end + 4, id_size);
        settings_id[id_size] = 0;
    } else if (length > sizeof(bundle_prefix) - 1 &&
               !memcmp(url, bundle_prefix, sizeof(bundle_prefix) - 1)) {
        prefix = sizeof(bundle_prefix) - 1;
    } else if (length <= prefix || memcmp(url, FM_RECIPE_SHARE_URL_PREFIX, prefix)) {
        return -1;
    }

    int compressed = FM_Base64Url_decode(work->compressed, sizeof(work->compressed),
                                         url + prefix, end - prefix);
    if (compressed <= 0)
        return -1;

    return FM_RecipeShare_decode(work, work->compressed, (size_t)compressed,
                                 json, capacity);
}

static size_t skip_ws(const char *json, size_t len, size_t pos)
{
    while (pos < len) {
        char c = json[pos];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            break;
        ++pos;
    }
    return pos;
}

static int scan_string(const char *json, size_t len, size_t start, size_t *end_out)
{
    if (start >= len || json[start] != '"')
        return 0;
    for (size_t i = start + 1; i < len; ++i) {
        unsigned char c = (unsigned char)json[i];
        if (c == '\\') {
            if (++i >= len)
                return 0;
        } else if (c == '"') {
            *end_out = i + 1;
            return 1;
        } else if (c < 0x20) {
            return 0;
        }
    }
    return 0;
}

static int scan_object(const char *json, size_t len, size_t start, size_t *end_out)
{
    if (start >= len || json[start] != '{')
        return 0;
    size_t depth = 0;
    for (size_t i = start; i < len; ) {
        char c = json[i];
        if (c == '"') {
            if (!scan_string(json, len, i, &i))
                return 0;
            continue;
        }
        if (c == '{') {
            ++depth;
        } else if (c == '}') {
            if (--depth == 0) {
                *end_out = i + 1;
                return 1;
            }
        }
        ++i;
    }
    return 0;
}

static int scan_value(const char *json, size_t len, size_t start, size_t *end_out)
{
    if (start >= len)
        return 0;
    char c = json[start];
    if (c == '"')
        return scan_string(json, len, start, end_out);
    if (c == '{')
        return scan_object(json, len, start, end_out);
    if (c == '[') {
        size_t depth = 0;
        for (size_t i = start; i < len; ) {
            char ch = json[i];
            if (ch == '"') {
                if (!scan_string(json, len, i, &i))
                    return 0;
                continue;
            }
            if (ch == '[') {
                ++depth;
            } else if (ch == ']') {
                if (--depth == 0) {
                    *end_out = i + 1;
                    return 1;
                }
            }
            ++i;
        }
        return 0;
    }
    size_t i = start;
    while (i < len) {
        char ch = json[i];
        if (ch == ',' || ch == '}' || ch == ']' ||
            ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            break;
        ++i;
    }
    if (i == start)
        return 0;
    *end_out = i;
    return 1;
}

int FM_RecipeShare_splitBundle(const char *json, size_t len,
                               const char **recipe_out, size_t *recipe_len,
                               const char **film_out, size_t *film_len)
{
    const char *r_ptr = 0, *f_ptr = 0;
    size_t r_len = 0, f_len = 0;
    int saw_v = 0;

    if (!json || !len || !recipe_out || !recipe_len || !film_out || !film_len)
        return 0;
    *recipe_out = 0;
    *recipe_len = 0;
    *film_out = 0;
    *film_len = 0;

    size_t pos = skip_ws(json, len, 0);
    if (pos >= len || json[pos] != '{')
        return 0;
    ++pos;
    pos = skip_ws(json, len, pos);
    if (pos >= len || json[pos] == '}')
        return 0;

    for (;;) {
        size_t key_end;
        if (!scan_string(json, len, pos, &key_end))
            return 0;
        const char *key = json + pos + 1;
        size_t key_len = key_end - pos - 2;

        pos = skip_ws(json, len, key_end);
        if (pos >= len || json[pos] != ':')
            return 0;
        pos = skip_ws(json, len, pos + 1);
        if (pos >= len)
            return 0;

        size_t val_end;
        if (key_len == 6 && !memcmp(key, "recipe", 6)) {
            if (r_ptr || !scan_object(json, len, pos, &val_end))
                return 0;
            r_ptr = json + pos;
            r_len = val_end - pos;
        } else if (key_len == 4 && !memcmp(key, "film", 4)) {
            if (f_ptr || !scan_object(json, len, pos, &val_end))
                return 0;
            f_ptr = json + pos;
            f_len = val_end - pos;
        } else if (key_len == 1 && key[0] == 'v') {
            if (saw_v || !scan_value(json, len, pos, &val_end))
                return 0;
            if (val_end - pos != 1 || json[pos] != '1')
                return 0;
            saw_v = 1;
        } else {
            if (!scan_value(json, len, pos, &val_end))
                return 0;
        }

        pos = skip_ws(json, len, val_end);
        if (pos >= len)
            return 0;
        if (json[pos] == '}') {
            pos = skip_ws(json, len, pos + 1);
            if (pos != len)
                return 0;
            break;
        }
        if (json[pos] != ',')
            return 0;
        pos = skip_ws(json, len, pos + 1);
    }

    if (!r_ptr || !f_ptr)
        return 0;
    *recipe_out = r_ptr;
    *recipe_len = r_len;
    *film_out = f_ptr;
    *film_len = f_len;
    return 1;
}

static int append_raw(char *dst, size_t cap, size_t *len, const char *src, size_t n)
{
    if (*len + n >= cap)
        return 0;
    memcpy(dst + *len, src, n);
    *len += n;
    return 1;
}

static int append_minified_object(char *dst, size_t cap, size_t *len,
                                  const char *src, size_t src_len)
{
    size_t start = skip_ws(src, src_len, 0);
    size_t end = src_len;
    while (end > start &&
           (src[end - 1] == ' ' || src[end - 1] == '\t' ||
            src[end - 1] == '\r' || src[end - 1] == '\n'))
        --end;
    if (start >= end || src[start] != '{' || src[end - 1] != '}')
        return 0;

    int quoted = 0, escaped = 0;
    for (size_t i = start; i < end; ++i) {
        char c = src[i];
        if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n'))
            continue;
        if (*len + 1 >= cap)
            return 0;
        dst[(*len)++] = c;
        if (escaped) escaped = 0;
        else if (quoted && c == '\\') escaped = 1;
        else if (c == '"') quoted = !quoted;
    }
    return !quoted && !escaped;
}

/* Direct heatshrink(w=9, l=4) encoder reading straight from `src`, keeping
 * stack usage tiny and .bss zero. Wire-exact with repos/heatshrink decoder. */
struct bit_writer {
    uint8_t *out;
    size_t cap;
    size_t len;
    uint8_t cur;
    uint8_t mask;
};

static int bw_put_bits(struct bit_writer *bw, unsigned int count, unsigned int val)
{
    for (unsigned int i = count; i-- > 0; ) {
        if ((val >> i) & 1u)
            bw->cur |= bw->mask;
        bw->mask >>= 1;
        if (!bw->mask) {
            if (bw->len >= bw->cap)
                return 0;
            bw->out[bw->len++] = bw->cur;
            bw->cur = 0;
            bw->mask = 0x80u;
        }
    }
    return 1;
}

static int bw_flush(struct bit_writer *bw)
{
    if (bw->mask != 0x80u) {
        if (bw->len >= bw->cap)
            return 0;
        bw->out[bw->len++] = bw->cur;
        bw->cur = 0;
        bw->mask = 0x80u;
    }
    return 1;
}

static int heatshrink_compress_w9l4(const uint8_t *src, size_t src_len,
                                    uint8_t *out, size_t out_cap, size_t *out_len)
{
    enum { WINDOW = 1u << 9, LOOKAHEAD = 1u << 4, BREAK_EVEN = 1u };
    struct bit_writer bw = {out, out_cap, 0, 0, 0x80u};
    size_t pos = 0;

    while (pos < src_len) {
        size_t start = pos > WINDOW ? pos - WINDOW : 0;
        size_t max_len = src_len - pos;
        if (max_len > LOOKAHEAD)
            max_len = LOOKAHEAD;

        size_t best_len = 0;
        size_t best_dist = 0;
        if (max_len > BREAK_EVEN) {
            for (size_t cand = pos; cand-- > start; ) {
                if (src[cand + best_len] != src[pos + best_len])
                    continue;
                size_t m = 0;
                while (m < max_len && src[cand + m] == src[pos + m])
                    ++m;
                if (m > best_len) {
                    best_len = m;
                    best_dist = pos - cand;
                    if (best_len == max_len)
                        break;
                }
            }
        }

        if (best_len > BREAK_EVEN) {
            if (!bw_put_bits(&bw, 1, 0u) ||
                !bw_put_bits(&bw, 9, (unsigned int)(best_dist - 1u)) ||
                !bw_put_bits(&bw, 4, (unsigned int)(best_len - 1u)))
                return 0;
            pos += best_len;
        } else {
            if (!bw_put_bits(&bw, 1, 1u) ||
                !bw_put_bits(&bw, 8, src[pos]))
                return 0;
            ++pos;
        }
    }

    if (!bw_flush(&bw))
        return 0;
    *out_len = bw.len;
    return 1;
}

static size_t b64url_encode(char *out, const uint8_t *data, size_t size)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char *p = out;
    uint32_t value = 0;
    unsigned int bits = 0;
    while (size--) {
        value = (value << 8) | *data++;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            *p++ = digits[(value >> bits) & 63u];
        }
    }
    if (bits)
        *p++ = digits[(value << (6u - bits)) & 63u];
    *p = 0;
    return (size_t)(p - out);
}

int FM_RecipeShare_encodeBundle(const char *recipe_json, size_t recipe_len,
                                const char *film_json, size_t film_len,
                                char *url_out, size_t url_cap,
                                char *scratch_json, size_t scratch_cap,
                                uint8_t *scratch_comp, size_t comp_cap)
{
    static const char head[] = "{\"v\":1,\"recipe\":";
    static const char mid[] = ",\"film\":";
    static const char prefix[] = FM_RECIPE_SHARE_BUNDLE_URL_PREFIX;
    const size_t prefix_len = sizeof(prefix) - 1;
    size_t json_len = 0;
    size_t max_comp = comp_cap < FM_RECIPE_SHARE_MAX_COMPRESSED
                          ? comp_cap
                          : FM_RECIPE_SHARE_MAX_COMPRESSED;
    size_t comp_len = 0;

    if (!recipe_json || !recipe_len || !film_json || !film_len ||
        !url_out || url_cap <= prefix_len + 1 ||
        !scratch_json || scratch_cap < 32 ||
        !scratch_comp || !max_comp)
        return -1;

    if (!append_raw(scratch_json, scratch_cap, &json_len, head, sizeof(head) - 1) ||
        !append_minified_object(scratch_json, scratch_cap, &json_len, recipe_json, recipe_len) ||
        !append_raw(scratch_json, scratch_cap, &json_len, mid, sizeof(mid) - 1) ||
        !append_minified_object(scratch_json, scratch_cap, &json_len, film_json, film_len) ||
        !append_raw(scratch_json, scratch_cap, &json_len, "}", 1))
        return -1;
    scratch_json[json_len] = 0;

    if (!heatshrink_compress_w9l4((const uint8_t *)scratch_json, json_len,
                                  scratch_comp, max_comp, &comp_len))
        return -1;

    size_t b64_len = (comp_len * 4u + 2u) / 3u;
    size_t total_len = prefix_len + b64_len;
    if (total_len > FM_RECIPE_SHARE_MAX_URL_CHARS || total_len >= url_cap)
        return -1;

    memcpy(url_out, prefix, prefix_len);
    size_t actual_b64 = b64url_encode(url_out + prefix_len, scratch_comp, comp_len);
    return (int)(prefix_len + actual_b64);
}
