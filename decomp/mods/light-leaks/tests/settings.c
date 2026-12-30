/* Exercise the selected production codec with the real JSON parser/writer. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../settings.h"

/* No settings worker is started by this codec check. */
int x70_settings_start(struct x70_settings_file *file, int period)
{
    assert(file == &light_leaks_settings && period == 300);
    return 0;
}

static void accept(const char *text, int level, int color, int expired, int random,
                   const char *saved)
{
    assert(light_leaks_settings.decode(text, (int)strlen(text)) == 1);
    assert(light_leaks_level == level && light_leaks_color == color);
    assert(light_leaks_expired == expired && light_leaks_random == random);
    char output[96];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(light_leaks_settings.encode(&writer) == 0);
    assert(x70_json_finish(&writer) == (int)strlen(saved));
    assert(strcmp(output, saved) == 0);
}

static void reject(const char *text)
{
    int level = light_leaks_level, color = light_leaks_color;
    int expired = light_leaks_expired, random = light_leaks_random;
    assert(light_leaks_settings.decode(text, (int)strlen(text)) == -22);
    assert(light_leaks_level == level && light_leaks_color == color);
    assert(light_leaks_expired == expired && light_leaks_random == random);
}

static void reject_state(volatile int *value, int invalid)
{
    int saved = *value;
    char output[96];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    *value = invalid;
    assert(light_leaks_settings.encode(&writer) == -1);
    assert(writer.length == 0);
    *value = saved;
}

#if FM_FILM_EFFECTS_ONE_ROW
static void check_one_row(void)
{
    assert(strcmp(light_leaks_settings.section, "light_leaks") == 0);
    accept("{\"value\":0}", 0, 0, 0, 1, "{\"value\":0}");
    for (int value = 1; value < ONE_ROW_CHOICES; ++value) {
        char text[32];
        snprintf(text, sizeof text, "{\"value\":%d}", value);
        accept(text, 1 + (value - 1) / 3, (value - 1) % 3, 0, 1, text);
    }
    reject("{\"value\":7}");
    reject("{\"value\":-1}");
    reject("{\"value\":\"off\"}");
    reject("{}");
}
#endif

int main(void)
{
#if FM_FILM_EFFECTS_ONE_ROW
    check_one_row();
    return 0;
#endif
    assert(strcmp(light_leaks_settings.section, "light-leaks") == 0);
    assert(light_leaks_settings.buffer_size == 96);
    accept("{}", 0, 0, 0, 1, "{}");
    accept("{\"expired\":\"on\",\"color\":\"rainbow\",\"leaks\":\"strong\"}",
           2, 2, 1, 1,
           "{\"leaks\":\"strong\",\"color\":\"rainbow\",\"expired\":\"on\"}");
    static const char *const invalid[] = {
        "", "[]", "null", "{", "{} {}", "{\"leaks\":\"off\",}",
        "{\"leaks\":1}", "{\"color\":null}", "{\"expired\":true}",
        "{\"leaks\":\"unknown\"}", "{\"color\":\"blue\"}", "{\"expired\":\"yes\"}",
        "{\"other\":\"off\"}", "{\"leaks\":\"off\",\"leaks\":\"strong\"}",
        "{\"leaks\":\"strong\",\"expired\":\"bad\"}",
        "{\"leaks\":\"off\\u0000junk\"}"
    };
    for (unsigned int i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        reject(invalid[i]);

    /* The words of the kernels with the random model load on every body. */
    accept("{\"leaks\":\"low\"}", 1, 0, 0, 1, "{\"leaks\":\"subtle\"}");
    accept("{\"leaks\":\"high\"}", 2, 0, 0, 1, "{\"leaks\":\"strong\"}");
    reject("{\"random\":false}");
    reject("{\"leaks\":\"low\",\"random\":\"bad\"}");
    accept("{\"random\":\"off\"}", 0, 0, 0, 0, "{\"random\":\"off\"}");
    accept("{}", 0, 0, 0, 1, "{}"); /* Missing RANDOM resets a prior OFF. */
    accept("{\"random\":\"on\"}", 0, 0, 0, 1, "{}");
#if X70_LEAK_RANDOM_MODEL
    static const char *const levels[] = {"off", "subtle", "strong", "mid"};
    accept("{\"random\":\"off\",\"expired\":\"on\",\"color\":\"red\",\"leaks\":\"mid\"}",
           3, 1, 1, 0, "{\"leaks\":\"mid\",\"color\":\"red\",\"expired\":\"on\",\"random\":\"off\"}");
#else
    static const char *const levels[] = {"off", "subtle", "strong"};
    reject("{\"leaks\":\"mid\"}");
#endif
    for (unsigned int i = 0; i < sizeof levels / sizeof levels[0]; ++i) {
        char input[64], saved[64];
        snprintf(input, sizeof input, "{\"leaks\":\"%s\"}", levels[i]);
        if (i)
            snprintf(saved, sizeof saved, "{\"leaks\":\"%s\"}", levels[i]);
        else
            strcpy(saved, "{}");
        accept(input, (int)i, 0, 0, 1, saved);
    }
    accept("{\"color\":\"red\"}", 0, 1, 0, 1, "{\"color\":\"red\"}");
    accept("{\"color\":\"warm\",\"expired\":\"off\",\"leaks\":\"off\"}", 0, 0, 0, 1, "{}");
    reject_state(&light_leaks_level, -1);
    reject_state(&light_leaks_level, (int)(sizeof levels / sizeof levels[0]));
    reject_state(&light_leaks_color, -1);
    reject_state(&light_leaks_color, 3);
    reject_state(&light_leaks_expired, -1);
    reject_state(&light_leaks_expired, 2);
    reject_state(&light_leaks_random, -1);
    reject_state(&light_leaks_random, 2);
    char small[1];
    struct x70_json_writer writer = X70_JSON_WRITER(small, sizeof small);
    assert(light_leaks_settings.encode(&writer) == -28);
    return 0;
}
