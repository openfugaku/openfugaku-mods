/* Strict document validation around pinned jsmn and bounded scalar codecs. */
#define X70_JSON_IMPLEMENTATION
#define JSMN_STRICT
#include "fm_json_choices.h"
#include <string.h>

static int space(char c) { return c==' ' || c=='\t' || c=='\n' || c=='\r'; }
static int hex(char c) { return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1; }
static int unit(const char *s, int n, int *at, unsigned int *u)
{
    int i, v; *u=0;
    for (i=0;i<4;i++) { if (*at>=n || (v=hex(s[(*at)++]))<0) return -1; *u=(*u<<4)|(unsigned int)v; }
    return 0;
}
/* One code point of a string body at *at; -1 on an invalid escape or byte. */
static int code_point(const char *s,int n,int *at,unsigned int *out)
{
    int i=*at,j,bytes; unsigned int u,low,minimum; unsigned char c;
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
    *at=i;*out=u;return 0;
}
static int utf8_bytes(unsigned int u){return u<0x80?1:u<0x800?2:u<0x10000?3:4;}
/* UTF-8 bytes of code point u in out; returns their count. */
static int encode(unsigned int u,char *out)
{
    int j,bytes=utf8_bytes(u);
    if(bytes==1)out[0]=(char)u;
    else { for(j=bytes-1;j>0;j--)out[j]=(char)(0x80|((u>>(6*(bytes-1-j)))&63)); out[0]=(char)((bytes==2?0xc0:bytes==3?0xe0:0xf0)|(u>>(6*(bytes-1)))); }
    return bytes;
}
/* Decode UTF-8, including surrogate pairs. Embedded NUL is not representable in C settings. */
int FM_JsonDecodeString(const char *s,int n,char *out,int cap)
{
    int i=0,k=0,bytes; unsigned int u;
    while(i<n) {
        if(code_point(s,n,&i,&u)) return -1;
        if(!u && out) return -1;
        bytes=utf8_bytes(u);
        if(out) {
            if(k+bytes>=cap)return -1;
            encode(u,out+k);
        }
        k+=bytes;
    }
    if(out)out[k]=0;
    return k;
}
/* Decoded bytes of a key that decodes into a C string shorter than 128 bytes: what
 * x70_json_string into a 128-byte buffer accepts. -1 otherwise. */
static int key_length(const char *s,int n)
{
    int i=0,k=0; unsigned int u;
    while(i<n){if(code_point(s,n,&i,&u)||!u||(k+=utf8_bytes(u))>=128)return -1;}
    return k;
}
/* Two valid string bodies decode to the same text. UTF-8 encodes each code point one way,
 * so comparing code points compares the decoded bytes, without a buffer for either. */
static int same_text(const char *a,int na,const char *b,int nb)
{
    int i=0,j=0; unsigned int u,v;
    while(i<na&&j<nb){if(code_point(a,na,&i,&u)||code_point(b,nb,&j,&v)||u!=v)return 0;}
    return i==na&&j==nb;
}
int x70_json_string(const struct x70_json *d,int t,char *out,int cap)
{ if(t<0 || t>=d->count || d->tokens[t].type!=JSMN_STRING)return -1; return FM_JsonDecodeString(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,out,cap); }
static int escaped_text(const char *s,int n){int i;for(i=0;i<n;i++)if(s[i]=='\\')return 1;return 0;}
int FM_JsonIsLiteral(const char *s,int n,const char *v) { return (int)strlen(v)==n && !memcmp(s,v,n); }
/* A string token's raw body equals `name` once decoded. A body without an escape decodes to its own
 * bytes (or is invalid), so it compares as raw bytes; only a body with an escape is decoded, one code
 * point at a time against `name`, so callers on stock task stacks hold no decode buffer. Key
 * matching (verify's duplicate check, find, the generated parsers' field dispatch) runs once per key
 * per field: decoding every key there dominated a recipe decode (about 1.5 M instructions). */
int FM_JsonStringEquals(const char *s,int n,const char *name)
{
    int m=(int)strlen(name);
    if(!escaped_text(s,n))return n==m&&m<128&&!memcmp(s,name,(size_t)m)&&FM_JsonDecodeString(s,n,0,0)>=0;
    {int i=0,k=0,bytes;unsigned int u;char b[4];
    if(m>=128)return 0;
    while(i<n){
        if(code_point(s,n,&i,&u)||!u||k+(bytes=encode(u,b))>m||memcmp(name+k,b,(size_t)bytes))return 0;
        k+=bytes;
    }
    return k==m;}
}
int FM_JsonIsNumber(const char *s,int n)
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
 * bytes and a shorter one cannot match; otherwise the decoded texts are compared. */
