/* Host execution of the exact committed codecs and runtime used on camera. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "x70_json.h"
#include "../generated/codecs.h"
#include "../generated/stock-choice/stock_choice_storage_profiles.generated.h"
static char input[8192],output[8192];
static int emit_raw(struct x70_json_writer *writer,void *context){x70_json_text(writer,context);return 0;}
struct recipe_output {settings_recipe_t value,base;};
static int emit_recipe(struct x70_json_writer *writer,void *context){struct recipe_output *v=context;return json_emit_settings_recipe(&v->value,&v->base,writer);}

static int check_recipe(const char *text,int length){static settings_recipe_t v;return json_parse_settings_recipe_with_len(text,length,&v)?-22:0;}
static int check_film(const char *text,int length){static settings_film_t v;return json_parse_settings_film_with_len(text,length,&v)?-22:0;}

/* A callback cannot overwrite the outer helper's token buffer. */
static int reentry_result;
static int emit_reentrant(struct x70_json_writer *writer,void *context)
{
    char scratch[128];(void)context;
    reentry_result=x70_json_resolve("{}",2,"exr2",scratch,sizeof scratch);
    x70_json_text(writer,"{\"color\":3}");return 0;
}

int main(int argc,char **argv)
{
    int n=(int)fread(input,1,sizeof input-1,stdin),capacity=argc>2?atoi(argv[2]):(int)sizeof output,result=-1;
    if(argc<2||capacity<1||capacity>(int)sizeof output)return 2;
    if(!strcmp(argv[1],"overlay")||!strcmp(argv[1],"edit_recipe")||!strcmp(argv[1],"merge_objects")){
        static char source[8192],old[8192],patch[8192];jsmntok_t tokens[128];struct x70_json d;
        if(x70_json_parse(&d,input,n,tokens,128)||x70_json_string(&d,x70_json_find(&d,0,"source"),source,sizeof source)<0||x70_json_string(&d,x70_json_find(&d,0,"old"),old,sizeof old)<0||x70_json_string(&d,x70_json_find(&d,0,"patch"),patch,sizeof patch)<0){puts("ERROR");return 0;}
        if(!strcmp(argv[1],"edit_recipe")){
            static struct recipe_output v;static char inherited[8192];
            int length=x70_json_inherited(source,(int)strlen(source),"exr2",inherited,sizeof inherited);
            if(length<0||json_parse_settings_recipe_with_len(inherited,length,&v.base)||json_parse_settings_recipe(patch,&v.value)){puts("ERROR");return 0;}
            result=x70_json_edit(source,"exr2",emit_recipe,&v,output,capacity);
        }else if(!strcmp(argv[1],"merge_objects")){
            result=x70_json_overlay(source,(int)strlen(source),patch,(int)strlen(patch),output,capacity);
        }else result=x70_json_edit(source,"exr2",emit_raw,patch,output,capacity);
    }
    else if(!strcmp(argv[1],"workspace")){
        char scratch[128];
        result=x70_json_edit(input,"exr2",emit_reentrant,0,output,capacity);
        if(reentry_result!=-16||x70_json_resolve("{}",2,"exr2",scratch,sizeof scratch)!=2)result=-1;
    }
    else if(!strcmp(argv[1],"resolve"))result=x70_json_resolve(input,n,"exr2",output,capacity);
    else if(!strcmp(argv[1],"check_recipe")||!strcmp(argv[1],"check_film")){
        result=x70_json_file_check(input,n,!strcmp(argv[1],"check_recipe")?check_recipe:check_film);
        if(result>=0){strcpy(output,"{}");result=2;}
    }
#define CODEC(name) else if(!strcmp(argv[1],#name)){settings_##name##_t candidate;if(json_parse_settings_##name##_with_len(input,n,&candidate)){puts("ERROR");return 0;}memset(input,'x',n);result=json_write_settings_##name(&candidate,output,capacity);}
    CODEC(software_nd) CODEC(snap_focus) CODEC(hdmi) CODEC(controls_dial) CODEC(controls_function) CODEC(controls_quick_menu) CODEC(menu) CODEC(screen) CODEC(save_data) CODEC(recipes) CODEC(af) CODEC(recipe) CODEC(film) CODEC(stock_choices) CODEC(stock_choice_storage) CODEC(teleconverter) CODEC(film_icons) CODEC(updates) CODEC(appearance) CODEC(dev_tools)
    CODEC(recipe_editor) CODEC(lut)
#undef CODEC
    if(result<0)puts("ERROR");else puts(output);
    return 0;
}
