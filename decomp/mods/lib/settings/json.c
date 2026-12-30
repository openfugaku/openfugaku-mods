/* Schema codecs and settings document operations over the shared JSON codec. */
#include "x70_json_builtins.h"
#ifdef SETTINGS_BORROWED_MEMORY
/* The mod region has no room to keep what one document needs while it is read
 * or written: it comes from stock's heap for that time (lib.json, aarch64). */
#include "target/fm_settings_platform.h"
#endif

#ifdef A7_CARD_TARGET
#include "fm_settings_workspace.h"   /* per body: settings/xpp/workspace-pool or settings/xpp/workspace-static */
#else
#define DOCUMENT_TOKENS_PLACEMENT
#define DOCUMENT_BUFFER_PLACEMENT
#endif
/* A body's workspace header can keep the resolver out of the FPU's registers. */
#ifndef SETTINGS_INTEGER_ONLY_BEGIN
#define SETTINGS_INTEGER_ONLY_BEGIN
#define SETTINGS_INTEGER_ONLY_END
#endif
char x70_json_error_key[128];
int x70_json_error_offset;
static volatile int error_locked;
void x70_json_report(const char *key,int offset)
{
    int i;if(__sync_lock_test_and_set(&error_locked,1))return;
    for(i=0;i<127&&key[i];i++)x70_json_error_key[i]=key[i];
    x70_json_error_key[i]=0;x70_json_error_offset=offset;__sync_lock_release(&error_locked);
}

int x70_json_parse(struct x70_json *doc, const char *text, int length,
                   jsmntok_t *tokens, int capacity)
{
    return FM_JsonParse(doc, text, length, tokens, capacity, x70_json_report);
}

bool check_type(const parse_state_t *s,jsmntype_t type){int bad=s->current_token>=s->max_token_num||CURRENT_TOKEN(s).type!=type;if(bad)x70_json_report(s->current_key,s->current_token<s->max_token_num?CURRENT_TOKEN(s).start:0);return bad;}
bool current_string_is(const parse_state_t *s,const char *name){if(check_type(s,JSMN_STRING))return false;return FM_JsonStringEquals(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,name);}
/* Unavailable saved action names fall back to stock without retaining removed
 * catalog entries. Input for the generated custom-string hook is
 * the raw JSON string body; the ordinary string decoder retains enum escape
 * semantics and refuses embedded NUL, invalid UTF-8 and oversized names. */
bool x70_json_parse_action(const char *text,int length,x70_action_t *out,const char **error)
{
    char name[64];x70_action_t action;
    if(FM_JsonDecodeString(text,length,name,sizeof name)<0)goto fail;
    action=x70_action_from_name(name);
    *out=action;return false;
fail:if(error)*error="Unknown action";return true;
}
bool x70_json_parse_binding(const char *text,int length,fujimod_binding_t *out,const char **error)
{
    char name[64];fujimod_binding_t binding;
    if(FM_JsonDecodeString(text,length,name,sizeof name)<0)goto fail;
    binding=fujimod_binding_from_name(name);
    if(binding==FUJIMOD_BINDING_COUNT)binding=FUJIMOD_BINDING_STOCK;
    *out=binding;return false;
fail:if(error)*error="Unknown binding";return true;
}
static void field_error(const parse_state_t *s){x70_json_report(s->current_key,CURRENT_TOKEN(s).start);}
/* One value that is neither an object nor an array. */
static bool parse_scalar(parse_state_t *s,const struct x70_json_field *field,void *out)
{
    const unsigned int count=X70_JSON_COUNT(field);
    switch(X70_JSON_KIND(field)){
    case X70_JSON_STRING:
        /* No rest of a longer default stays behind the text. */
        if(!s->overlay)memset(out,0,count+1);
        return builtin_parse_string(s,out,!!(field->shape&X70_JSON_OPTION),count);
    case X70_JSON_ENUM:{
        const char *name=field->table;unsigned int value;
        if(check_type(s,JSMN_STRING))return true;
        for(value=1;*name&&!current_string_is(s,name);value++)name+=strlen(name)+1;
        if(!*name)goto error;
        memcpy(out,&value,count);s->current_token++;
        return false;
    }
    case X70_JSON_SIGNED:
    case X70_JSON_UNSIGNED:{
        const struct x70_json_range *range=field->table;int64_t value;
        if(X70_JSON_KIND(field)==X70_JSON_SIGNED?builtin_parse_signed(s,true,false,10,&value)
                                       :builtin_parse_unsigned(s,true,false,10,(uint64_t *)&value))return true;
        /* An unsigned value above INT64_MAX reads as negative, below any minimum. */
        if(range&&(value<range->minimum||value>range->maximum)){s->current_token--;goto error;}
        memcpy(out,&value,count);
        return false;
    }
    case X70_JSON_NUMBER:{
        const double *range=field->table,*value=out;
        if(builtin_parse_double(s,out))return true;
        if(*value<range[0]||*value>range[1]){s->current_token--;goto error;}
        return false;
    }
    case X70_JSON_BOOLEAN:
        return builtin_parse_bool(s,out);
    default:
        if(builtin_check_current_string(s,1,63))return true;
        if(X70_JSON_KIND(field)==X70_JSON_ACTION?x70_json_parse_action(CURRENT_STRING(s),CURRENT_STRING_LENGTH(s),out,0)
                                       :x70_json_parse_binding(CURRENT_STRING(s),CURRENT_STRING_LENGTH(s),out,0))goto error;
        s->current_token++;
        return false;
    }
error:
    field_error(s);return true;
}
/* Objects take known members only, each at most once; errors name the key and
 * offset of the wrong value. Open objects and arrays are kept in levels, not
 * in recursive calls: this runs on small task stacks. */
