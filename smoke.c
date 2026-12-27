// Exercise the modified metadata and both P/Invoke methods with the game's Mono.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

typedef void *P;
#define LOAD(type, name, args) type (*name) args = dlsym(lib, #name); assert(name)
int main(int argc, char **argv) {
    assert(argc == 4 || argc == 5);
    P lib = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {fprintf(stderr,"%s\n",dlerror());return 1;}
    LOAD(void, mono_set_assemblies_path, (const char *));
    LOAD(P, mono_jit_init_version, (const char *,const char *));
    LOAD(P, mono_domain_assembly_open, (P,const char *));
    LOAD(P, mono_assembly_get_image, (P));
    LOAD(P, mono_class_from_name, (P,const char *,const char *));
    LOAD(P, mono_class_get_method_from_name, (P,const char *,int));
    LOAD(P, mono_runtime_invoke, (P,P,P *,P *));
    LOAD(P, mono_string_new, (P,const char *));
    LOAD(P, mono_object_unbox, (P));
    LOAD(P, mono_get_method, (P,unsigned,P));
    LOAD(const char *, mono_method_get_name, (P));
    LOAD(P, mono_method_get_header, (P));
    mono_set_assemblies_path(argv[2]);
    P domain = mono_jit_init_version("smoke","v2.0.50727");assert(domain);
    P assembly = mono_domain_assembly_open(domain,argv[3]);assert(assembly);
    P image = mono_assembly_get_image(assembly);
    P klass = mono_class_from_name(image,"","OC2Native");assert(klass);
    int ids[] = {3819,3826,4020};
    for (int i=0;i<3;i++) {
        P method=mono_get_method(image,0x6000000+ids[i],NULL);
        assert(method && mono_method_get_header(method));
        fprintf(stderr,"Loaded %s\n",mono_method_get_name(method));
    }
    P bind = mono_class_get_method_from_name(klass,"oc_bind",2);
    P read = mono_class_get_method_from_name(klass,"oc_read",3);
    assert(bind && read);
    int id=2, axis=0, button=0;
    P args[]={&id,mono_string_new(domain,"Microsoft GamePad-1")},exc=NULL;
    P result=mono_runtime_invoke(bind,NULL,args,&exc);
    assert(!exc && result && *(int*)mono_object_unbox(result)==1);
    args[1]=mono_string_new(domain,"Wireless Controller");
    result=mono_runtime_invoke(bind,NULL,args,&exc);
    assert(!exc && result && *(int*)mono_object_unbox(result)==0);
    id = 0;
    P input[]={&id,&axis,&button};
    result=mono_runtime_invoke(read,NULL,input,&exc);
    assert(!exc && result && *(float*)mono_object_unbox(result)==-2.0f);
    if (argc == 5) {
        LOAD(P, mono_method_get_class, (P));
        LOAD(P, mono_object_new, (P, P));
        LOAD(P, mono_class_get_field_from_name, (P, const char *));
        LOAD(void, mono_field_set_value, (P, P, P));
        P detect = mono_get_method(image,0x6000000+4020,NULL);
        P manager = mono_object_new(domain,mono_method_get_class(detect));
        id = 2;
        mono_runtime_invoke(detect,manager,args,&exc);
        assert(!exc); // a physical pad must return before accessing manager state
        puts("Physical device ignored");
        P setter = mono_get_method(image,0x6000000+4002,NULL);
        P device = mono_object_new(domain,mono_method_get_class(setter));
        P setter_args[] = {&id}, source_args[] = {device};
        const char *fields[] = {"AnalogId", "ButtonId"};
        for (int i=0;i<2;++i) {
            P method = mono_get_method(image,0x6000000+ids[i],NULL);
            P cls = mono_method_get_class(method);
            P source = mono_object_new(domain,cls);
            P field = mono_class_get_field_from_name(cls,fields[i]);
            assert(field);
            mono_field_set_value(source,field,&axis);
            for (id=2;id<=3;++id) {
                mono_runtime_invoke(setter,device,setter_args,&exc);
                assert(!exc);
                result = mono_runtime_invoke(method,source,source_args,&exc);
                assert(!exc && result);
                if (i) assert(*(unsigned char*)mono_object_unbox(result)==(id==2));
                else assert(*(float*)mono_object_unbox(result)==(id==2?-0.625f:0.875f));
            }
        }
        puts("Patched axis and button methods passed");
    }
    puts("Mono bridge passed");
    return 0;
}
