/* The settings JSON codec the deployed release-store loader was built with.
 *
 * The cap24 line extracted the pure codec into lib/json and rewrote
 * lib/settings/json.c; compiling that pair here would change the loader's
 * bytes. The camera runs the loader built from the cap21 codec, so this copy
 * keeps the loader byte-identical without touching cap24's shared settings
 * library. Only xpp_release_card.inputs compiles it; nothing else includes it.
 */
/* Strict document validation around pinned jsmn; checked string/numeric codecs.
 * The generated schema parsers handle types/defaults/ranges. No libc numeric conversion. */
#define X70_JSON_IMPLEMENTATION
#define JSMN_STRICT
#include "x70_json_builtins.h"
#ifdef XP4_TARGET
#include "fm_graphics_pool.h"   /* the document workspace is a block of the graphics-pool reservation */
#elif defined(A7_CARD_TARGET)
#include "x70mod.h"   /* the token workspace joins an SD card target's data region */
#define DOCUMENT_TOKENS_PLACEMENT X70_DATA_REGION_BULK(json_document_tokens)
#define DOCUMENT_BUFFER_PLACEMENT X70_DATA_REGION_BULK(json_document_buffer)
#else
#define DOCUMENT_TOKENS_PLACEMENT
#define DOCUMENT_BUFFER_PLACEMENT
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
void x70_json_error_copy(char *key,int *offset)
{
    if(__sync_lock_test_and_set(&error_locked,1)){key[0]=0;*offset=-16;return;}
    strcpy(key,x70_json_error_key);*offset=x70_json_error_offset;__sync_lock_release(&error_locked);
}
static int space(char c) { return c==' ' || c=='\t' || c=='\n' || c=='\r'; }
static int hex(char c) { return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1; }
static int unit(const char *s, int n, int *at, unsigned int *u)
{
    int i, v; *u=0;
    for (i=0;i<4;i++) { if (*at>=n || (v=hex(s[(*at)++]))<0) return -1; *u=(*u<<4)|(unsigned int)v; }
    return 0;
}
/* Decode UTF-8, including surrogate pairs. Embedded NUL is not representable in C settings. */
static int decode(const char *s,int n,char *out,int cap)
{
    int i=0,k=0,j,bytes; unsigned int u,low,minimum; unsigned char c;
    while(i<n) {
        c=(unsigned char)s[i++]; u=c;
        if(c=='\\') {
            if(i==n) return -1; c=(unsigned char)s[i++];
            if(c=='u') {
                if(unit(s,n,&i,&u)) return -1;
                if(u>=0xd800 && u<=0xdbff) {
                    if(i+2>n || s[i++]!='\\' || s[i++]!='u' || unit(s,n,&i,&low) || low<0xdc00 || low>0xdfff) return -1;
                    u=0x10000+((u-0xd800)<<10)+(low-0xdc00);
                } else if(u>=0xdc00 && u<=0xdfff) return -1;
            } else if(c=='"'||c=='\\'||c=='/') u=c;
            else if(c=='b') u=8; else if(c=='f') u=12; else if(c=='n') u=10; else if(c=='r') u=13; else if(c=='t') u=9; else return -1;
        } else if(c<32 || c=='"') return -1;
        else if(c>=128) {
            if(c>=0xc2 && c<=0xdf) { bytes=1;u=c&31;minimum=0x80; }
            else if(c>=0xe0 && c<=0xef) {bytes=2;u=c&15;minimum=0x800;}
            else if(c>=0xf0 && c<=0xf4) {bytes=3;u=c&7;minimum=0x10000;} else return -1;
            for(j=0;j<bytes;j++) {if(i==n || ((c=(unsigned char)s[i++])&0xc0)!=0x80)return -1;u=(u<<6)|(c&63);}
            if(u<minimum || u>1114111 || (u>=0xd800 && u<=0xdfff))return -1;
        }
        if(!u && out) return -1;
        bytes=u<0x80?1:u<0x800?2:u<0x10000?3:4;
        if(out) {
            if(k+bytes>=cap)return -1;
            if(bytes==1)out[k]=(char)u;
            else { for(j=bytes-1;j>0;j--)out[k+j]=(char)(0x80|((u>>(6*(bytes-1-j)))&63)); out[k]=(char)((bytes==2?0xc0:bytes==3?0xe0:0xf0)|(u>>(6*(bytes-1)))); }
        }
        k+=bytes;
    }
    if(out)out[k]=0;
    return k;
}
int x70_json_string(const struct x70_json *d,int t,char *out,int cap)
{ if(t<0 || t>=d->count || d->tokens[t].type!=JSMN_STRING)return -1; return decode(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,out,cap); }
static int escaped_text(const char *s,int n){int i;for(i=0;i<n;i++)if(s[i]=='\\')return 1;return 0;}
static int literal(const char *s,int n,const char *v) { return (int)strlen(v)==n && !memcmp(s,v,n); }
/* A string token's raw body equals `name` once decoded. A body without an escape decodes to its own
 * bytes (or is invalid), so it compares as raw bytes; only a body with an escape is decoded. Key
 * matching (verify's duplicate check, find, the generated parsers' field dispatch) runs once per key
 * per field: decoding every key there dominated a recipe decode (about 1.5 M instructions). */