bool x70_json_parse_fields(parse_state_t *s,bool overlay,const struct x70_json_field *field,void *out)
{
    struct {
        const struct x70_json_field *field;char *out;unsigned short left,start;
        uint32_t seen[2];   /* members met so far; words, as a 64-bit shift calls a compiler helper */
    } levels[X70_JSON_FIELD_LEVELS],*top=0;
    char *value=out;
    s->overlay=overlay;
    for(;;){
        if(X70_JSON_KIND(field)>X70_JSON_ARRAY){
            if(parse_scalar(s,field,value))return true;
        }else{
            if(check_type(s,X70_JSON_KIND(field)==X70_JSON_OBJECT?JSMN_OBJECT:JSMN_ARRAY))return true;
            top=top?top+1:levels;top->field=field;top->out=value;top->seen[0]=top->seen[1]=0;
            top->start=s->current_token;top->left=CURRENT_TOKEN(s).size;
            if(X70_JSON_KIND(field)==X70_JSON_ARRAY){
                if(top->left>X70_JSON_COUNT(field))goto error;
                *(uint64_t *)value=top->left;
                top->out+=((const struct x70_json_array *)field->table)->item.offset;
            }
            s->current_token++;
        }
    next:
        for(;;){
            field=top->field;
            s->current_key=field->name?field->name:top[-1].field->name;    /* an array's items have its key */
            if(top->left)break;
            if(X70_JSON_KIND(field)==X70_JSON_OBJECT){
                const struct x70_json_field *member=field->table;unsigned int i;
                for(i=0;i<X70_JSON_COUNT(field);i++)if((member[i].shape&X70_JSON_REQUIRED)&&!(top->seen[i/32]>>i%32&1)){s->current_token=top->start;goto error;}
            }
            if(top--==levels)return false;
        }
        top->left--;
        if(X70_JSON_KIND(field)==X70_JSON_OBJECT){
            const struct x70_json_field *member=field->table;unsigned int i;
            if(CURRENT_TOKEN(s).size!=1)goto error;
            for(i=0;i<X70_JSON_COUNT(field)&&!current_string_is(s,member[i].name);i++);
            if(i==X70_JSON_COUNT(field)&&(field->shape&X70_JSON_OPTION)){s->current_token++;builtin_skip(s);goto next;}
            if(i==X70_JSON_COUNT(field)||top->seen[i/32]>>i%32&1)goto error;
            top->seen[i/32]|=UINT32_C(1)<<i%32;field=&member[i];
            value=top->out+field->offset;s->current_key=field->name;s->current_token++;
        }else{
            const struct x70_json_array *array=field->table;
            field=&array->item;value=top->out;top->out+=array->stride;
            if(array->defaults&&!overlay)memcpy(value,array->defaults,array->stride);
        }
    }
error:
    field_error(s);return true;
}
/* Fields equal to base are omitted; an unnamed action refuses the write. */
int x70_json_emit_action_fields(struct x70_json_writer *w,const void *value,const void *base,const struct x70_json_field *fields,unsigned int count)
{
    const unsigned char *v=value,*b=base;unsigned int f;int first=1;
    x70_json_text(w,"{");
    for(f=0;f<count;f++){
        x70_action_t action=*(const x70_action_t *)(v+fields[f].offset);
        if(action==*(const x70_action_t *)(b+fields[f].offset))continue;
        if(!first)x70_json_text(w,",");first=0;
        x70_json_quote(w,fields[f].name,64);x70_json_text(w,":");
        if(!x70_action_name(action))return -22;
        x70_json_quote(w,x70_action_name(action),64);
    }
    x70_json_text(w,"}");return 0;
}
bool builtin_check_current_string(parse_state_t *s,int min,int max){int n;if(check_type(s,JSMN_STRING))return true;n=FM_JsonDecodeString(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,0,0);return n<min||n>max;}
bool builtin_parse_string(parse_state_t *s,char *out,int min,int max){if(builtin_check_current_string(s,min,max)||FM_JsonDecodeString(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,out,max+1)<0)return true;s->current_token++;return false;}
bool builtin_parse_bool(parse_state_t *s,bool *out){if(check_type(s,JSMN_PRIMITIVE))return true;if(FM_JsonIsLiteral(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,"true"))*out=true;else if(FM_JsonIsLiteral(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,"false"))*out=false;else return true;s->current_token++;return false;}
bool builtin_parse_unsigned(parse_state_t *s,bool num,bool str,int radix,uint64_t *out){(void)str;(void)radix;if(!num||check_type(s,JSMN_PRIMITIVE)||FM_JsonIntegerMagnitude(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,0,out))return true;s->current_token++;return false;}
bool builtin_parse_signed(parse_state_t *s,bool num,bool str,int radix,int64_t *out){uint64_t v;int neg;const char *p;(void)str;(void)radix;if(!num||check_type(s,JSMN_PRIMITIVE))return true;p=s->json_string+CURRENT_TOKEN(s).start;neg=*p=='-';if(FM_JsonIntegerMagnitude(p,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,neg,&v)||(!neg&&v>INT64_MAX))return true;*out=neg?(int64_t)(UINT64_C(0)-v):(int64_t)v;s->current_token++;return false;}
bool builtin_skip(parse_state_t *s){struct x70_json d={0};d.text=s->json_string;d.count=(int)s->max_token_num;d.tokens=s->tokens;if(s->current_token>=s->max_token_num)return true;s->current_token=x70_json_next(&d,(int)s->current_token);return false;}
bool builtin_parse_json_string(parse_state_t *s,jsmntok_t *tokens,uint64_t cap,const char *json,size_t len){struct x70_json d;if(len>INT32_MAX||x70_json_parse(&d,json,(int)len,tokens,(int)cap))return true;s->json_string=json;s->tokens=tokens;s->current_token=0;s->max_token_num=d.count;s->current_key="root";s->inhibit_errors=false;s->overlay=false;return false;}
bool builtin_parse_double(parse_state_t *s,double *out)
{
    const char *p;int i=0,n,negative,exponent=0,fraction=0,exp_negative=0;double v=0;
    union {double d;uint64_t u;} bits;
    if(check_type(s,JSMN_PRIMITIVE))return true;
    p=s->json_string+CURRENT_TOKEN(s).start;n=CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start;
    if(!FM_JsonIsNumber(p,n))return true;
    negative=p[i]=='-';i+=negative;
    for(;i<n&&p[i]!='e'&&p[i]!='E';i++){if(p[i]=='.'){fraction=1;continue;}v=v*10+(p[i]-'0');if(fraction)exponent--;}
    if(i<n){int e=0;i++;if(i<n&&(p[i]=='+'||p[i]=='-'))exp_negative=p[i++]=='-';for(;i<n;i++){if(e>308)return true;e=e*10+p[i]-'0';}exponent+=exp_negative?-e:e;}
    if(exponent>308||exponent< -308)return true;
    while(exponent>0){v*=10;exponent--;}while(exponent<0){v/=10;exponent++;}
    if(negative)v=-v;bits.d=v;if((bits.u>>52&2047)==2047)return true;
    *out=v;s->current_token++;return false;
}
/* Overlay objects by name, never by field order. Unselected processor data is
 * left in the source document; this produces a temporary effective document. */