static int same_key(const struct x70_json *d,int a,int b,int plain)
{
    const jsmntok_t *x=&d->tokens[a],*y=&d->tokens[b];int n=x->end-x->start,m=y->end-y->start;
    if(plain){
        if(m==n)return !memcmp(d->text+x->start,d->text+y->start,(size_t)n);
        if(m<n||!escaped_text(d->text+y->start,m))return 0;
    }
    return same_text(d->text+x->start,n,d->text+y->start,m);
}
static void whitespace(const struct x70_json *d,int *p) {int i=*p;while(i<d->length&&space(d->text[i]))i++;*p=i;}
/* A string body is valid text (decode): a run of plain printable ASCII needs no decoding, so only
 * the rest from the first escape, control or non-ASCII byte is decoded (verify checks every string). */
static int valid_text(const char *s,int n)
{
    int i=0;unsigned char c;
    while(i<n&&(c=(unsigned char)s[i])>=32&&c<127&&c!='"'&&c!='\\')i++;
    return i==n?n:FM_JsonDecodeString(s+i,n-i,0,0);
}
/* Structure and text positions, one level per nesting level. Each level runs on the caller's task
 * stack (the stock timer task for card loads), so it holds no per-object key state: keys are
 * checked afterwards by unique_keys, in one frame. */
#if defined(__arm__) && defined(__ARM_NEON) && defined(__GNUC__) && !defined(__clang__)
/* Camera callbacks may run on stacks without NEON alignment. */
__attribute__((target("general-regs-only")))
#endif
static int verify(struct x70_json *d,int *index,int *pos,int depth)
{
    int t=(*index)++,i,k; jsmntok_t *v;
    if(t>=d->count||depth>X70_JSON_DEPTH)return -1;
    whitespace(d,pos); v=&d->tokens[t];
    if(v->type==JSMN_STRING) { if(v->start!=*pos+1||d->text[*pos]!='"'||valid_text(d->text+v->start,v->end-v->start)<0)return -1; *pos=v->end+1;return 0; }
    if(v->start!=*pos)return -1;
    if(v->type==JSMN_PRIMITIVE) {const char *s=d->text+v->start;int n=v->end-v->start;if(!FM_JsonIsLiteral(s,n,"true")&&!FM_JsonIsLiteral(s,n,"false")&&!FM_JsonIsLiteral(s,n,"null")&&!FM_JsonIsNumber(s,n))return -1;*pos=v->end;return 0;}
    if(v->type!=JSMN_OBJECT&&v->type!=JSMN_ARRAY)return -1;
    if(d->text[(*pos)++]!=(v->type==JSMN_OBJECT?'{':'['))return -1;
    for(i=0;i<v->size;i++) {
        whitespace(d,pos);if(i && d->text[(*pos)++]!=',')return -1;
        if(v->type==JSMN_OBJECT) {
            k=*index;
            if(k>=d->count||d->tokens[k].type!=JSMN_STRING||verify(d,index,pos,depth+1))return -1;
            whitespace(d,pos);if(*pos>=d->length||d->text[(*pos)++]!=':')return -1;
        }
        if(verify(d,index,pos,depth+1))return -1;
    }
    whitespace(d,pos);
    if(*pos>=d->length||d->text[(*pos)++]!=(v->type==JSMN_OBJECT?'}':']')||*pos!=v->end)return -1;
    return 0;
}
/* Every object's keys of a verified document decode to C strings shorter than 128 bytes and differ.
 * Returns the offset of the first bad key's opening quote, or -1. Earlier keys are compared only
 * when one may equal this one: an escaped key (here or before), or a plain one whose raw-byte hash
 * an earlier plain key already set in `seen`. */