static int string_is(const char *s,int n,const char *name)
{
    char text[128];int m=(int)strlen(name);
    if(!escaped_text(s,n))return n==m&&m<(int)sizeof text&&!memcmp(s,name,(size_t)m)&&decode(s,n,0,0)>=0;
    return decode(s,n,text,sizeof text)>=0&&!strcmp(text,name);
}
static int number(const char *s,int n)
{
    int i=0,start;
    if(i<n&&s[i]=='-')i++;
    if(i==n)return 0;
    if(s[i]=='0')i++; else {if(s[i]<'1'||s[i]>'9')return 0;while(i<n&&s[i]>='0'&&s[i]<='9')i++;}
    if(i<n&&s[i]=='.'){start=++i;while(i<n&&s[i]>='0'&&s[i]<='9')i++;if(i==start)return 0;}
    if(i<n&&(s[i]=='e'||s[i]=='E')) {i++;if(i<n&&(s[i]=='+'||s[i]=='-'))i++;start=i;while(i<n&&s[i]>='0'&&s[i]<='9')i++;if(i==start)return 0;}
    return i==n;
}
int x70_json_next(const struct x70_json *d,int t)
{ int end=d->tokens[t].end; t++;while(t<d->count&&d->tokens[t].start<end)t++;return t; }
/* Prior key b equals key a (verify checks both: valid, shorter than 128 bytes). An escape makes a
 * body longer than its text, so for a key without one (`plain`) an equal-length body compares as
 * bytes, a shorter one cannot match and only a longer body that holds an escape is decoded (and the
 * plain key with it, once: *ready). */
static int same_key(const struct x70_json *d,int a,int b,int plain,char *key,int *ready,char *other)
{
    const jsmntok_t *x=&d->tokens[a],*y=&d->tokens[b];int n=x->end-x->start,m=y->end-y->start;
    if(plain){
        if(m==n)return !memcmp(d->text+x->start,d->text+y->start,(size_t)n);
        if(m<n||!escaped_text(d->text+y->start,m))return 0;
    }
    if(!*ready){if(x70_json_string(d,a,key,128)<0)return 0;*ready=1;}
    return x70_json_string(d,b,other,128)>=0&&!strcmp(key,other);
}
static void whitespace(const struct x70_json *d,int *p) {int i=*p;while(i<d->length&&space(d->text[i]))i++;*p=i;}
/* A string body is valid text (decode): a run of plain printable ASCII needs no decoding, so only
 * the rest from the first escape, control or non-ASCII byte is decoded (verify checks every string). */
static int valid_text(const char *s,int n)
{
    int i=0;unsigned char c;
    while(i<n&&(c=(unsigned char)s[i])>=32&&c<127&&c!='"'&&c!='\\')i++;
    return i==n?n:decode(s+i,n-i,0,0);
}
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC push_options
#pragma GCC target("general-regs-only")
#endif
static int verify(struct x70_json *d,int *index,int *pos,int depth)
{
    int t=(*index)++,i,k,n,prior,end,plain,ready,escaped_key=0; unsigned int seen[8]={0}; char *key=d->key,*other=d->other; jsmntok_t *v;
    if(t>=d->count||depth>X70_JSON_DEPTH)return -1;
    whitespace(d,pos); v=&d->tokens[t];
    if(v->type==JSMN_STRING) { if(v->start!=*pos+1||d->text[*pos]!='"'||valid_text(d->text+v->start,v->end-v->start)<0)return -1; *pos=v->end+1;return 0; }
    if(v->start!=*pos)return -1;
    if(v->type==JSMN_PRIMITIVE) {const char *s=d->text+v->start;int n=v->end-v->start;if(!literal(s,n,"true")&&!literal(s,n,"false")&&!literal(s,n,"null")&&!number(s,n))return -1;*pos=v->end;return 0;}
    if(v->type!=JSMN_OBJECT&&v->type!=JSMN_ARRAY)return -1;
    if(d->text[(*pos)++]!=(v->type==JSMN_OBJECT?'{':'['))return -1;
    end=v->end;
    for(i=0;i<v->size;i++) {
        whitespace(d,pos);if(i && d->text[(*pos)++]!=',')return -1;
        if(v->type==JSMN_OBJECT) {
            k=*index;
            if(k>=d->count||d->tokens[k].type!=JSMN_STRING)return -1;
            n=d->tokens[k].end-d->tokens[k].start;plain=!escaped_text(d->text+d->tokens[k].start,n);
            /* A plain key is its own text, checked as a string below; only an escaped one is decoded here. */
            if(plain?n>=128:x70_json_string(d,k,key,128)<0)return -1;
            ready=!plain;
            /* Earlier keys are compared only when one may equal this one: an escaped key (here or
             * before), or a plain one whose raw-byte hash an earlier plain key already set in `seen`. */
            {unsigned int h=0;const char *c=d->text+d->tokens[k].start;int j;for(j=0;j<n;j++)h=h*31u+(unsigned char)c[j];h&=255u;
            if(!plain||escaped_key||seen[h>>5]>>(h&31u)&1u)
                for(prior=t+1;prior<k;) {if(same_key(d,k,prior,plain,key,&ready,other))return -1;prior=x70_json_next(d,prior+1);}
            seen[h>>5]|=1u<<(h&31u);escaped_key|=!plain;}
            if(verify(d,index,pos,depth+1))return -1;
            whitespace(d,pos);if(*pos>=d->length||d->text[(*pos)++]!=':')return -1;
        }
        if(verify(d,index,pos,depth+1))return -1;
    }
    whitespace(d,pos);
    if(*pos>=d->length||d->text[(*pos)++]!=(v->type==JSMN_OBJECT?'}':']')||*pos!=end)return -1;
    return 0;
}
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC pop_options
#endif
int x70_json_parse(struct x70_json *d,const char *s,int n,jsmntok_t *tokens,int capacity)
{
    jsmn_parser p;int at=0,pos=0;
    x70_json_report("root",0);
    d->text=s;d->length=n;d->tokens=tokens;d->count=0;d->error=0;
    if(!s||n<=0||capacity<=0)return -1;
    jsmn_init(&p);d->count=jsmn_parse(&p,s,(size_t)n,tokens,(unsigned int)capacity);
    if(d->count<=0||verify(d,&at,&pos,0)){d->error=pos;x70_json_report("JSON",pos);return -1;}
    whitespace(d,&pos);if(pos!=n||at!=d->count){d->error=pos;x70_json_report("JSON",pos);return -1;}return 0;
}
int x70_json_enum(const struct x70_json *d,const char *key,
                  const char *const *names,int count,int *out)
{
    char value[16];
    int t=x70_json_find(d,0,key),i;
    if(t<0)return 0;
    if(x70_json_string(d,t,value,sizeof value)<0)return -22;
    for(i=0;i<count;++i)if(!strcmp(value,names[i])){*out=i;return 1;}
    return -22;
}