static void merge(struct x70_json_writer *w,const struct x70_json *d,int a,int b,int depth);
/* A verified key token copied as its own JSON text, quotes and escapes included. */
static void member_key(struct x70_json_writer *w,const struct x70_json *d,int t,int *first)
{
    const jsmntok_t *key=&d->tokens[t];
    if(!*first)x70_json_text(w,",");*first=0;x70_json_raw(w,d->text+key->start-1,key->end-key->start+2);x70_json_text(w,":");
}
/* Recursion holds no key buffer: each level runs on the caller's task stack (the
 * stock timer task for card loads), so keys are matched and copied as tokens. */
static void merge(struct x70_json_writer *w,const struct x70_json *d,int a,int b,int depth)
{
    int t,i,first=1;
    if(depth>X70_JSON_DEPTH){w->error=1;return;}
    if(a<0||b<0||d->tokens[a].type!=JSMN_OBJECT||d->tokens[b].type!=JSMN_OBJECT){int v=b<0?a:b;jsmntok_t *token=&d->tokens[v];int quote=token->type==JSMN_STRING;x70_json_raw(w,d->text+token->start-quote,token->end-token->start+2*quote);return;}
    x70_json_text(w,"{");t=a+1;
    for(i=0;i<d->tokens[a].size;i++){
        if(d->tokens[t].type!=JSMN_STRING){w->error=1;return;}
        member_key(w,d,t,&first);merge(w,d,t+1,FM_JsonFindKey(d,b,t),depth+1);t=x70_json_next(d,t+1);
    }
    t=b+1;for(i=0;i<d->tokens[b].size;i++){
        if(FM_JsonFindKey(d,a,t)<0){member_key(w,d,t,&first);merge(w,d,t+1,-1,depth+1);}t=x70_json_next(d,t+1);
    }x70_json_text(w,"}");
}
/* Document helpers are serialized over one bounded workspace. Their
 * generated decode/emit callbacks have independent schema token storage.
 * Reentry refuses with -16 before touching the outer document. */