static int unique_keys(const struct x70_json *d)
{
    int o,i,k,n,j,prior,plain,escaped_key; unsigned int seen[8],h; const char *c;
    for(o=0;o<d->count;o++){
        if(d->tokens[o].type!=JSMN_OBJECT)continue;
        memset(seen,0,sizeof seen);escaped_key=0;k=o+1;
        for(i=0;i<d->tokens[o].size;i++,k=x70_json_next(d,k+1)){
            c=d->text+d->tokens[k].start;n=d->tokens[k].end-d->tokens[k].start;plain=!escaped_text(c,n);
            /* A plain key is its own text, checked as a string by verify; only an escaped one is decoded here. */
            if(plain?n>=128:key_length(c,n)<0)return d->tokens[k].start-1;
            for(h=0,j=0;j<n;j++)h=h*31u+(unsigned char)c[j];h&=255u;
            if(!plain||escaped_key||seen[h>>5]>>(h&31u)&1u)
                for(prior=o+1;prior<k;prior=x70_json_next(d,prior+1))if(same_key(d,k,prior,plain))return d->tokens[k].start-1;
            seen[h>>5]|=1u<<(h&31u);escaped_key|=!plain;
        }
    }
    return -1;
}
int FM_JsonParse(struct x70_json *doc, const char *text, int length,
                 jsmntok_t *tokens, int capacity, FM_JsonReport report)
{
    jsmn_parser parser;
    int consumed = 0, offset = 0;
    if (report) report("root", 0);
    doc->text = text;
    doc->length = length;
    doc->tokens = tokens;
    doc->count = 0;
    doc->error = 0;
    if (!text || length <= 0 || capacity <= 0) return -1;

    jsmn_init(&parser);
    doc->count = jsmn_parse(&parser, text, (size_t)length, tokens, (unsigned int)capacity);
    if (doc->count > 0 && !verify(doc, &consumed, &offset, 0)) {
        whitespace(doc, &offset);
        if (offset == length && consumed == doc->count) {
            if ((offset = unique_keys(doc)) < 0) return 0;
        }
    }
    doc->error = offset;
    if (report) report("JSON", offset);
    return -1;
}

int FM_JsonTokenEquals(const struct x70_json *d, int t, const char *name)
{
    if (t < 0 || t >= d->count)
        return 0;
    const jsmntok_t *token = &d->tokens[t];
    return token->type == JSMN_STRING &&
           FM_JsonStringEquals(d->text + token->start, token->end - token->start, name);
}

int x70_json_enum(const struct x70_json *d, const char *key,
                  const char *const *names, int count, int *out)
{
    int t = x70_json_find(d, 0, key);
    if (t < 0)
        return 0;
    for (int i = 0; i < count; ++i) {
        if (FM_JsonTokenEquals(d, t, names[i])) {
            *out = i;
            return 1;
        }
    }
    return -22;
}

int x70_json_find(const struct x70_json *d, int object, const char *name)
{
    if (object < 0 || object >= d->count || d->tokens[object].type != JSMN_OBJECT)
        return -1;
    int t = object + 1;
    for (int i = 0; i < d->tokens[object].size; ++i) {
        if (FM_JsonTokenEquals(d, t, name))
            return t + 1;
        t = x70_json_next(d, t + 1);
    }
    return -1;
}

/* Value of the member of `object` whose key decodes to the same text as key token k of the same
 * document; -1 if none. Parsing verified both keys, so neither needs a decode buffer. */
int FM_JsonFindKey(const struct x70_json *d,int object,int k)
{
    int t,i;const jsmntok_t *key=&d->tokens[k];
    if(object<0||d->tokens[object].type!=JSMN_OBJECT||key->type!=JSMN_STRING)return -1;
    t=object+1;for(i=0;i<d->tokens[object].size;i++){
        if(d->tokens[t].type==JSMN_STRING&&same_text(d->text+d->tokens[t].start,d->tokens[t].end-d->tokens[t].start,d->text+key->start,key->end-key->start))return t+1;
        t=x70_json_next(d,t+1);
    }
    return -1;
}
/* JSON Schema integers include exact integral decimal/exponent spellings.
 * Reduce decimal scale before conversion, without floating point rounding. */