int x70_json_find(const struct x70_json *d,int object,const char *name)
{
    int t,i;if(object<0||d->tokens[object].type!=JSMN_OBJECT)return -1;
    t=object+1;for(i=0;i<d->tokens[object].size;i++){if(d->tokens[t].type==JSMN_STRING&&string_is(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,name))return t+1;t=x70_json_next(d,t+1);}return -1;
}
/* JSON Schema integers include exact integral decimal/exponent spellings.
 * Reduce decimal scale before conversion, without floating point rounding. */
static int magnitude(const char *s,int n,int negative,uint64_t *value)
{
    int i=negative,end=n,total=0,fraction=0,dot=0,exponent=0,exp_negative=0,scale,keep,last_nonzero=0,ordinal=0;
    uint64_t v=0;
    /* limit/10 and limit%10 as constants: no 64-bit division helper (X-Processor Pro
     * mod builds link no compiler runtime; without lib/xpp-still none is provided). */
    const uint64_t limit_tenth=negative?UINT64_C(922337203685477580):UINT64_C(1844674407370955161);
    const unsigned int limit_digit=negative?8u:5u;
    if(!number(s,n)||negative!=(*s=='-'))return -1;
    for(;i<n&&s[i]!='e'&&s[i]!='E';i++){
        if(s[i]=='.'){dot=1;continue;}total++;if(dot)fraction++;if(s[i]!='0')last_nonzero=total;
    }
    end=i;
    if(i<n){i++;if(s[i]=='+'||s[i]=='-')exp_negative=s[i++]=='-';for(;i<n;i++){if(exponent<10000)exponent=exponent*10+s[i]-'0';}}
    if(!last_nonzero){*value=0;return 0;}
    scale=(exp_negative?-exponent:exponent)-fraction;keep=scale<0?total+scale:total;
    if(keep<last_nonzero)return -1;
    for(i=negative;i<end;i++){
        unsigned int digit;if(s[i]=='.')continue;if(++ordinal>keep)break;digit=(unsigned int)(s[i]-'0');
        if(v>limit_tenth||(v==limit_tenth&&digit>limit_digit))return -1;v=v*10+digit;
    }
    while(scale>0){if(v>limit_tenth)return -1;v*=10;scale--;}
    *value=v;return 0;
}
int x70_json_integer(const struct x70_json *d,int t,int *out)
{
    uint64_t v;int neg;const char *s; if(t<0||d->tokens[t].type!=JSMN_PRIMITIVE)return -1;
    s=d->text+d->tokens[t].start;neg=*s=='-';if(magnitude(s,d->tokens[t].end-d->tokens[t].start,neg,&v)||v>(neg?UINT64_C(2147483648):UINT64_C(2147483647)))return -1;
    *out=neg?(int)(0u-(unsigned int)v):(int)v;return 0;
}
bool check_type(const parse_state_t *s,jsmntype_t type){int bad=s->current_token>=s->max_token_num||CURRENT_TOKEN(s).type!=type;if(bad)x70_json_report(s->current_key,s->current_token<s->max_token_num?CURRENT_TOKEN(s).start:0);return bad;}
bool current_string_is(const parse_state_t *s,const char *name){if(check_type(s,JSMN_STRING))return false;return string_is(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,name);}
/* Unavailable saved action names fall back to stock without retaining removed
 * catalog entries. Input for the generated custom-string hook is
 * the raw JSON string body; the ordinary string decoder retains enum escape
 * semantics and refuses embedded NUL, invalid UTF-8 and oversized names. */