#ifdef SETTINGS_WORKSPACE_POOL
/* The token workspace and the layer buffer are one block of the graphics-pool reservation
 * (lib/memory/xp4/graphics), taken by the first document helper: the settings start runs only once
 * the reservation exists. A helper that cannot take it answers -16 like a busy workspace. */
struct document_workspace {
    jsmntok_t tokens[X70_JSON_TOKENS];
    /* These helpers hold document_locked throughout callbacks. A merged input
     * and a validation layer are never live at the same time. */
    char buffer[8192];
};
static struct document_workspace *document_workspace;
#define document_tokens (document_workspace->tokens)
#define document_buffer (document_workspace->buffer)
static int document_workspace_ready(void)
{
    if (!document_workspace) document_workspace = FM_SettingsWorkspace_take(sizeof *document_workspace);
    return document_workspace != 0;
}
#elif defined(SETTINGS_BORROWED_MEMORY)
/* Both belong to the one helper that holds document_locked, until its unlock:
 * the tokens from its lock, the layer buffer from its first use. A helper that
 * gets one of them refused, or whose decoder was, answers -16 like a busy
 * workspace, never as if the text were at fault. */
static jsmntok_t *document_tokens;
static bool document_tokens_kept;       /* x70_json_keepWorkspace */
static char *document_buffer;
static bool document_refused;
#else
static jsmntok_t document_tokens[X70_JSON_TOKENS] DOCUMENT_TOKENS_PLACEMENT;
/* These helpers hold document_locked throughout callbacks. A merged input
 * and a validation layer are never live at the same time. */
static char document_buffer[8192] DOCUMENT_BUFFER_PLACEMENT;
#endif
#define DOCUMENT_BUFFER_BYTES 8192
static volatile int document_locked;
#if defined(SETTINGS_WORKSPACE_POOL) || defined(SETTINGS_BORROWED_MEMORY)
static int document_lock(void);
#else
#define document_lock() x70_json_lock(&document_locked)
#endif
#ifdef SETTINGS_BORROWED_MEMORY
static int document_tokens_ready(void)
{
    if (!document_tokens) document_tokens = FM_SettingsPlatform_allocate(X70_JSON_TOKENS * sizeof *document_tokens);
    return document_tokens != 0;
}
static int document_buffer_ready(void)
{
    if (!document_buffer) document_buffer = FM_SettingsPlatform_allocate(DOCUMENT_BUFFER_BYTES);
    if (!document_buffer) document_refused = true;
    return document_buffer != 0;
}
static int decoded(int result)
{
    if (result == -16) document_refused = true;
    return result;
}
static int document_result(int result) { return document_refused ? -16 : result; }
static void document_unlock(void)
{
    if (document_buffer) FM_SettingsPlatform_release(document_buffer);
    document_buffer = 0;
    if (!document_tokens_kept && document_tokens) {
        FM_SettingsPlatform_release(document_tokens);
        document_tokens = 0;
    }
    x70_json_unlock(&document_locked);
}
#else
#define document_tokens_ready() 1
#define document_buffer_ready() 1
#define decoded(result) (result)
#define document_result(result) (result)
#define document_unlock() x70_json_unlock(&document_locked)
#endif
/* No token pointer escapes: callers keep offsets into their own text and
 * may run generated codecs or document helpers after releasing this lock. */
