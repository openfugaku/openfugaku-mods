/* Software-timer paths use general registers on Cortex-A7. */
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC target("general-regs-only")
#endif

/* Schema-defined shareable films; processor overlays resolve before defaults. */
#include <string.h>
#include "film_sims.h"
#include "fm_film_document.h"
#include "x70_json.h"
#include "../settings/generated/film.h"

enum { E_VALUE = -2, E_BASE = -3, E_ICON = -4, E_NAME = -5, E_CURVE = -6 };

_Static_assert(FM_FILM_FIRST == FILM_USER_FIRST && FM_FILM_LAST == FILM_USER_LAST &&
               FM_FILM_FILE_NAME == FILM_FILE_NAME_MAX && FM_FILM_DOCUMENT_BYTES == FILM_TEXT_SIZE, "film file limits");

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static int key_is(const char *key, int n, const char *name)
{
    int i = 0;
    for (; i < n; i++)
        if (!name[i] || lower(key[i]) != name[i])
            return 0;
    return name[i] == 0;
}

static int slug_is(const char *value, int n, const char *slug)
{
    return key_is(value, n, slug);
}

/* Copy sources: the first FILM_SOURCE_COUNT film_icon_names entries, which
 * have recipes in film_sources. */
static int find_slug(const char *value, int n, int count)
{
    int i;
    for (i = 0; i < count; i++)
        if (slug_is(value, n, film_icon_names[i].name))
            return i;
    return -1;
}

/* icon= takes the last entry with the slug (each slug is listed once). */
static int find_icon(const char *value, int n)
{
    int i;
    for (i = FILM_ICON_NAMES - 1; i >= 0; i--)
        if (slug_is(value, n, film_icon_names[i].name))
            return i;
    return -1;
}

/* Card film text icons are stored as text: followed by one to four ASCII
 * letters. Preserve their case for the editor's save path. */