int FM_JsonIntegerMagnitude(const char *s,int n,int negative,uint64_t *value)
{
    int i=negative,end=n,total=0,fraction=0,dot=0,exponent=0,exp_negative=0,scale,keep,last_nonzero=0,ordinal=0;
    uint64_t v=0;
    /* limit/10 and limit%10 as constants: no 64-bit division helper (X-Processor Pro
     * mod builds link no compiler runtime; without lib/still-passes/xpp none is provided). */
    const uint64_t limit_tenth=negative?UINT64_C(922337203685477580):UINT64_C(1844674407370955161);
    const unsigned int limit_digit=negative?8u:5u;
    if(!FM_JsonIsNumber(s,n)||negative!=(*s=='-'))return -1;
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
int FM_JsonBoolean(const struct x70_json *d, int t)
{
    if (t < 0 || t >= d->count || d->tokens[t].type != JSMN_PRIMITIVE)
        return -22;
    const jsmntok_t *token = &d->tokens[t];
    const char *word = d->text + token->start;
    int length = token->end - token->start;
    if (FM_JsonIsLiteral(word, length, "true"))
        return 1;
    if (FM_JsonIsLiteral(word, length, "false"))
        return 0;
    return -22;
}

int x70_json_integer(const struct x70_json *d,int t,int *out)
{
    uint64_t v;int neg;const char *s; if(t<0||d->tokens[t].type!=JSMN_PRIMITIVE)return -1;
    s=d->text+d->tokens[t].start;neg=*s=='-';if(FM_JsonIntegerMagnitude(s,d->tokens[t].end-d->tokens[t].start,neg,&v)||v>(neg?UINT64_C(2147483648):UINT64_C(2147483647)))return -1;
    *out=neg?(int)(0u-(unsigned int)v):(int)v;return 0;
}
/* Formatting happens while bytes are emitted: no extra document, tokenization,
 * allocation or second formatting pass. Strings retain their escaped bytes. */
static void writer_byte(struct x70_json_writer *w,char c)
{
    if(w->error)return;
    if(w->length>=w->capacity-1){w->error=1;return;}
    if(w->out)w->out[w->length]=c;
    ++w->length;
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
        if(w->out)memcpy(w->out+w->length,s,n);
        w->length+=n;return;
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

int FM_JsonReadChoices(const struct x70_json *json, const struct FM_JsonChoice *fields,
                       int count, int *values)
{
    int found = 0;
    if (json->tokens[0].type != JSMN_OBJECT)
        return -22;
    for (int i = 0; i < count; ++i) {
        const struct FM_JsonChoice *field = &fields[i];
        values[i] = field->initial;
        int status = x70_json_enum(json, field->key, field->names, field->count, &values[i]);
        if (status < 0 && field->aliases)
            status = x70_json_enum(json, field->key, field->aliases, field->count, &values[i]);
        if (status < 0)
            return -22;
        found += status;
    }
    return found == json->tokens[0].size ? 0 : -22;
}

void FM_JsonWriteStringMember(struct x70_json_writer *w, const char *key, const char *value, int *first)
{
    if (!*first)
        x70_json_text(w, ",");
    *first = 0;
    x70_json_quote(w, key, 128);
    x70_json_text(w, ":");
    x70_json_quote(w, value, 128);
}

int FM_JsonWriteChoices(struct x70_json_writer *w, const struct FM_JsonChoice *fields,
                        int count, const int *values)
{
    int first = 1;
    for (int i = 0; i < count; ++i)
        if ((unsigned int)values[i] >= fields[i].count)
            return -1;
    x70_json_text(w, "{");
    for (int i = 0; i < count; ++i) {
        const struct FM_JsonChoice *field = &fields[i];
        if (values[i] == field->initial)
            continue;
        FM_JsonWriteStringMember(w, field->key, field->names[values[i]], &first);
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

void x70_json_int(struct x70_json_writer *w,int v){char b[11];int i=0;unsigned int n=v<0?0u-(unsigned int)v:(unsigned int)v;if(v<0)x70_json_text(w,"-");do{b[i++]=(char)('0'+n%10);n/=10;}while(n);while(i)x70_json_raw(w,b+--i,1);}
void x70_json_uint64(struct x70_json_writer *w,uint64_t n){char b[20];int i=0;do{b[i++]=(char)('0'+n%10);n/=10;}while(n);while(i)x70_json_raw(w,b+--i,1);}
int x70_json_finish(struct x70_json_writer *w){if(w->pretty&&!w->error)writer_byte(w,'\n');if(w->error||w->length>=w->capacity){if(w->out&&w->capacity>0)w->out[0]=0;return -1;}if(w->out)w->out[w->length]=0;return w->length;}
void x70_json_number(struct x70_json_writer *w,double value)
{
    int whole,part;double positive=value;char digits[6];int i,last=5;
    if(!(value>=-1000000&&value<=1000000)){w->error=1;return;}
    if(value<0){x70_json_text(w,"-");positive=-value;}
    whole=(int)positive;part=(int)((positive-whole)*1000000+0.5);
    if(part==1000000){whole++;part=0;}x70_json_int(w,whole);
    if(part){for(i=5;i>=0;i--){digits[i]=(char)('0'+part%10);part/=10;}while(last>0&&digits[last]=='0')last--;x70_json_text(w,".");x70_json_raw(w,digits,last+1);}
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