static int valid_section_path(const char *path,int length)
{
    int n;
    if(!path)return 0;
    for(n=0;n<length;++n){
        if(n==127||(path[n]=='.'&&(!n||path[n-1]=='.'||n+1==length)))return 0;
    }
    return 1;
}
/* path's token in a parsed object document: >= 0 present, -1 missing, -2 not an object chain. */
static int section_token(const struct x70_json *d,const char *path,int length)
{
    int token=0,n;char key[128];const char *cursor=path,*end=path+length;
    while(cursor<end){
        if(d->tokens[token].type!=JSMN_OBJECT){x70_json_report(path,d->tokens[token].start);return -2;}
        n=0;while(cursor<end&&*cursor!='.'){
            if(n==127){x70_json_report(path,d->tokens[token].start);return -2;}
            key[n++]=*cursor++;
        }
        if(!n){x70_json_report(path,d->tokens[token].start);return -2;}
        key[n]=0;
        if(cursor<end&&++cursor==end){x70_json_report(path,d->tokens[token].start);return -2;}
        token=x70_json_find(d,token,key);
        if(token<0)return -1;
    }
    return token;
}
static bool parse_object_document(struct x70_json *doc,const char *text,int length,const char *path)
{
    if(x70_json_parse(doc,text,length,document_tokens,X70_JSON_TOKENS))return false;
    if(doc->tokens[0].type==JSMN_OBJECT)return true;
    x70_json_report(path,0);
    return false;
}

int x70_json_section(const char *text,int length,const char *path,int *start,int *size)
{
    struct x70_json d;int token,result=-22;
    if(!path||!start||!size)return -22;
    const int path_length=(int)strlen(path);
    if(!valid_section_path(path,path_length))return -22;
    *start=*size=0;
    if(!document_lock())return -16;
    if(!parse_object_document(&d,text,length,path))goto done;
    token=section_token(&d,path,path_length);
    if(token==-1)result=0;
    else if(token>=0){*start=d.tokens[token].start;*size=d.tokens[token].end-*start;result=1;}
done:document_unlock();return result;
}
/* x70_json_section for `count` paths over one parse: status[i] (1 present, 0 missing, -22 error) and,
 * when present, start[i]/size[i]. Returns 0, -16 while the workspace is busy, or -22 when the text is
 * not a valid object document (every status -22). */
int x70_json_sections(const char *text,int length,const char *const *paths,int count,int *status,int *start,int *size)
{
    struct x70_json d;int i,token,result=-22;
    for(i=0;i<count;i++){status[i]=-22;start[i]=size[i]=0;}
    if(!document_lock())return -16;
    if(!parse_object_document(&d,text,length,"root"))goto done;
    for(i=0;i<count;i++){
        const int path_length=paths[i]?(int)strlen(paths[i]):0;
        if(!valid_section_path(paths[i],path_length))continue;
        token=section_token(&d,paths[i],path_length);
        if(token==-1)status[i]=0;
        else if(token>=0){status[i]=1;start[i]=d.tokens[token].start;size[i]=d.tokens[token].end-start[i];}
    }
    result=0;
done:document_unlock();return result;
}

static int visit_members(const struct x70_json *doc, int object,
                         int (*visit)(void *, const char *, int, int), void *context)
{
    int token = object + 1;
    for (int i = 0; i < doc->tokens[object].size; ++i) {
        const jsmntok_t *key = &doc->tokens[token], *value = key + 1;
        int end = value->end + (value->type == JSMN_STRING);
        int status = visit(context, doc->text + key->start, key->end - key->start,
                           end - key->start + 1);
        if (status) return status;
        token = x70_json_next(doc, token + 1);
    }
    return 0;
}