bool x70_json_parse_action(const char *text,int length,x70_action_t *out,const char **error)
{
    char name[64];x70_action_t action;
    if(decode(text,length,name,sizeof name)<0)goto fail;
    action=x70_action_from_name(name);
    *out=action;return false;
fail:if(error)*error="Unknown action";return true;
}
bool x70_json_parse_binding(const char *text,int length,fujimod_binding_t *out,const char **error)
{
    char name[64];fujimod_binding_t binding;
    if(decode(text,length,name,sizeof name)<0)goto fail;
    binding=fujimod_binding_from_name(name);
    if(binding==FUJIMOD_BINDING_COUNT)binding=FUJIMOD_BINDING_STOCK;
    *out=binding;return false;
fail:if(error)*error="Unknown binding";return true;
}
/* Same contract as the per-field parser upstream generates: one value per
 * named field, no duplicates or unknown names, absent fields take their
 * default, and errors report the key and offset at the same token. */
static void action_field_error(const parse_state_t *s){if(!s->inhibit_errors)x70_json_report(s->current_key,CURRENT_TOKEN(s).start);}
bool x70_json_parse_action_fields(parse_state_t *s,void *out,const struct x70_json_action_field *fields,unsigned int count)
{
    unsigned char *base=out;uint32_t seen=0;uint64_t i,n;unsigned int f;
    if(count>32||check_type(s,JSMN_OBJECT))return true;
    n=CURRENT_TOKEN(s).size;s->current_token++;
    for(i=0;i<n;i++){
        const char *saved,*error=0;
        if(CURRENT_TOKEN(s).size!=1){action_field_error(s);return true;}
        for(f=0;f<count&&!current_string_is(s,fields[f].name);f++);
        if(f==count||seen>>f&1){action_field_error(s);return true;}
        seen|=UINT32_C(1)<<f;s->current_token++;
        saved=s->current_key;s->current_key=fields[f].name;
        if(builtin_check_current_string(s,1,63))return true;
        if(x70_json_parse_action(CURRENT_STRING(s),CURRENT_STRING_LENGTH(s),(x70_action_t *)(base+fields[f].offset),&error)){action_field_error(s);return true;}
        s->current_token++;s->current_key=saved;
    }
    for(f=0;f<count;f++)if(!(seen>>f&1))*(x70_action_t *)(base+fields[f].offset)=(x70_action_t)fields[f].fallback;
    return false;
}
/* Fields equal to base are omitted; an unnamed action refuses the write. */
int x70_json_emit_action_fields(struct x70_json_writer *w,const void *value,const void *base,const struct x70_json_action_field *fields,unsigned int count)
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
bool builtin_check_current_string(parse_state_t *s,int min,int max){int n;if(check_type(s,JSMN_STRING))return true;n=decode(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,0,0);return n<min||n>max;}
bool builtin_parse_string(parse_state_t *s,char *out,int min,int max){if(builtin_check_current_string(s,min,max)||decode(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,out,max+1)<0)return true;s->current_token++;return false;}
bool builtin_parse_bool(parse_state_t *s,bool *out){if(check_type(s,JSMN_PRIMITIVE))return true;if(literal(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,"true"))*out=true;else if(literal(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,"false"))*out=false;else return true;s->current_token++;return false;}
bool builtin_parse_unsigned(parse_state_t *s,bool num,bool str,int radix,uint64_t *out){(void)str;(void)radix;if(!num||check_type(s,JSMN_PRIMITIVE)||magnitude(s->json_string+CURRENT_TOKEN(s).start,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,0,out))return true;s->current_token++;return false;}
bool builtin_parse_signed(parse_state_t *s,bool num,bool str,int radix,int64_t *out){uint64_t v;int neg;const char *p;(void)str;(void)radix;if(!num||check_type(s,JSMN_PRIMITIVE))return true;p=s->json_string+CURRENT_TOKEN(s).start;neg=*p=='-';if(magnitude(p,CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start,neg,&v)||(!neg&&v>INT64_MAX))return true;*out=neg?(int64_t)(UINT64_C(0)-v):(int64_t)v;s->current_token++;return false;}
bool builtin_skip(parse_state_t *s){struct x70_json d={0};d.text=s->json_string;d.count=(int)s->max_token_num;d.tokens=s->tokens;if(s->current_token>=s->max_token_num)return true;s->current_token=x70_json_next(&d,(int)s->current_token);return false;}
bool builtin_parse_json_string(parse_state_t *s,jsmntok_t *tokens,uint64_t cap,const char *json,size_t len){struct x70_json d;if(len>INT32_MAX||x70_json_parse(&d,json,(int)len,tokens,(int)cap))return true;s->json_string=json;s->tokens=tokens;s->current_token=0;s->max_token_num=d.count;s->current_key="root";s->inhibit_errors=false;return false;}
/* Formatting happens while bytes are emitted: no extra document, tokenization,
 * allocation or second formatting pass. Strings retain their escaped bytes. */
