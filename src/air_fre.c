#define _GNU_SOURCE
#include "fakejni.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <mntent.h>
#include <errno.h>
#include <time.h>
#include "so_loader.h"
#include "air_input.h"
static const char *fre="com/adobe/fre/FREObject",*context_class="com/adobe/fre/FREContext";
static char obb_path[4096];
static char mount_root[4096];
static jobject event_context;
static char event_data[512];
static jobject mobile_context;
static jobject memory_context;
static jobject activity_wrapper;
static long long memory_check_ms;
static int memory_level;
static int announced_device=-1;
typedef struct {int axis,index;} mobile_control;
static mobile_control controls[512];static int control_count;
typedef struct {int main,version;long long size;} expansion_file;
static expansion_file files[64];static int file_count;
static char *download_key;
static so_module *jni_utils;
int air_fre_init_jni(jobject activity){
 if(jni_utils)return 1;
 jni_utils=so_load("lib/libjniutils.so",NULL);if(!jni_utils){fprintf(stderr,"JNI utils: %s\n",so_error());return 0;}so_run_init(jni_utils);
 jint (*onload)(JavaVM *,void *)=so_sym(jni_utils,"JNI_OnLoad");if(onload&&onload(fj_vm(),NULL)<0)return 0;
 void *set_activity=so_sym(jni_utils,"Java_com_bluemammoth_mobile_MobileExtensionContext_SetActivity");if(!set_activity)return 0;
 jvalue args[]={fj_l(activity)};fj_invoke_native(set_activity,fj_env(),fj_class_define("com/bluemammoth/mobile/MobileExtensionContext",NULL),"(Landroid/app/Activity;)V",args);return 1;
}
static jvalue empty(JNIEnv *e,jobject self,const jvalue *a,void *u){return fj_v();}
static jvalue wrapper_ctor(JNIEnv *e,jobject self,const jvalue *a,void *u){fj_set_long(self,"m_objectPointer",u?a[0].j:fj_get_field(a[0].l,"m_objectPointer","J").j);return fj_v();}
static jobject boolean_object(int value){jobject obj=fj_new_by_name(fre,NULL,NULL);jvalue args[]={fj_z(value)};fj_call_native_a(fre,"FREObjectFromBoolean","(Z)V",obj,args);return obj;}
static jobject string_object(const char *value){jobject obj=fj_new_by_name(fre,NULL,NULL);jvalue args[]={fj_l(fj_string(value))};fj_call_native_a(fre,"FREObjectFromString","(Ljava/lang/String;)V",obj,args);return obj;}
static jobject number_object(double value){jobject obj=fj_new_by_name(fre,NULL,NULL);jvalue args[]={fj_d(value)};fj_call_native_a(fre,"FREObjectFromDouble","(D)V",obj,args);return obj;}
static void set_property(jobject object,const char *name,jobject value){jvalue args[]={fj_l(fj_string(name)),fj_l(value)};fj_call_native_a(fre,"setProperty","(Ljava/lang/String;Lcom/adobe/fre/FREObject;)V",object,args);}
static jobject memory_info(void){
 struct sysinfo info;if(sysinfo(&info))return NULL;
 double available=(double)info.freeram*info.mem_unit,total=(double)info.totalram*info.mem_unit;
 FILE *f=fopen("/proc/meminfo","r");if(f){char line[256];while(fgets(line,sizeof(line),f)){unsigned long long kb;if(sscanf(line,"MemAvailable: %llu kB",&kb)==1){available=kb*1024.0;break;}}fclose(f);}
 if(getenv("AIR_MEMORY_INCLUDE_SWAP")&&atoi(getenv("AIR_MEMORY_INCLUDE_SWAP"))){total+=(double)info.totalswap*info.mem_unit;available+=(double)info.freeswap*info.mem_unit;}
 jobject obj=fj_new_by_name(fre,NULL,NULL);jvalue ctor[]={fj_l(fj_string("Object")),fj_l(NULL)};fj_call_native_a(fre,"FREObjectFromClass","(Ljava/lang/String;[Lcom/adobe/fre/FREObject;)V",obj,ctor);
 set_property(obj,"availableMemory",number_object(available));set_property(obj,"totalMemory",number_object(total));static int logged;if(!logged++){fprintf(stderr,"FRE memory total=%.0f available=%.0f bytes\n",total,available);}return obj;
}
static jobject argument(JNIEnv *e,jobject array,int index){if(!array||index<0||index>=fj_array_len(array))return NULL;return (*e)->GetObjectArrayElement(e,array,index);}
static jobject property(jobject obj,const char *name){jvalue a[]={fj_l(fj_string(name))};return fj_call_native_a(fre,"getProperty","(Ljava/lang/String;)Lcom/adobe/fre/FREObject;",obj,a).l;}
static int as_int(jobject obj){return fj_call_native_a(fre,"getAsInt","()I",obj,NULL).i;}
static const char *as_string(jobject obj){return fj_cstr(fj_call_native_a(fre,"getAsString","()Ljava/lang/String;",obj,NULL).l);}
static expansion_file decode(jobject obj){expansion_file f={0};const char *type=as_string(property(obj,"type"));f.main=type&&!strcmp(type,"main");f.version=as_int(property(obj,"fileVersion"));f.size=(uint32_t)as_int(property(obj,"fileSize"));return f;}
static void filename(expansion_file file,char *out,size_t n){snprintf(out,n,"%s.%d.air.com.ubisoft.brawl.halla.platform.fighting.action.pvp.obb",file.main?"main":"patch",file.version);}
static int delivered(void){if(!file_count)return 0;for(int i=0;i<file_count;i++){char name[256],path[4608];struct stat st;filename(files[i],name,sizeof(name));snprintf(path,sizeof(path),"%s/%s",obb_path,name);if(stat(path,&st)||st.st_size!=files[i].size)return 0;}return 1;}
static void mounted_path(expansion_file file,char *out,size_t size){char name[256];filename(file,name,sizeof(name));snprintf(out,size,"%s/%s",mount_root,name);}
static int is_mounted(const char *path){FILE *table=setmntent("/proc/mounts","r");if(!table)return 0;int found=0;struct mntent *entry;while((entry=getmntent(table)))if(!strcmp(entry->mnt_dir,path)&&!strcmp(entry->mnt_type,"vfat")){found=1;break;}endmntent(table);return found;}
static int run_mount(int unmount,const char *source,const char *target){
 pid_t pid=fork();if(pid<0)return 0;if(!pid){if(unmount)execlp("umount","umount",target,(char *)NULL);else execlp("mount","mount","-t","vfat","-o","loop,ro,nosuid,nodev,noexec",source,target,(char *)NULL);_exit(127);}
 int status;while(waitpid(pid,&status,0)<0){if(errno==EINTR)continue;return 0;}return WIFEXITED(status)&&WEXITSTATUS(status)==0;
}
static void dispatch(jobject context,const char *code,const char *data){fprintf(stderr,"AIR extension event %s context=%llx\n",code,(unsigned long long)fj_get_field(context,"m_objectPointer","J").j);jvalue args[]={fj_l(fj_string(code)),fj_l(fj_string(data))};fj_call_native_a(context_class,"dispatchStatusEventAsync","(Ljava/lang/String;Ljava/lang/String;)V",context,args);}
static void memory_tick(void){
 if(!memory_context)return;
 struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);long long ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
 if(ms<memory_check_ms)return;memory_check_ms=ms+2000;
 struct sysinfo info;if(sysinfo(&info))return;
 unsigned long long available=(unsigned long long)info.freeram*info.mem_unit,total=(unsigned long long)info.totalram*info.mem_unit;
 FILE *file=fopen("/proc/meminfo","r");if(file){char line[256];while(fgets(line,sizeof(line),file)){unsigned long long kb;if(sscanf(line,"MemAvailable: %llu kB",&kb)==1){available=kb*1024;break;}}fclose(file);}
 /* Match the budget reported by getMemoryInfo. A virtual-memory guest must not
  * receive a critical-memory event while that same API reports ample capacity.
  * The external process guard independently protects physical host RAM. */
 unsigned long long host_available=available;
 if(getenv("AIR_MEMORY_INCLUDE_SWAP")&&atoi(getenv("AIR_MEMORY_INCLUDE_SWAP"))){total+=(unsigned long long)info.totalswap*info.mem_unit;available+=(unsigned long long)info.freeswap*info.mem_unit;}
 int level=available<total/10?3:available<total*15/100?2:available<total/5?1:0;
 if(level&&level!=memory_level){const char *names[]={"","running_moderate","running_low","running_critical"};char data[96];snprintf(data,sizeof(data),"{\"level\":\"%s\"}",names[level]);fprintf(stderr,"AIR memory pressure %s: guest_available=%llu host_available=%llu bytes\n",names[level],available,host_available);if(level>=2&&fj_native("com/adobe/air/AndroidActivityWrapper","nativeLowMemoryEvent","()V"))fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeLowMemoryEvent","()V",activity_wrapper);dispatch(memory_context,"memory:lowmemorywarning",data);}
 memory_level=level;
}
void air_fre_tick(void){
 memory_tick();
 if(event_context){jobject context=event_context;event_context=NULL;dispatch(context,"obb:state:changed",event_data);fj_release(context);}
 if(mobile_context){int current=air_input_device();char id[24];if(current!=announced_device){if(announced_device>=0){snprintf(id,sizeof(id),"%d",announced_device);dispatch(mobile_context,"DEVICE_REMOVED",id);}announced_device=current;if(current>=0){snprintf(id,sizeof(id),"%d",current);dispatch(mobile_context,"DEVICE_ADDED",id);}}}
}
static jobject device_array(JNIEnv *env,jobject flags,jobject indices){
 int count=(int)fj_call_native_a("com/adobe/fre/FREArray","getLength","()J",flags,NULL).j;if(count<0||count>512)return NULL;
 for(int i=0;i<count;i++){jvalue index[]={fj_j(i)};jobject axis=fj_call_native_a("com/adobe/fre/FREArray","getObjectAt","(J)Lcom/adobe/fre/FREObject;",flags,index).l;controls[i].axis=fj_call_native_a(fre,"getAsBool","()Z",axis,NULL).z;controls[i].index=as_int(fj_call_native_a("com/adobe/fre/FREArray","getObjectAt","(J)Lcom/adobe/fre/FREObject;",indices,index).l);}
 control_count=count;jobject bytes=fj_new_by_name("com/adobe/fre/FREByteArray",NULL,NULL);jvalue ctor[]={fj_l(fj_string("flash.utils.ByteArray")),fj_l(NULL)};fj_call_native_a(fre,"FREObjectFromClass","(Ljava/lang/String;[Lcom/adobe/fre/FREObject;)V",bytes,ctor);jvalue size[]={fj_j(count)};fj_call_native_a("com/adobe/fre/FREByteArray","setLength","(J)V",bytes,size);return bytes;
}
static void device_tick(JNIEnv *env,jobject bytes){
 const char *type="com/adobe/fre/FREByteArray";fj_call_native_a(type,"acquire","()V",bytes,NULL);jobject buffer=fj_call_native_a(type,"getBytes","()Ljava/nio/ByteBuffer;",bytes,NULL).l;int8_t *data=buffer?(*env)->GetDirectBufferAddress(env,buffer):NULL;jlong size=buffer?(*env)->GetDirectBufferCapacity(env,buffer):0;
 if(data&&size>=control_count)for(int i=0;i<control_count;i++){float value=controls[i].axis?air_input_axis(controls[i].index):air_input_button(controls[i].index);if(value>1)value=1;if(value< -1)value=-1;data[i]=(int8_t)(value*100);}
 fj_call_native_a(type,"release","()V",bytes,NULL);
}
static jvalue call_function(JNIEnv *e,jobject self,const jvalue *a,void *u){
 const char *name=fj_data(self);jobject args=a[1].l;int kind=(int)(intptr_t)fj_data(a[0].l),expansion=kind==2;
 static const char *labels[]={"Unknown","Core","ExpansionFiles","Mobile","GoogleIdentity","InAppBilling","Memory","ApplicationRater"};
 if(kind!=6&&strcmp(name,"MobileExtension_TickDevice"))fprintf(stderr,"FRE %s.%s argc=%d\n",kind>=1&&kind<=7?labels[kind]:labels[0],name,fj_array_len(args));
 if(kind==3){
  if(!strcmp(name,"MobileExtension_Log")){const char *message=as_string(argument(e,args,0));fprintf(stderr,"GAME %s\n",message?message:"(null)");return fj_l(NULL);}
  if(!strcmp(name,"MobileExtension_SubscribeToEvents")){fj_release(mobile_context);mobile_context=fj_global(a[0].l);announced_device=-1;return fj_l(NULL);}
  if(!strcmp(name,"MobileExtension_LoadJNIUtils")){if(!jni_utils){jobject activity=fj_call_native_a(context_class,"getActivity","()Landroid/app/Activity;",a[0].l,NULL).l;air_fre_init_jni(activity);}return fj_l(NULL);}
  if(!strcmp(name,"MobileExtension_GetDeviceName")||!strcmp(name,"MobileExtension_GetInputDeviceInfo"))return fj_l(string_object(air_input_device_name()));
  if(!strcmp(name,"MobileExtension_GetAnalogState"))return fj_l(number_object(air_input_axis(as_int(argument(e,args,1)))));
  if(!strcmp(name,"MobileExtension_GetDigitalState"))return fj_l(number_object(air_input_button(as_int(argument(e,args,1)))));
  if(!strcmp(name,"MobileExtension_AddDeviceStateArray"))return fj_l(device_array(e,argument(e,args,1),argument(e,args,2)));
  if(!strcmp(name,"MobileExtension_TickDevice")){device_tick(e,argument(e,args,1));return fj_l(NULL);}
  fprintf(stderr,"MOBILE function pending: %s\n",name);return fj_l(NULL);
 }
 if(!strcmp(name,"version"))return fj_l(string_object("2.0"));
 if(!strcmp(name,"implementation"))return fj_l(string_object("Android"));
 if(!strcmp(name,"isSupported"))return fj_l(boolean_object(kind!=4&&kind!=5&&kind!=7));
 if(kind==6){if(!strcmp(name,"getMemoryInfo"))return fj_l(memory_info());if(!strcmp(name,"startMonitoringMemory")){fj_release(memory_context);memory_context=fj_global(a[0].l);memory_check_ms=0;memory_level=0;return fj_l(NULL);}if(!strcmp(name,"stopMonitoringMemory")){fj_release(memory_context);memory_context=NULL;return fj_l(NULL);}fprintf(stderr,"Unknown memory function: %s\n",name);return fj_l(NULL);}
 if(kind==7)return fj_l(boolean_object(0));
 if(kind==4||kind==5){fprintf(stderr,"Google service unavailable: Google Play identity/billing service is absent\n");return fj_l(boolean_object(0));}
 if(!strcmp(name,"hasAuthorisation")||!strcmp(name,"requestAuthorisation"))return fj_l(boolean_object(access(obb_path,R_OK|W_OK)==0));
 if(!strcmp(name,"authorisationStatus"))return fj_l(string_object(access(obb_path,R_OK|W_OK)==0?"authorised":"denied"));
 if(!strcmp(name,"setup")){const char *key=as_string(argument(e,args,0));free(download_key);download_key=key?strdup(key):NULL;return fj_l(NULL);}
 if(!strcmp(name,"addExpansionFile")){expansion_file f=decode(argument(e,args,0));fprintf(stderr,"FRE OBB main=%d version=%d bytes=%lld\n",f.main,f.version,f.size);if(file_count>=64)return fj_l(boolean_object(0));for(int i=0;i<file_count;i++)if(files[i].main==f.main&&files[i].version==f.version)return fj_l(boolean_object(0));files[file_count++]=f;return fj_l(boolean_object(1));}
 if(!strcmp(name,"removeAllExpansionFiles")){file_count=0;return fj_l(NULL);}
 if(!strcmp(name,"removeExpansionFile")){expansion_file f=decode(argument(e,args,0));for(int i=0;i<file_count;i++)if(files[i].main==f.main&&files[i].version==f.version){files[i]=files[--file_count];break;}return fj_l(NULL);}
 if(!strcmp(name,"expansionFilesDelivered"))return fj_l(boolean_object(delivered()));
 if(!strcmp(name,"getPathForExpansionFiles"))return fj_l(string_object(obb_path));
 if(!strcmp(name,"getFilenameForExpansionFile")){expansion_file f=decode(argument(e,args,0));char name[256];filename(f,name,sizeof(name));return fj_l(string_object(name));}
 if(!strcmp(name,"setDownloadFlags"))return fj_l(NULL);
 if(!strncmp(name,"obbUtils_",9)){
  expansion_file file=decode(argument(e,args,0));char path[4608],source[4608],base[256];mounted_path(file,path,sizeof(path));filename(file,base,sizeof(base));snprintf(source,sizeof(source),"%s/%s",obb_path,base);
  if(!strcmp(name,"obbUtils_isMounted"))return fj_l(boolean_object(is_mounted(path)));
  if(!strcmp(name,"obbUtils_getMountedPath"))return fj_l(is_mounted(path)?string_object(path):NULL);
  int unmount=!strcmp(name,"obbUtils_unmount");
  if(!unmount&&strcmp(name,"obbUtils_mount"))return fj_l(boolean_object(0));
  if(!unmount){struct stat st;if(stat(source,&st)||st.st_size!=file.size)return fj_l(boolean_object(0));mkdir(path,0755);if(is_mounted(path))return fj_l(boolean_object(0));}
  else if(!is_mounted(path))return fj_l(boolean_object(0));
  int ok=run_mount(unmount,source,path);fprintf(stderr,"OBB %s %s result=%d\n",unmount?"unmount":"mount",path,ok);
  snprintf(event_data,sizeof(event_data),"{\"file\":{\"type\":\"%s\",\"fileVersion\":%d,\"fileSize\":%lld},\"state\":%d}",file.main?"main":"patch",file.version,file.size,ok?(unmount?2:1):(unmount?22:21));fj_release(event_context);event_context=fj_global(a[0].l);
  return fj_l(boolean_object(1));
 }
 if(!strcmp(name,"download")){if(delivered())return fj_l(boolean_object(0));fprintf(stderr,"FRE DOWNLOAD unavailable: Google Play LVL/download service is not connected on this Linux host. No download was reported as successful.\n");return fj_l(boolean_object(0));}
 fprintf(stderr,"FRE function not implemented: %s\n",name);fj_throw(e,"java/lang/UnsupportedOperationException",name);return fj_l(NULL);
}
static jvalue visit(JNIEnv *e,jobject self,const jvalue *a,void *u){
 static const char *core[]={"isSupported","version","implementation"};
 static const char *expansion[]={"isSupported","version","implementation","hasAuthorisation","authorisationStatus","requestAuthorisation","setup","addExpansionFile","removeExpansionFile","removeAllExpansionFiles","expansionFilesDelivered","getPathForExpansionFiles","getFilenameForExpansionFile","setDownloadFlags","download","pause","resume","stop","zipUtils_unzip","obbUtils_isMounted","obbUtils_getMountedPath","obbUtils_mount","obbUtils_unmount"};
 static const char *mobile[]={"MobileExtension_MoveTaskToBack","MobileExtension_SubscribeToEvents","MobileExtension_GetDeviceName","MobileExtension_GetInputDeviceInfo","MobileExtension_GetAnalogState","MobileExtension_GetDigitalState","MobileExtension_AddDeviceStateArray","MobileExtension_TickDevice","MobileExtension_LoadJNIUtils","MobileExtension_Log"};
 static const char *identity[]={"isSupported","version","implementation","setup","isSignedIn","signIn","signInSilently","signOut","getUser","disconnect","getToken"};
 static const char *memory[]={"isSupported","version","implementation","startMonitoringMemory","stopMonitoringMemory","getMemoryInfo"};
 int kind=(int)(intptr_t)fj_data(self),exp=kind==2;int count=kind==6?6:kind==4?11:kind==3?10:exp?23:3;const char **names=kind==6?memory:kind==4?identity:kind==3?mobile:exp?expansion:core;
 jvalue size_args[]={a[0],fj_i(count)};fj_call_native_a(context_class,"registerFunctionCount","(JI)V",self,size_args);
 for(int i=0;i<count;i++){jobject function=fj_new_by_name("portmaster/air/FREFunction",(void *)names[i],NULL);jvalue bind[]={a[0],fj_l(fj_string(names[i])),fj_l(function)};fj_call_native_a(context_class,"registerFunction","(JLjava/lang/String;Lcom/adobe/fre/FREFunction;)V",self,bind);}
 return fj_v();
}
static jvalue create_context(JNIEnv *e,jobject self,const jvalue *a,void *u){return fj_l(fj_new_by_name("portmaster/air/FREContext",u,NULL));}
void air_fre_setup(const char *root,jobject wrapper){
 activity_wrapper=fj_global(wrapper);
 fj_class_define(context_class,NULL);fj_class_define(fre,NULL);
 fj_field_define(context_class,"m_objectPointer","J",0,fj_j(0));
 fj_field_define(fre,"m_objectPointer","J",0,fj_j(0));
 fj_field_define("com/adobe/fre/FREObject$CFREObjectWrapper","m_objectPointer","J",0,fj_j(0));
 snprintf(obb_path,sizeof(obb_path),"%s/data/obb",root);mkdir(obb_path,0755);
 snprintf(mount_root,sizeof(mount_root),"%s/data/obb-mount",root);mkdir(mount_root,0755);
 fj_method_define("com/adobe/fre/FREObject$CFREObjectWrapper","<init>","(J)V",0,wrapper_ctor,(void *)1);
 fj_method_define(fre,"<init>","(Lcom/adobe/fre/FREObject$CFREObjectWrapper;)V",0,wrapper_ctor,NULL);
 fj_class_define("com/adobe/fre/FREArray",fre);fj_method_define("com/adobe/fre/FREArray","<init>","(Lcom/adobe/fre/FREObject$CFREObjectWrapper;)V",0,wrapper_ctor,NULL);
 fj_class_define("com/adobe/fre/FREByteArray",fre);fj_method_define("com/adobe/fre/FREByteArray","<init>","(Lcom/adobe/fre/FREObject$CFREObjectWrapper;)V",0,wrapper_ctor,NULL);
 fj_field_define("com/adobe/fre/FREByteArray","m_dataPointer","J",0,fj_j(0));
 fj_class_define("portmaster/air/FREContext",context_class);fj_method_define("portmaster/air/FREContext","VisitFunctions","(J)V",0,visit,NULL);fj_method_define("portmaster/air/FREContext","dispose","()V",0,empty,NULL);
 fj_class_define("portmaster/air/FREFunction",NULL);fj_class_implements("portmaster/air/FREFunction","com/adobe/fre/FREFunction");fj_method_define("portmaster/air/FREFunction","call","(Lcom/adobe/fre/FREContext;[Lcom/adobe/fre/FREObject;)Lcom/adobe/fre/FREObject;",0,call_function,NULL);
 const char *extensions[]={"com/distriqt/extension/core/CoreExtension","com/distriqt/extension/expansionfiles/ExpansionFilesExtension","com/bluemammoth/mobile/MobileExtension","com/distriqt/extension/googleidentity/GoogleIdentityExtension","com/distriqt/extension/inappbilling/InAppBillingExtension","com/distriqt/extension/memory/MemoryExtension","com/distriqt/extension/applicationrater/ApplicationRaterExtension"};
 for(int i=0;i<7;i++){fj_method_define(extensions[i],"<init>","()V",0,empty,NULL);fj_method_define(extensions[i],"initialize","()V",0,empty,NULL);fj_method_define(extensions[i],"createContext","(Ljava/lang/String;)Lcom/adobe/fre/FREContext;",0,create_context,(void *)(intptr_t)(i+1));fj_method_define(extensions[i],"dispose","()V",0,empty,NULL);}
}