int x70_json_members(const char *text,int length,const char *path,int path_length,
                     int (*visit)(void *,const char *,int,int),void *context)
{
    struct x70_json doc;
    int result=-22;
    if(!valid_section_path(path,path_length))return result;
    if(!document_lock())return -16;
    if(!parse_object_document(&doc,text,length,path))goto done;
    int object=section_token(&doc,path,path_length);
    if(object==-1){result=0;goto done;}
    if(object<0||doc.tokens[object].type!=JSMN_OBJECT)goto done;

    result=visit_members(&doc,object,visit,context);
done:
    document_unlock();
    return result;
}

struct field_selection {
    struct x70_json_writer *writer;
    bool (*field)(const char *, int);
};

static int write_selected_field(void *context, const char *key, int key_length, int member_length)
{
    const struct field_selection *selection = context;
    struct x70_json_writer *writer = selection->writer;
    if (!selection->field(key, key_length)) return 0;
    if (writer->length > 1) x70_json_text(writer, ",");
    x70_json_raw(writer, key - 1, member_length);
    return writer->error ? -28 : 0;
}

int x70_json_with_object(const char *text, int length,
                         int (*visit)(const struct x70_json *, void *), void *context)
{
    struct x70_json document;
    int result = -22;
    if (!document_lock()) return -16;
    if (parse_object_document(&document, text, length, "root")) result = visit(&document, context);
    document_unlock();
    return result;
}

int x70_json_rewrite(const char *text, int length,
                     int (*visit)(const struct x70_json *, struct x70_json_writer *),
                     char *out, int capacity)
{
    struct x70_json document;
    int result = -22;
    if (!document_lock()) return -16;
    if (!parse_object_document(&document, text, length, "root")) goto done;
    if (!document_buffer_ready()) { result = -16; goto done; }

    struct x70_json_writer writer = X70_JSON_WRITER(document_buffer, DOCUMENT_BUFFER_BYTES);
    result = visit(&document, &writer);
    if (result <= 0) goto done;
    result = x70_json_finish(&writer);
    if (result < 0 || result >= capacity) result = -28;
    else memcpy(out, document_buffer, (size_t)result + 1);
done:
    document_unlock();
    return result;
}

int x70_json_decode_fields(const char *text, int length, bool (*field)(const char *, int),
                           int (*decode)(const char *, int, void *), void *context)
{
    struct x70_json document;
    int result = -22;
    if (!document_lock()) return -16;
    if (!parse_object_document(&document, text, length, "root")) goto done;
    if (!document_buffer_ready()) { result = -16; goto done; }

    struct x70_json_writer writer = X70_JSON_WRITER(document_buffer, DOCUMENT_BUFFER_BYTES);
    x70_json_text(&writer, "{");
    struct field_selection selection = {&writer, field};
    result = visit_members(&document, 0, write_selected_field, &selection);
    if (result) goto done;
    x70_json_text(&writer, "}");
    int size = x70_json_finish(&writer);
    result = size < 0 ? -28 : decode(writer.out, size, context);
done:
    document_unlock();
    return result;
}

/* Resolve the current processor over the shared base before schema defaults. */
SETTINGS_INTEGER_ONLY_BEGIN
static int resolve(const char *text,int length,const char *processor,char *out,int capacity,int inherited)
{
    jsmntok_t *tokens=document_tokens;struct x70_json d;struct x70_json_writer w=X70_JSON_WRITER(out,capacity);
    int overrides,selected,t,i,first=1;
    if(!processor||x70_json_parse(&d,text,length,tokens,X70_JSON_TOKENS)||tokens[0].type!=JSMN_OBJECT)return -1;
    overrides=x70_json_find(&d,0,"overrides");
    if(overrides>=0&&tokens[overrides].type!=JSMN_OBJECT)return -1;
    selected=x70_json_find(&d,overrides,processor);
    x70_json_text(&w,"{");t=1;
    for(i=0;i<tokens[0].size;i++){if(!FM_JsonStringEquals(text+tokens[t].start,tokens[t].end-tokens[t].start,"overrides")){member_key(&w,&d,t,&first);merge(&w,&d,t+1,-1,0);}t=x70_json_next(&d,t+1);}x70_json_text(&w,"}");
    if(x70_json_finish(&w)<0)return -1;
    if(selected>=0&&!inherited){
        if(!document_buffer_ready())return -1;
        char *joined=document_buffer;struct x70_json j;struct x70_json_writer q=X70_JSON_WRITER(joined,DOCUMENT_BUFFER_BYTES);jsmntok_t *v=&tokens[selected];
        if(v->type!=JSMN_OBJECT)return -1;
        x70_json_text(&q,"[");x70_json_raw(&q,out,w.length);x70_json_text(&q,",");x70_json_raw(&q,text+v->start,v->end-v->start);x70_json_text(&q,"]");
        if(x70_json_finish(&q)<0||x70_json_parse(&j,joined,q.length,document_tokens,X70_JSON_TOKENS))return -1;
        w.length=w.error=0;merge(&w,&j,1,x70_json_next(&j,1),0);if(x70_json_finish(&w)<0)return -1;
    }return w.length;
}
SETTINGS_INTEGER_ONLY_END
/* Inactive branches are schema data too. Validate each partial layer before
 * permitting a file edit; arbitrary unknown fields are never passed through. */