static void writer_byte(struct x70_json_writer *w,char c)
{
    if(w->error)return;
    if(w->length>=w->capacity-1){w->error=1;return;}
    w->out[w->length++]=c;
}
static void writer_indent(struct x70_json_writer *w)
{
    int i;
    writer_byte(w,'\n');
    for(i=0;i<w->depth&&!w->error;i++){
        writer_byte(w,' ');writer_byte(w,' ');
    }
}
void x70_json_raw(struct x70_json_writer *w,const char *s,int n)
{
    int i;
    if(w->error)return;
    if(n<0){w->error=1;return;}
    if(!w->pretty){
        if(w->length>w->capacity-1-n){w->error=1;return;}
        memcpy(w->out+w->length,s,n);w->length+=n;return;
    }
    for(i=0;i<n&&!w->error;i++){
        char c=s[i];
        if(w->quoted){
            writer_byte(w,c);
            if(w->escaped)w->escaped=0;
            else if(c=='\\')w->escaped=1;
            else if(c=='"')w->quoted=0;
            continue;
        }
        if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;
        if(c=='}'||c==']'){
            if(w->depth<=0){w->error=1;break;}
            w->depth--;
            if(!w->pending)writer_indent(w);
            writer_byte(w,c);w->pending=0;continue;
        }
        if(w->pending){writer_indent(w);w->pending=0;}
        writer_byte(w,c);
        if(c=='{'||c=='['){w->depth++;w->pending=1;}
        else if(c==',')writer_indent(w);
        else if(c==':')writer_byte(w,' ');
        else if(c=='"')w->quoted=1;
    }
}
void x70_json_text(struct x70_json_writer *w,const char *s){x70_json_raw(w,s,(int)strlen(s));}
void x70_json_quote(struct x70_json_writer *w,const char *s,int max){static const char digits[]="0123456789abcdef";int i;char escaped[6]={'\\','u','0','0',0,0};x70_json_text(w,"\"");for(i=0;i<max&&s[i];i++){unsigned char c=(unsigned char)s[i];if(c=='"'||c=='\\'){x70_json_text(w,"\\");x70_json_raw(w,s+i,1);}else if(c<32){escaped[4]=digits[c>>4];escaped[5]=digits[c&15];x70_json_raw(w,escaped,6);}else x70_json_raw(w,s+i,1);}if(i==max)w->error=1;x70_json_text(w,"\"");}
void x70_json_int(struct x70_json_writer *w,int v){char b[11];int i=0;unsigned int n=v<0?0u-(unsigned int)v:(unsigned int)v;if(v<0)x70_json_text(w,"-");do{b[i++]=(char)('0'+n%10);n/=10;}while(n);while(i)x70_json_raw(w,b+--i,1);}
void x70_json_uint64(struct x70_json_writer *w,uint64_t n){char b[20];int i=0;do{b[i++]=(char)('0'+n%10);n/=10;}while(n);while(i)x70_json_raw(w,b+--i,1);}
int x70_json_finish(struct x70_json_writer *w){if(w->pretty&&!w->error)writer_byte(w,'\n');if(w->error||w->length>=w->capacity){if(w->capacity>0)w->out[0]=0;return -1;}w->out[w->length]=0;return w->length;}
bool builtin_parse_double(parse_state_t *s,double *out)
{
    const char *p;int i=0,n,negative,exponent=0,fraction=0,exp_negative=0;double v=0;
    union {double d;uint64_t u;} bits;
    if(check_type(s,JSMN_PRIMITIVE))return true;
    p=s->json_string+CURRENT_TOKEN(s).start;n=CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start;
    if(!number(p,n))return true;
    negative=p[i]=='-';i+=negative;
    for(;i<n&&p[i]!='e'&&p[i]!='E';i++){if(p[i]=='.'){fraction=1;continue;}v=v*10+(p[i]-'0');if(fraction)exponent--;}
    if(i<n){int e=0;i++;if(i<n&&(p[i]=='+'||p[i]=='-'))exp_negative=p[i++]=='-';for(;i<n;i++){if(e>308)return true;e=e*10+p[i]-'0';}exponent+=exp_negative?-e:e;}
    if(exponent>308||exponent< -308)return true;
    while(exponent>0){v*=10;exponent--;}while(exponent<0){v/=10;exponent++;}
    if(negative)v=-v;bits.d=v;if((bits.u>>52&2047)==2047)return true;
    *out=v;s->current_token++;return false;
}
void x70_json_number(struct x70_json_writer *w,double value)
{
    int whole,part;double positive=value;char digits[6];int i,last=5;
    if(!(value>=-1000000&&value<=1000000)){w->error=1;return;}
    if(value<0){x70_json_text(w,"-");positive=-value;}
    whole=(int)positive;part=(int)((positive-whole)*1000000+0.5);
    if(part==1000000){whole++;part=0;}x70_json_int(w,whole);
    if(part){for(i=5;i>=0;i--){digits[i]=(char)('0'+part%10);part/=10;}while(last>0&&digits[last]=='0')last--;x70_json_text(w,".");x70_json_raw(w,digits,last+1);}
}
/* Overlay objects by name, never by field order. Unselected processor data is
 * left in the source document; this produces a temporary effective document. */