static int icon_letters(char out[5], const char *value)
{
    int i, length = (int)strlen(value) - 5;
    if (strncmp(value, "text:", 5) || length < 1 || length > 4)
        return 0;
    for (i = 0; i < length; ++i) {
        const unsigned char c = (unsigned char)value[5 + i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
            return 0;
        out[i] = (char)c;
    }
    out[length] = 0;
    return 1;
}


static int schema_check(const char *text,int length)
{ static settings_film_t value X70_JSON_FILE_BUFFER(film_checked);return json_parse_settings_film_with_len(text,length,&value)?-22:0; }
static char effective[FILM_TEXT_SIZE] X70_JSON_FILE_BUFFER(film_effective);
static void encode(unsigned short *out,const char *text,int n){int i;for(i=0;i<n;i++)out[i]=(unsigned char)text[i];out[n]=0;}
static const unsigned char standard_widths[] = {2, 2, 3, 4, 5, 5, 5, 6, 6};

static int usable_curve(const int32_t *widths, unsigned int width_count, const int32_t *points,
                        unsigned int point_count)
{
    unsigned int i;
    if (width_count != sizeof standard_widths || point_count != 28) return 0;
    for (i = 0; i < sizeof standard_widths; ++i)
        if (widths[i] != standard_widths[i]) return 0;
    for (i = 0; i < 28; ++i)
        if (points[i] < 0 || points[i] > 16383 || (i && points[i] < points[i - 1])) return 0;
    return 1;
}

#ifdef FM_FILM_RGB_CURVES
/* All three curves on the stage's own widths and rising, or the film keeps combined. */
static void keep_channel_curves(const settings_film_t *value, struct film_user *film)
{
    film->rgb = 0;
#define USABLE(curve) usable_curve((curve).widths.items, (curve).widths.n, (curve).points.items, (curve).points.n)
    if (!USABLE(value->tone_curve.red) || !USABLE(value->tone_curve.green) || !USABLE(value->tone_curve.blue)) return;
#undef USABLE
    film->rgb = 1;
    memcpy(film->recipe.segments, standard_widths, sizeof standard_widths);
    for (int i = 0; i < 28; ++i) {
        film->recipe.points[i] = (unsigned short)value->tone_curve.red.points.items[i];
        film->points_g[i] = (unsigned short)value->tone_curve.green.points.items[i];
        film->points_b[i] = (unsigned short)value->tone_curve.blue.points.items[i];
    }
}
#endif

static int parse_still(const settings_film_t *value, struct FM_FilmStillRecipe *still)
{
    if (!still)
        return value->mode == SETTINGS_FILM_MODE_RESIDUAL ? 0 : E_VALUE;

    still->mode = FM_FILM_STILL_RESIDUAL;
    still->channels = 0;
    if (value->mode == SETTINGS_FILM_MODE_HARDWARE)
        still->mode = FM_FILM_STILL_HARDWARE;
    if (value->mode == SETTINGS_FILM_MODE_STILL_N)
        still->mode = FM_FILM_STILL_NEUTRAL;
    if (still->mode == FM_FILM_STILL_RESIDUAL)
        return 0;
    if (still->mode == FM_FILM_STILL_HARDWARE &&
        !value->tone_curve.red.points.n && !value->tone_curve.green.points.n &&
        !value->tone_curve.blue.points.n && !value->tone_curve.red.widths.n &&
        !value->tone_curve.green.widths.n && !value->tone_curve.blue.widths.n)
        return 0;

    const struct {
        unsigned int width_count, point_count;
        const int32_t *widths, *points;
    } curves[] = {
        {value->tone_curve.red.widths.n, value->tone_curve.red.points.n,
         value->tone_curve.red.widths.items, value->tone_curve.red.points.items},
        {value->tone_curve.green.widths.n, value->tone_curve.green.points.n,
         value->tone_curve.green.widths.items, value->tone_curve.green.points.items},
        {value->tone_curve.blue.widths.n, value->tone_curve.blue.points.n,
         value->tone_curve.blue.widths.items, value->tone_curve.blue.points.items},
    };
    unsigned int channel, i;
    if (value->matrix.n != 9)
        return E_VALUE;
    for (channel = 0; channel < 3; ++channel) {
        if (!usable_curve(curves[channel].widths, curves[channel].width_count,
                          curves[channel].points, curves[channel].point_count))
            return E_CURVE;
        for (i = 0; i < 28; ++i)
            still->points[channel][i] = (unsigned short)curves[channel].points[i];
    }
    still->channels = 1;
    return 0;
}

static int parse(struct film_user *film,const char *text,int length,
                 struct FM_FilmStillRecipe *still, struct FM_FilmLiveRecipe *live)
{
    static settings_film_t v X70_JSON_FILE_BUFFER(film_resolved);static struct film_user candidate;int n,source,i,line=0,start=0,space=-1,total=0;
    if(length<=0||length>=FILM_TEXT_SIZE-1)return -2;
    /* -16 is a busy JSON lock held by another task, not a malformed file:
     * propagate it so callers retry instead of rejecting the film. */
    int check=x70_json_file_check(text,length,schema_check);
    if(check==-16)return -16;
    if(check<0)return -2;
    n=x70_json_resolve(text,length,X70_SETTINGS_PROCESSOR,effective,sizeof effective);
    if(n==-16)return -16;
    if(n<0||json_parse_settings_film_with_len(effective,n,&v))return -2;
    int result = parse_still(&v, still);
    if (result) return result;
    source=find_slug(v.base,(int)strlen(v.base),FILM_SOURCE_COUNT);if(source<0)return -3;
    candidate=*film;candidate.recipe=film_sources[source];candidate.line_count=0;
#ifdef FM_FILM_BASE_METADATA
    candidate.base=(unsigned int)source;
#endif
    const char *identities[] = {v.tool_sources.tone_curve, v.tool_sources.color_mix,
        v.tool_sources.color, v.tool_sources.saturation_by_tone, v.tool_sources.channels};
    for (i = 0; i < (int)(sizeof identities / sizeof *identities); ++i) {
        candidate.tool_sources[i] = FM_FilmDocument_toolId(identities[i]);
        if (identities[i][0] && !candidate.tool_sources[i]) return -2;
    }
    candidate.after_color=v.position==SETTINGS_FILM_POSITION_AFTER_COLOR;
    strcpy(candidate.name,v.name);strcpy(candidate.author,v.author);
    source=find_icon(v.icon,(int)strlen(v.icon));
    candidate.icon_letters[0] = 0;
    if (source < 0 && icon_letters(candidate.icon_letters, v.icon)) {
        candidate.icon_picker = film_custom_icons[0];
        candidate.icon_q = film_custom_icons[1];
    } else {
        if(source<0&&strcmp(v.icon,"custom"))return -4;
        candidate.icon_picker=source<0?film_custom_icons[0]:film_icon_names[source].picker;
        candidate.icon_q=source<0?film_custom_icons[1]:film_icon_names[source].q;
    }
#define COPY(field,member,count) if(v.field.n){if(v.field.n!=count)return -2;for(i=0;i<count;i++)candidate.recipe.member[i]=v.field.items[i];}
    COPY(matrix,matrix,9) COPY(chroma,chroma,4) COPY(luma.bounds,bounds,4) COPY(luma.shift,corrections,5) COPY(luma.gain,gains,5)
    COPY(tone_curve.combined.widths,segments,9) COPY(tone_curve.combined.points,points,28)
#undef COPY
#ifdef FM_FILM_AUTHORED_METADATA
    candidate.authored_groups =
        (v.tone_curve.combined.points.n ? FILM_AUTHORED_CURVE : 0u) |
        (v.matrix.n ? FILM_AUTHORED_MATRIX : 0u) |
        (v.chroma.n ? FILM_AUTHORED_CHROMA : 0u) |
        ((v.luma.bounds.n || v.luma.shift.n || v.luma.gain.n) ? FILM_AUTHORED_LUMA : 0u);
#endif
    for(i=0;i<9;i++)total+=1<<candidate.recipe.segments[i];if(total!=256)return -6;
    for(i=1;i<4;i++)if(candidate.recipe.bounds[i]<candidate.recipe.bounds[i-1])return -2;
    if(v.tone_curve.combined.table[0]){source=find_slug(v.tone_curve.combined.table,(int)strlen(v.tone_curve.combined.table),FILM_SOURCE_COUNT);if(source<0)return -2;candidate.recipe.gain_source=film_sources[source].gain_source;}
    if ((!still || !still->channels) &&
        (v.tone_curve.red.points.n || v.tone_curve.green.points.n || v.tone_curve.blue.points.n) &&
        !v.tone_curve.combined.points.n)
        return E_CURVE;
    /* Outside a prepared still (parse_still) red/green/blue are for bodies with a curve for each channel, and
     * validated and ignored on others, which use combined. preview.matrix is validated and ignored. */
#ifdef FM_FILM_RGB_CURVES
    if (!still || !still->channels) keep_channel_curves(&v, &candidate);
#endif
    if(v.preview.matrix.n&&v.preview.matrix.n!=9)return -2;
    /* Rich metadata is reread when saving; the camera panel is a three-line
     * ASCII preview. Wrapping/truncation never modifies the saved text.
     * Lines are plain Unicode, as stock descriptions: the stock text engine
     * draws them in the proportional help font (0xe100+byte selects its
     * fixed-pitch glyphs). Words wrap at FILM_DESCRIPTION_WIDTH, the stock
     * line width; a '\n' in the text starts a new line. */
    line=0;start=0;space=-1;
    for(i=0;v.description[i]&&line<3;i++){
        unsigned char c=(unsigned char)v.description[i];
        if(c=='\n'){candidate.lines[line++][start]=0;start=0;space=-1;continue;}
        if(c<32||(c&192)==128)continue;
        if(c>=128)c='?';
        if(c==' '&&start==0)continue;
        if(start==FILM_DESCRIPTION_WIDTH){
            int moved=space<0?0:start-space-1,j;
            if(c==' '){candidate.lines[line++][start]=0;start=0;space=-1;continue;}
            candidate.lines[line][space<0?start:space]=0;
            if(++line==3)break;
            for(j=0;j<moved;j++)candidate.lines[line][j]=candidate.lines[line-1][space+1+j];
            start=moved;space=-1;
        }
        if(c==' ')space=start;
        candidate.lines[line][start++]=c;
    }
    if(start&&line<3)candidate.lines[line++][start]=0;
    candidate.line_count=line;
    if(!candidate.line_count){encode(candidate.lines[0],candidate.file,(int)strlen(candidate.file));candidate.line_count=1;}
    if (v.live.matrix.n || v.live.red.n || v.live.green.n || v.live.blue.n)
        if (v.live.matrix.n != 9 || v.live.red.n != 28 || v.live.green.n != 28 || v.live.blue.n != 28)
            return -2;
    if (live) {
        live->present = v.live.matrix.n != 0;
        if (live->present) {
            for (i = 0; i < 9; ++i)
                live->matrix[i] = (short)v.live.matrix.items[i];
            for (i = 0; i < 28; ++i) {
                live->points[0][i] = (unsigned short)v.live.red.items[i];
                live->points[1][i] = (unsigned short)v.live.green.items[i];
                live->points[2][i] = (unsigned short)v.live.blue.items[i];
            }
        }
    }
    *film=candidate;return 0;
}

int FM_FilmDocument_parsePrepared(struct film_user *film, const char *text, int length,
                         struct FM_FilmStillRecipe *still, struct FM_FilmLiveRecipe *live)
{
    static volatile int locked;
    if (!x70_json_lock(&locked)) return -16;
    int result = parse(film, text, length, still, live);
    x70_json_unlock(&locked);
    return result;
}

int FM_FilmDocument_parse(struct film_user *film,const char *text,int length)
{
    return FM_FilmDocument_parsePrepared(film, text, length, 0, 0);
}

static const char *icon_name(const struct film_user *film)
{
    int i;
    if (film->icon_letters[0]) return film->icon_letters;
    for (i = 0; i < FILM_ICON_NAMES; i++)
        if (film_icon_names[i].picker == film->icon_picker)
            return film_icon_names[i].name;
    return "custom";
}

/* The whole file, newline padded to FILM_TEXT_SIZE (the stock open does not
 * truncate, so a shorter save must still cover an older, longer file). */
struct film_output {const settings_film_t *value,*base;};
static int emit_film(struct x70_json_writer *writer,void *context)
{const struct film_output *output=context;return json_emit_settings_film(output->value,output->base,writer);}
static int format(const struct film_user *film,const char *source,char *out,int size)
{
    static char encoded[FILM_TEXT_SIZE] X70_JSON_FILE_BUFFER(film_encoded);
    static settings_film_t value X70_JSON_FILE_BUFFER(film_saved),base X70_JSON_FILE_BUFFER(film_base);static struct film_user previous;const struct film_recipe *r=&film->recipe;int i,n,k=0,envelope=0;
    json_defaults_settings_film(&value);
    if(source&&source[0]){
        if(FM_FilmDocument_parse(&previous,source,(int)strlen(source))<0)return -2;
        /* The validated resolver strips dispatch keys from plain values. */
        {int start,size;envelope=x70_json_section(source,(int)strlen(source),"overrides",&start,&size);if(envelope<0)return -2;}
        n=x70_json_resolve(source,(int)strlen(source),X70_SETTINGS_PROCESSOR,encoded,sizeof encoded);
        if(n<0||json_parse_settings_film_with_len(encoded,n,&value))return -2;
    }
    value.position=film->after_color ? SETTINGS_FILM_POSITION_AFTER_COLOR : SETTINGS_FILM_POSITION_LAST;
    strcpy(value.name,film->name);strcpy(value.author,film->author);
    if (film->icon_letters[0]) {
        strcpy(value.icon, "text:");
        strcat(value.icon, film->icon_letters);
    } else strcpy(value.icon,icon_name(film));
    char *identities[] = {value.tool_sources.tone_curve, value.tool_sources.color_mix,
        value.tool_sources.color, value.tool_sources.saturation_by_tone, value.tool_sources.channels};
    for (i = 0; i < (int)(sizeof identities / sizeof *identities); ++i) {
        identities[i][0] = 0;
        if (film->tool_sources[i] &&
            !FM_FilmDocument_toolName(film->tool_sources[i], identities[i], sizeof value.tool_sources.color)) return -2;
    }
    if((!source||!source[0])){
        for(i=0;i<(int)film->line_count&&i<3;i++){int j;if(i)value.description[k++]='\n';for(j=0;j<FILM_LINE_MAX&&film->lines[i][j];j++)value.description[k++]=(char)film->lines[i][j];}value.description[k]=0;
    }
#define COPY(field,member,count) if((!source||!source[0]) || value.field.n || memcmp(r->member,previous.recipe.member,sizeof r->member)){value.field.n=count;for(i=0;i<count;i++)value.field.items[i]=r->member[i];}
    COPY(matrix,matrix,9) COPY(chroma,chroma,4) COPY(luma.bounds,bounds,4) COPY(luma.shift,corrections,5) COPY(luma.gain,gains,5)
    COPY(tone_curve.combined.widths,segments,9) COPY(tone_curve.combined.points,points,28)
#undef COPY
    if((!source||!source[0])||value.tone_curve.combined.table[0]||r->gain_source!=previous.recipe.gain_source)
    for(i=0;i<FILM_SOURCE_COUNT;i++)if(film_sources[i].gain_source==r->gain_source){strcpy(value.tone_curve.combined.table,film_icon_names[i].name);break;}
    if(size<FILM_TEXT_SIZE)return -2;
    if(envelope){
        struct film_output output={&value,&base};
        n=x70_json_inherited(source,(int)strlen(source),X70_SETTINGS_PROCESSOR,encoded,sizeof encoded);
        if(n<0||json_parse_settings_film_with_len(encoded,n,&base))return -2;
        n=x70_json_edit(source,X70_SETTINGS_PROCESSOR,emit_film,&output,encoded,sizeof encoded);
    }else n=json_write_settings_film(&value,encoded,sizeof encoded);if(n<0)return n;if(n>FILM_TEXT_SIZE-2)return -28;
    while(n<FILM_TEXT_SIZE-2)encoded[n++]='\n';encoded[n]=0;memcpy(out,encoded,(size_t)n+1);return n;
}

/* One task formats at a time. */
int FM_FilmDocument_format(const struct film_user *film,const char *source,char *out,int size)
{
    static volatile int locked;int result;
    if(!x70_json_lock(&locked))return -16;
    if(source&&strlen(source)>=FILM_TEXT_SIZE){x70_json_unlock(&locked);return -2;}
    result=format(film,source,out,size);x70_json_unlock(&locked);return result;
}

bool FM_FilmDocument_same(const struct film_user *a, const struct film_user *b)
{
    return !strcmp(a->file, b->file) && !strcmp(a->name, b->name) &&
        !memcmp(&a->recipe, &b->recipe, sizeof a->recipe);
}