static int check_layer(const struct x70_json *d,int object,int envelope,int (*decode)(const char *,int))
{
    if(!document_buffer_ready())return -28;
    char *layer=document_buffer;struct x70_json_writer w=X70_JSON_WRITER(layer,DOCUMENT_BUFFER_BYTES);
    int t=object+1,i,first=1,n;
    if(object<0||d->tokens[object].type!=JSMN_OBJECT)return -22;
    x70_json_text(&w,"{");
    for(i=0;i<d->tokens[object].size;i++){
        if(d->tokens[t].type!=JSMN_STRING)return -22;
        if(!(envelope&&FM_JsonStringEquals(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,"overrides"))){
            member_key(&w,d,t,&first);merge(&w,d,t+1,-1,0);
        }
        t=x70_json_next(d,t+1);
    }
    x70_json_text(&w,"}");n=x70_json_finish(&w);return n<0?-28:decoded(decode(layer,n));
}
static int check_overrides(const struct x70_json *d,int owner,int (*decode)(const char *,int))
{
    int object=x70_json_find(d,owner,"overrides"),t,i;char name[64];
    if(object<0)return 0;if(d->tokens[object].type!=JSMN_OBJECT)return -22;
    t=object+1;for(i=0;i<d->tokens[object].size;i++){
        if(x70_json_string(d,t,name,sizeof name)<=0||check_layer(d,t+1,0,decode)<0)return -22;
        t=x70_json_next(d,t+1);
    }return 0;
}
int x70_json_file_check(const char *text,int length,int (*decode)(const char *,int))
{
    jsmntok_t *tokens;
    struct x70_json d;int result=-22;
    if(!document_lock())return -16;
    tokens=document_tokens;     /* the lock took the workspace */
    if(x70_json_parse(&d,text,length,tokens,X70_JSON_TOKENS)||check_layer(&d,0,1,decode)<0||check_overrides(&d,0,decode)<0)goto done;
    result=x70_json_find(&d,0,"overrides")>=0;
 done:result=document_result(result);document_unlock();return result;
}
/* Rebuild only the active override from typed values compared with inherited
 * values. Other, schema-validated processors remain shareable. */
static int replace_path(struct x70_json_writer *w,const struct x70_json *d,int node,const char **path,int depth,int count,int (*emit)(struct x70_json_writer *,void *),void *context)
{
    int i,t,found=0,first=1;
    if(depth==count)return emit(w,context);
    if(node>=0&&d->tokens[node].type!=JSMN_OBJECT)return -22;
    x70_json_text(w,"{");t=node+1;
    for(i=0;node>=0&&i<d->tokens[node].size;i++){
        member_key(w,d,t,&first);
        if(FM_JsonStringEquals(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,path[depth])){found=1;if(replace_path(w,d,t+1,path,depth+1,count,emit,context)<0)return -22;}else merge(w,d,t+1,-1,0);
        t=x70_json_next(d,t+1);
    }
    if(!found){if(node>=0&&d->tokens[node].size)x70_json_text(w,",");x70_json_quote(w,path[depth],128);x70_json_text(w,":");if(replace_path(w,d,-1,path,depth+1,count,emit,context)<0)return -22;}
    x70_json_text(w,"}");return w->error?-28:0;
}
int x70_json_edit(const char *source,const char *processor,int (*emit)(struct x70_json_writer *,void *),void *context,char *out,int capacity)
{
    jsmntok_t *tokens;
    struct x70_json d;struct x70_json_writer w=X70_JSON_PRETTY_WRITER(out,capacity);
    const char *path[2]={"overrides",processor};int result=-22;
    if(!document_lock())return -16;
    tokens=document_tokens;     /* the lock took the workspace */
    if(x70_json_parse(&d,source,(int)strlen(source),tokens,X70_JSON_TOKENS))goto done;
    result=replace_path(&w,&d,0,path,0,2,emit,context);if(result>=0)result=x70_json_finish(&w);
 done:document_unlock();return result;
}