static void merge(struct x70_json_writer *w,const struct x70_json *d,int a,int b,int depth)
{
    int t,i,found,first=1;char key[128];
    if(depth>X70_JSON_DEPTH){w->error=1;return;}
    if(a<0||b<0||d->tokens[a].type!=JSMN_OBJECT||d->tokens[b].type!=JSMN_OBJECT){int v=b<0?a:b;jsmntok_t *token=&d->tokens[v];int quote=token->type==JSMN_STRING;x70_json_raw(w,d->text+token->start-quote,token->end-token->start+2*quote);return;}
    x70_json_text(w,"{");t=a+1;
    for(i=0;i<d->tokens[a].size;i++){
        if(x70_json_string(d,t,key,sizeof key)<0){w->error=1;return;}
        found=x70_json_find(d,b,key);
        if(!first)x70_json_text(w,",");first=0;x70_json_quote(w,key,sizeof key);x70_json_text(w,":");merge(w,d,t+1,found,depth+1);t=x70_json_next(d,t+1);
    }
    t=b+1;for(i=0;i<d->tokens[b].size;i++){
        x70_json_string(d,t,key,sizeof key);
        if(x70_json_find(d,a,key)<0){if(!first)x70_json_text(w,",");first=0;x70_json_quote(w,key,sizeof key);x70_json_text(w,":");merge(w,d,t+1,-1,depth+1);}t=x70_json_next(d,t+1);
    }x70_json_text(w,"}");
}
/* Document helpers are serialized over one bounded workspace. Their
 * generated decode/emit callbacks have independent schema token storage.
 * Reentry refuses with -16 before touching the outer document. */
#ifdef XP4_TARGET
/* The token workspace and the layer buffer are one block of the graphics-pool reservation
 * (lib/graphics-pool), taken by the first document helper: the settings start runs only once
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
    if (!document_workspace) document_workspace = FM_graphics_pool_data(sizeof *document_workspace);
    return document_workspace != 0;
}
#else
static jsmntok_t document_tokens[X70_JSON_TOKENS] DOCUMENT_TOKENS_PLACEMENT;
/* These helpers hold document_locked throughout callbacks. A merged input
 * and a validation layer are never live at the same time. */
static char document_buffer[8192] DOCUMENT_BUFFER_PLACEMENT;
#endif
static volatile int document_locked;
#ifdef XP4_TARGET
static int document_lock(void);
#else
#define document_lock() x70_json_lock(&document_locked)
#endif
/* No token pointer escapes: callers keep offsets into their own text and
 * may run generated codecs or document helpers after releasing this lock. */
static int valid_section_path(const char *path)
{
    int n;
    if(!path)return 0;
    for(n=0;path[n];++n){
        if(n==127||(path[n]=='.'&&(!n||path[n-1]=='.'||!path[n+1])))return 0;
    }
    return 1;
}
/* path's token in a parsed object document: >= 0 present, -1 missing, -2 not an object chain. */
static int section_token(const struct x70_json *d,const char *path)
{
    int token=0,n;char key[128];const char *cursor=path;
    while(*cursor){
        if(d->tokens[token].type!=JSMN_OBJECT){x70_json_report(path,d->tokens[token].start);return -2;}
        n=0;while(*cursor&&*cursor!='.'){
            if(n==127){x70_json_report(path,d->tokens[token].start);return -2;}
            key[n++]=*cursor++;
        }
        if(!n){x70_json_report(path,d->tokens[token].start);return -2;}
        key[n]=0;
        if(*cursor=='.'&&!(*++cursor)){x70_json_report(path,d->tokens[token].start);return -2;}
        token=x70_json_find(d,token,key);
        if(token<0)return -1;
    }
    return token;
}
int x70_json_section(const char *text,int length,const char *path,int *start,int *size)
{
    struct x70_json d;int token,result=-22;
    if(!valid_section_path(path)||!start||!size)return -22;
    *start=*size=0;
    if(!document_lock())return -16;
    if(x70_json_parse(&d,text,length,document_tokens,X70_JSON_TOKENS))goto done;
    if(d.tokens[0].type!=JSMN_OBJECT){x70_json_report(path,0);goto done;}
    token=section_token(&d,path);
    if(token==-1)result=0;
    else if(token>=0){*start=d.tokens[token].start;*size=d.tokens[token].end-*start;result=1;}
done:x70_json_unlock(&document_locked);return result;
}
/* x70_json_section for `count` paths over one parse: status[i] (1 present, 0 missing, -22 error) and,
 * when present, start[i]/size[i]. Returns 0, -16 while the workspace is busy, or -22 when the text is
 * not a valid object document (every status -22). */
int x70_json_sections(const char *text,int length,const char *const *paths,int count,int *status,int *start,int *size)
{
    struct x70_json d;int i,token,result=-22;
    for(i=0;i<count;i++){status[i]=-22;start[i]=size[i]=0;}
    if(!document_lock())return -16;
    if(x70_json_parse(&d,text,length,document_tokens,X70_JSON_TOKENS))goto done;
    if(d.tokens[0].type!=JSMN_OBJECT){x70_json_report("root",0);goto done;}
    for(i=0;i<count;i++){
        if(!valid_section_path(paths[i]))continue;
        token=section_token(&d,paths[i]);
        if(token==-1)status[i]=0;
        else if(token>=0){status[i]=1;start[i]=d.tokens[token].start;size[i]=d.tokens[token].end-start[i];}
    }
    result=0;
done:x70_json_unlock(&document_locked);return result;
}

/* Resolve the current processor over the shared base before schema defaults. */
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC push_options
#pragma GCC target("general-regs-only")
#endif
static int resolve(const char *text,int length,const char *processor,char *out,int capacity,int inherited)
{
    jsmntok_t *tokens=document_tokens;struct x70_json d;struct x70_json_writer w=X70_JSON_WRITER(out,capacity);
    int overrides,selected,t,i,first=1;char key[128];
    if(!processor||x70_json_parse(&d,text,length,tokens,X70_JSON_TOKENS)||tokens[0].type!=JSMN_OBJECT)return -1;
    overrides=x70_json_find(&d,0,"overrides");
    if(overrides>=0&&tokens[overrides].type!=JSMN_OBJECT)return -1;
    selected=x70_json_find(&d,overrides,processor);
    x70_json_text(&w,"{");t=1;
    for(i=0;i<tokens[0].size;i++){x70_json_string(&d,t,key,sizeof key);if(strcmp(key,"overrides")){if(!first)x70_json_text(&w,",");first=0;x70_json_quote(&w,key,sizeof key);x70_json_text(&w,":");merge(&w,&d,t+1,-1,0);}t=x70_json_next(&d,t+1);}x70_json_text(&w,"}");
    if(x70_json_finish(&w)<0)return -1;
    if(selected>=0&&!inherited){
        char *joined=document_buffer;struct x70_json j;struct x70_json_writer q=X70_JSON_WRITER(joined,sizeof document_buffer);jsmntok_t *v=&tokens[selected];
        if(v->type!=JSMN_OBJECT)return -1;
        x70_json_text(&q,"[");x70_json_raw(&q,out,w.length);x70_json_text(&q,",");x70_json_raw(&q,text+v->start,v->end-v->start);x70_json_text(&q,"]");
        if(x70_json_finish(&q)<0||x70_json_parse(&j,joined,q.length,document_tokens,X70_JSON_TOKENS))return -1;
        w.length=w.error=0;merge(&w,&j,1,x70_json_next(&j,1),0);if(x70_json_finish(&w)<0)return -1;
    }return w.length;
}
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC pop_options
#endif
/* Inactive branches are schema data too. Validate each partial layer before
 * permitting a file edit; arbitrary unknown fields are never passed through. */
static int check_layer(const struct x70_json *d,int object,int envelope,int (*decode)(const char *,int))
{
    char *layer=document_buffer;struct x70_json_writer w=X70_JSON_WRITER(layer,sizeof document_buffer);
    int t=object+1,i,first=1,n;char key[128];
    if(object<0||d->tokens[object].type!=JSMN_OBJECT)return -22;
    x70_json_text(&w,"{");
    for(i=0;i<d->tokens[object].size;i++){
        if(x70_json_string(d,t,key,sizeof key)<0)return -22;
        if(!(envelope&&!strcmp(key,"overrides"))){
            if(!first)x70_json_text(&w,",");first=0;x70_json_quote(&w,key,sizeof key);x70_json_text(&w,":");merge(&w,d,t+1,-1,0);
        }
        t=x70_json_next(d,t+1);
    }
    x70_json_text(&w,"}");n=x70_json_finish(&w);return n<0?-28:decode(layer,n);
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
    jsmntok_t *tokens=document_tokens;
    struct x70_json d;int result=-22;
    if(!document_lock())return -16;
    if(x70_json_parse(&d,text,length,tokens,X70_JSON_TOKENS)||check_layer(&d,0,1,decode)<0||check_overrides(&d,0,decode)<0)goto done;
    result=x70_json_find(&d,0,"overrides")>=0;
 done:x70_json_unlock(&document_locked);return result;
}
/* Rebuild only the active override from typed values compared with inherited
 * values. Other, schema-validated processors remain shareable. */