int x70_json_edit_field(const char *source, const char *processor, const char *field,
                        int (*emit)(struct x70_json_writer *, void *), void *context,
                        char *out, int capacity)
{
    struct x70_json document;
    struct x70_json_writer writer = X70_JSON_PRETTY_WRITER(out, capacity);
    const char *path[] = {"overrides", processor, field};
    if (!source || !out || !field || !processor || !emit) return -22;
    size_t length = strlen(source);
    if (length >= DOCUMENT_BUFFER_BYTES) return -22;
    if (!document_lock()) return -16;
    if (!document_buffer_ready()) { document_unlock(); return -16; }
    memcpy(document_buffer, source, length + 1);
    int result = x70_json_parse(&document, document_buffer, (int)length,
                                document_tokens, X70_JSON_TOKENS);
    if (!result) {
        int layered = x70_json_find(&document, 0, "overrides") >= 0;
        result = replace_path(&writer, &document, 0, layered ? path : &path[2],
                              0, layered ? 3 : 1, emit, context);
        if (result >= 0) result = x70_json_finish(&writer);
    }
    document_unlock();
    return result;
}

#ifdef SETTINGS_BORROWED_MEMORY
static int document_lock(void)
{
    if (!x70_json_lock(&document_locked)) return 0;
    document_refused = false;
    if (document_tokens_ready()) return 1;
    x70_json_unlock(&document_locked);
    return 0;
}
bool x70_json_keepWorkspace(bool keep)
{
    if (__sync_lock_test_and_set(&document_locked, 1)) return false;
    document_tokens_kept = keep && document_tokens_ready();
    document_unlock();
    return !keep || document_tokens_kept;
}
#endif
#ifdef SETTINGS_WORKSPACE_POOL
static int document_lock(void)
{
    if(!x70_json_lock(&document_locked))return 0;
    if(!document_workspace_ready()){x70_json_unlock(&document_locked);return 0;}
    return 1;
}
#endif
int x70_json_lock(volatile int *lock){if(__sync_lock_test_and_set(lock,1)){x70_json_report("busy",-16);return 0;}return 1;}
void x70_json_unlock(volatile int *lock){__sync_lock_release(lock);}
int x70_json_resolve(const char *text,int length,const char *processor,char *out,int capacity)
{int result;if(!document_lock())return -16;result=document_result(resolve(text,length,processor,out,capacity,0));document_unlock();return result;}
int x70_json_inherited(const char *text,int length,const char *processor,char *out,int capacity)
{int result;if(!document_lock())return -16;result=document_result(resolve(text,length,processor,out,capacity,1));document_unlock();return result;}

int x70_json_overlay(const char *source, int source_length, const char *patch, int patch_length,
                     char *out, int capacity)
{
    struct x70_json_writer joined;
    struct x70_json_writer writer = X70_JSON_WRITER(out, capacity);
    struct x70_json doc;
    int result = -22, right;
    if (!source || !patch || source_length <= 0 || patch_length <= 0 || !out || capacity <= 0)
        return -22;
    if (!document_lock()) return -16;
    if (!document_buffer_ready()) { result = -16; goto done; }
    joined = (struct x70_json_writer)X70_JSON_WRITER(document_buffer, DOCUMENT_BUFFER_BYTES);
    x70_json_text(&joined, "[");
    x70_json_raw(&joined, source, source_length);
    x70_json_text(&joined, ",");
    x70_json_raw(&joined, patch, patch_length);
    x70_json_text(&joined, "]");
    if (x70_json_finish(&joined) < 0 ||
        x70_json_parse(&doc, joined.out, joined.length, document_tokens, X70_JSON_TOKENS))
        goto done;
    if (doc.tokens[0].size != 2 || doc.tokens[1].type != JSMN_OBJECT) goto done;
    right = x70_json_next(&doc, 1);
    if (doc.tokens[right].type != JSMN_OBJECT) goto done;
    merge(&writer, &doc, 1, right, 0);
    result = x70_json_finish(&writer);
done:
    document_unlock();
    return result;
}