static int replace_path(struct x70_json_writer *w,const struct x70_json *d,int node,const char **path,int depth,int count,int (*emit)(struct x70_json_writer *,void *),void *context)
{
    int i,t,found=0;char key[128];
    if(depth==count)return emit(w,context);
    if(node>=0&&d->tokens[node].type!=JSMN_OBJECT)return -22;
    x70_json_text(w,"{");t=node+1;
    for(i=0;node>=0&&i<d->tokens[node].size;i++){
        if(i)x70_json_text(w,",");x70_json_string(d,t,key,sizeof key);x70_json_quote(w,key,sizeof key);x70_json_text(w,":");
        if(!strcmp(key,path[depth])){found=1;if(replace_path(w,d,t+1,path,depth+1,count,emit,context)<0)return -22;}else merge(w,d,t+1,-1,0);
        t=x70_json_next(d,t+1);
    }
    if(!found){if(node>=0&&d->tokens[node].size)x70_json_text(w,",");x70_json_quote(w,path[depth],128);x70_json_text(w,":");if(replace_path(w,d,-1,path,depth+1,count,emit,context)<0)return -22;}
    x70_json_text(w,"}");return w->error?-28:0;
}
int x70_json_edit(const char *source,const char *processor,int (*emit)(struct x70_json_writer *,void *),void *context,char *out,int capacity)
{
    jsmntok_t *tokens=document_tokens;
    struct x70_json d;struct x70_json_writer w=X70_JSON_PRETTY_WRITER(out,capacity);
    const char *path[2]={"overrides",processor};int result=-22;
    if(!document_lock())return -16;
    if(x70_json_parse(&d,source,(int)strlen(source),tokens,X70_JSON_TOKENS))goto done;
    result=replace_path(&w,&d,0,path,0,2,emit,context);if(result>=0)result=x70_json_finish(&w);
 done:x70_json_unlock(&document_locked);return result;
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
    if (length >= sizeof document_buffer) return -22;
    if (!x70_json_lock(&document_locked)) return -16;
    memcpy(document_buffer, source, length + 1);
    int result = x70_json_parse(&document, document_buffer, (int)length,
                                document_tokens, X70_JSON_TOKENS);
    if (!result) {
        int layered = x70_json_find(&document, 0, "overrides") >= 0;
        result = replace_path(&writer, &document, 0, layered ? path : &path[2],
                              0, layered ? 3 : 1, emit, context);
        if (result >= 0) result = x70_json_finish(&writer);
    }
    x70_json_unlock(&document_locked);
    return result;
}

#ifdef XP4_TARGET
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
{int result;if(!document_lock())return -16;result=resolve(text,length,processor,out,capacity,0);x70_json_unlock(&document_locked);return result;}
int x70_json_inherited(const char *text,int length,const char *processor,char *out,int capacity)
{int result;if(!document_lock())return -16;result=resolve(text,length,processor,out,capacity,1);x70_json_unlock(&document_locked);return result;}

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
    joined = (struct x70_json_writer)X70_JSON_WRITER(document_buffer, sizeof document_buffer);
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
    x70_json_unlock(&document_locked);
    return result;
}
/* Keep signed conversion independent of the firmware's inferred soft-float
 * alias names. These bounded codecs use IEEE-754 binary64 bit operations. */
int x70_json_integral(double value)
{
    union {double d;uint64_t u;} bits;int exponent;uint64_t fraction;
    bits.d=value;exponent=(int)((bits.u>>52)&2047)-1023;
    if(exponent==1024)return 0;
    if(exponent<0)return (bits.u&UINT64_C(9223372036854775807))==0;
    if(exponent>=52)return 1;
    fraction=bits.u&((UINT64_C(1)<<(52-exponent))-1);return fraction==0;
}
int x70_json_to_int(double value)
{
    union {double d;uint64_t u;} bits;int exponent,negative;uint32_t magnitude;
    bits.d=value;negative=(int)(bits.u>>63);exponent=(int)((bits.u>>52)&2047)-1023;
    if(exponent<0)return 0;if(exponent>31)return negative?INT32_MIN:INT32_MAX;
    magnitude=(uint32_t)(((bits.u&UINT64_C(4503599627370495))|UINT64_C(4503599627370496))>>(52-exponent));
    return negative?(int)(0u-magnitude):(int)magnitude;
}
double x70_json_from_int(int value)
{
    union {double d;uint64_t u;} bits;uint32_t magnitude=value<0?0u-(uint32_t)value:(uint32_t)value,scan=magnitude;int exponent=0;
    if(!magnitude)return 0;
    while(scan>>1){scan>>=1;exponent++;}
    bits.u=((uint64_t)(value<0)<<63)|((uint64_t)(exponent+1023)<<52)|((uint64_t)(magnitude&((UINT32_C(1)<<exponent)-1))<<(52-exponent));
    return bits.d;
}
