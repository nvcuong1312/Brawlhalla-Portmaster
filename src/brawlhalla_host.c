#include <stdio.h>
#include "so_loader.h"
#include "android_shims.h"
#include "egl_glue.h"
#include "fakejni.h"
#include "air_files.h"
#include "air_egl.h"
#include "air_fre.h"
#include "air_input.h"
#include "air_alloc.h"
#include "sles_min.h"
#include <math.h>
#include <stdlib.h>
#include <sys/random.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <ucontext.h>
#include <execinfo.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <sys/sysinfo.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <sched.h>
#include <stdarg.h>
#include <dlfcn.h>
static int (*file_open[2])(const char *,int,...);
static FILE *(*file_fopen[2])(const char *,const char *);
static unsigned file_trace_count;
static void trace_path(const char *api,const char *path,int ok,int error){if(__atomic_fetch_add(&file_trace_count,1,__ATOMIC_RELAXED)<1024)fprintf(stderr,"AIR FILE %s result=%d errno=%d %s\n",api,ok,error,path?path:"(null)");}
static int traced_open(int kind,const char *path,int flags,mode_t mode){int result=file_open[kind](path,flags,mode),error=errno;trace_path(kind?"open64":"open",path,result>=0,result<0?error:0);errno=error;return result;}
static int trace_open(const char *path,int flags,...){mode_t mode=0;if(flags&O_CREAT){va_list ap;va_start(ap,flags);mode=va_arg(ap,int);va_end(ap);}return traced_open(0,path,flags,mode);}
static int trace_open64(const char *path,int flags,...){mode_t mode=0;if(flags&O_CREAT){va_list ap;va_start(ap,flags);mode=va_arg(ap,int);va_end(ap);}return traced_open(1,path,flags,mode);}
static FILE *traced_fopen(int kind,const char *path,const char *mode){FILE *result=file_fopen[kind](path,mode);int error=errno;trace_path(kind?"fopen64":"fopen",path,result!=NULL,result?0:error);errno=error;return result;}
static FILE *trace_fopen(const char *path,const char *mode){return traced_fopen(0,path,mode);}
static FILE *trace_fopen64(const char *path,const char *mode){return traced_fopen(1,path,mode);}
static const so_shim file_shims[]={{"open",(void *)trace_open},{"open64",(void *)trace_open64},{"fopen",(void *)trace_fopen},{"fopen64",(void *)trace_fopen64},{NULL,NULL}};
static void setup_file_trace(void){if(!getenv("AIR_TRACE_FILES")||!atoi(getenv("AIR_TRACE_FILES")))return;const char *names[]={"open","open64","fopen","fopen64"};for(int i=0;i<4;i++){void *fn=NULL;for(const so_shim *entry=bionic_compat_table();entry->name;entry++)if(!strcmp(entry->name,names[i])){fn=entry->fn;break;}if(!fn)fn=dlsym(RTLD_DEFAULT,names[i]);if(i<2)file_open[i]=fn;else file_fopen[i-2]=fn;if(!fn)abort();}so_add_shims(file_shims);}
typedef struct {long long due;unsigned long long sequence;int a,b;jobject handler;int kind;} air_timer;
static air_timer timers[4096];static int timer_count;static pthread_mutex_t timer_lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned long long timer_sequence;
static int memory_fd=-1;
static volatile sig_atomic_t stop_requested;
static void request_stop(int sig){stop_requested=sig;}
static long long milliseconds(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000LL+t.tv_nsec/1000000;}
static jvalue enqueue_timer(JNIEnv *env,jobject self,const jvalue *a,void *data){
 pthread_mutex_lock(&timer_lock);if(timer_count>=4096){fprintf(stderr,"Timer queue overflow\n");abort();}
 timers[timer_count++]=(air_timer){milliseconds()+(a[0].i>0?a[0].i:0),timer_sequence++,a[1].i,a[2].i,fj_global(a[3].l)};pthread_mutex_unlock(&timer_lock);return fj_v();
}
static void enqueue_window(int kind,int a,int b,jobject view){pthread_mutex_lock(&timer_lock);if(timer_count>=4096)abort();timers[timer_count++]=(air_timer){milliseconds(),timer_sequence++,a,b,view,kind};pthread_mutex_unlock(&timer_lock);}
static void event_loop(void){
 const char *duration=getenv("AIR_TEST_SECONDS");long seconds=duration?strtol(duration,NULL,10):30;if(seconds<1||seconds>3600)seconds=30;
 int unlimited=getenv("AIR_RUN_FOREVER")&&atoi(getenv("AIR_RUN_FOREVER"));jobject handler=fj_new_by_name("com/adobe/air/customHandler",NULL,NULL);long long begin=milliseconds(),end=begin+seconds*1000;int delivered=0;fprintf(stderr,"AIR event loop start seconds=%ld unlimited=%d\n",seconds,unlimited);
 while(!stop_requested&&(unlimited||milliseconds()<end)){air_timer timer={0};int found=0;pthread_mutex_lock(&timer_lock);
  int best=-1;long long now=milliseconds();for(int i=0;i<timer_count;i++)if(timers[i].due<=now&&(best<0||timers[i].due<timers[best].due||(timers[i].due==timers[best].due&&timers[i].sequence<timers[best].sequence)))best=i;
  if(best>=0){timer=timers[best];timers[best]=timers[--timer_count];found=1;}
  pthread_mutex_unlock(&timer_lock);fj_push_frame();air_input_poll();air_fre_tick();if(air_input_quit()){fj_pop_frame();break;}if(!found){fj_pop_frame();usleep(1000);continue;}
  if(timer.kind==1){jvalue args[]={fj_i(timer.a)};fj_call_native_a("com/adobe/air/AIRWindowSurfaceView","nativeOnFormatChangeListener","(I)V",timer.handler,args);}
  else if(timer.kind==2){jvalue args[]={fj_i(timer.a),fj_i(timer.b),fj_z(1)};fj_call_native_a("com/adobe/air/AIRWindowSurfaceView","nativeOnSizeChangedListener","(IIZ)V",timer.handler,args);}
  else if(timer.kind==3)fj_call_native("com/adobe/air/AIRWindowSurfaceView","nativeForceReDraw","()V",timer.handler);
  else{jvalue args[]={fj_i(timer.a),fj_i(timer.b)};fj_call_native_a("com/adobe/air/customHandler","callTimeoutFunction","(II)V",timer.handler?timer.handler:handler,args);fj_release(timer.handler);}fj_pop_frame();delivered++;
 }
 fprintf(stderr,"AIR event loop delivered %d timers elapsed_ms=%lld signal=%d quit=%d\n",delivered,milliseconds()-begin,(int)stop_requested,air_input_quit());
}
static void crash(int sig,siginfo_t *info,void *context){
 static volatile sig_atomic_t crashing;if(crashing++)_exit(128+sig);
 ucontext_t *uc=context;uintptr_t bias=0;uintptr_t pc=uc->uc_mcontext.pc;
 const char *module=so_module_at((void *)pc,&bias);
 fprintf(stderr,"AIR SIGNAL %d tid=%ld address=%p pc=%p module=%s offset=%lx\n",sig,syscall(SYS_gettid),info->si_addr,(void *)pc,module?module:"host",(unsigned long)(pc-bias));
 for(int i=0;i<31;i++){uintptr_t reg=uc->uc_mcontext.regs[i],base=0;const char *owner=so_module_at((void *)reg,&base);fprintf(stderr,"x%d=%lx%s%s%s%lx\n",i,(unsigned long)reg,owner?" ":"",owner?owner:"",owner?"+":" ",(unsigned long)(owner?reg-base:0));}
 for(int k=0;k<2;k++){uintptr_t address=uc->uc_mcontext.regs[k?22:0],words[20];if(pread(memory_fd,words,sizeof(words),(off_t)address)==sizeof(words))for(int i=0;i<20;i++)fprintf(stderr,"DATA x%d+%x = %lx\n",k?22:0,i*8,(unsigned long)words[i]);}
 air_alloc_dump(uc->uc_mcontext.regs[0]);
 uintptr_t fp=uc->uc_mcontext.regs[29],sp=uc->uc_mcontext.sp;
 for(int i=0;i<28&&fp>=sp&&fp<sp+16*1024*1024&&!(fp&15);i++){uintptr_t frame[2],base=0;if(pread(memory_fd,frame,sizeof(frame),(off_t)fp)!=sizeof(frame))break;const char *owner=so_module_at((void *)frame[1],&base);fprintf(stderr,"FRAME %d fp=%lx lr=%lx %s+%lx\n",i,(unsigned long)fp,(unsigned long)frame[1],owner?owner:"host",(unsigned long)(frame[1]-base));if(frame[0]<=fp)break;fp=frame[0];}
 _exit(128+sig);
}
static jvalue constant_string(JNIEnv *env,jobject self,const jvalue *a,void *data){return fj_l(fj_string(data));}
static jvalue constant_object(JNIEnv *env,jobject self,const jvalue *a,void *data){return fj_l((*env)->NewLocalRef(env,data));}
static jvalue constant_int(JNIEnv *env,jobject self,const jvalue *a,void *data){return fj_i((int)(intptr_t)data);}
static jvalue noop(JNIEnv *env,jobject self,const jvalue *a,void *data){return fj_v();}
static jvalue load_class(JNIEnv *env,jobject self,const jvalue *a,void *data){const char *name=fj_cstr(a[0].l);return fj_l(name?fj_class_define(name,NULL):NULL);}
static jvalue native_library(JNIEnv *env,jobject self,const jvalue *a,void *data){
 const char *name=fj_cstr(a[1].l);char path[4096];
 if(!name||strchr(name,'/')||strstr(name,".."))return fj_l(NULL);
 snprintf(path,sizeof(path),"%s/%s",(char *)data,name);return fj_l(access(path,R_OK)==0?fj_string(path):NULL);
}
static jvalue asset_exists(JNIEnv *env,jobject self,const jvalue *a,void *data){const char *name=fj_cstr(a[0].l);char path[4096];if(!name||strstr(name,".."))return fj_z(0);snprintf(path,sizeof(path),"%s/%s",(char *)data,name);return fj_z(access(path,F_OK)==0);}
static jvalue asset_size(JNIEnv *env,jobject self,const jvalue *a,void *data){const char *name=fj_cstr(a[0].l);char path[4096];struct stat st;if(!name||strstr(name,".."))return fj_j(0);snprintf(path,sizeof(path),"%s/%s",(char *)data,name);return fj_j(stat(path,&st)==0?st.st_size:0);}
static jvalue package_context(JNIEnv *env,jobject self,const jvalue *a,void *data){
 const char *name=fj_cstr(a[0].l);
 if(name && !strcmp(name,"air.com.ubisoft.brawl.halla.platform.fighting.action.pvp"))return fj_l((*env)->NewLocalRef(env,data));
 fj_throw(env,"android/content/pm/PackageManager$NameNotFoundException",name?name:"");return fj_l(NULL);
}
static jvalue system_service(JNIEnv *env,jobject self,const jvalue *a,void *data){const char *name=fj_cstr(a[0].l);return fj_l(name&&!strcmp(name,"audio")?(*env)->NewLocalRef(env,data):NULL);}
static jvalue audio_property(JNIEnv *env,jobject self,const jvalue *a,void *data){const char *name=fj_cstr(a[0].l);if(!name)return fj_l(NULL);if(!strcmp(name,"android.media.property.OUTPUT_SAMPLE_RATE"))return fj_l(fj_string("48000"));if(!strcmp(name,"android.media.property.OUTPUT_FRAMES_PER_BUFFER"))return fj_l(fj_string("512"));return fj_l(NULL);}
static int start_air(so_module *module){
 cpu_set_t available;CPU_ZERO(&available);int processors=0;
 if(!sched_getaffinity(0,sizeof(available),&available)){processors=CPU_COUNT(&available);const char *limit_text=getenv("AIR_CPU_LIMIT");int limit=limit_text?atoi(limit_text):0;if(limit>0&&limit<processors){cpu_set_t selected;CPU_ZERO(&selected);int used=0;for(int i=0;i<CPU_SETSIZE&&used<limit;i++)if(CPU_ISSET(i,&available)){CPU_SET(i,&selected);used++;}if(!sched_setaffinity(0,sizeof(selected),&selected))processors=used;}}
 if(processors<1)processors=(int)sysconf(_SC_NPROCESSORS_ONLN);
 static char cwd[2048],descriptor[2300],assets[2200],data[2200],cache[2200],core[2200];getcwd(cwd,sizeof(cwd));
 snprintf(descriptor,sizeof(descriptor),"%s/assets/META-INF/AIR/application.xml",cwd);
 snprintf(assets,sizeof(assets),"%s/assets",cwd);snprintf(data,sizeof(data),"%s/data",cwd);snprintf(cache,sizeof(cache),"%s/cache",cwd);snprintf(core,sizeof(core),"%s/lib/libCore.so",cwd);
 const char *entry="com/adobe/air/Entrypoints",*wrapper="com/adobe/air/AndroidActivityWrapper";
 fj_method_define(entry,"registerCallback","(IIILandroid/os/Handler;)V",1,enqueue_timer,NULL);
 int width=ANativeWindow_getWidth(android_window_get()),height=ANativeWindow_getHeight(android_window_get());
 const char *screen="com/adobe/air/SystemCapabilities";
 const char *width_methods[]={"GetRealScreenHRes","GetScreenHRes"},*height_methods[]={"GetRealScreenVRes","GetScreenVRes"};
 for(int i=0;i<2;i++){fj_method_define(screen,width_methods[i],"(Landroid/content/Context;)I",1,constant_int,(void *)(intptr_t)width);fj_method_define(screen,height_methods[i],"(Landroid/content/Context;)I",1,constant_int,(void *)(intptr_t)height);}
 fj_method_define(screen,"GetScreenDPI","(Landroid/content/Context;)I",1,constant_int,(void *)160);
 fj_method_define(screen,"GetBitsPerPixel","(Landroid/content/Context;)I",1,constant_int,(void *)32);
 fj_method_define(screen,"HasTrackBall","(Landroid/content/Context;)Z",1,constant_int,NULL);
 const char *view_class="com/adobe/air/AIRWindowSurfaceView";
 fj_method_define(view_class,"getVisibleBoundWidth","()I",0,constant_int,(void *)(intptr_t)width);fj_method_define(view_class,"getVisibleBoundHeight","()I",0,constant_int,(void *)(intptr_t)height);
 fj_method_define(view_class,"getIsFullScreen","()Z",0,constant_int,(void *)1);fj_method_define(view_class,"setFullScreen","()V",0,noop,NULL);fj_method_define(view_class,"setMultitouchMode","(I)V",0,noop,NULL);
 fj_method_define("com/adobe/air/utils/Utils","GetExternalStorageDirectory","()Ljava/lang/String;",1,constant_string,data);
 fj_method_define("com/adobe/air/ApplicationFileManager","getAppRoot","()Ljava/lang/String;",1,constant_string,assets);
 fj_method_define("com/adobe/air/ApplicationFileManager","getAndroidAppDataPath","()Ljava/lang/String;",1,constant_string,data);
 fj_method_define("com/adobe/air/ApplicationFileManager","fileExists","(Ljava/lang/String;)Z",0,asset_exists,assets);
 fj_method_define("com/adobe/air/ApplicationFileManager","getLSize","(Ljava/lang/String;)J",0,asset_size,assets);
 fj_method_define("com/adobe/air/ApplicationFileManager","<init>","()V",0,noop,NULL);fj_method_define("com/adobe/air/AIRFileUtils","<init>","()V",0,noop,NULL);
 static char cpus[32],memory[40];struct sysinfo si;sysinfo(&si);snprintf(cpus,sizeof(cpus),"%d",processors);unsigned long long budget=(unsigned long long)si.totalram*si.mem_unit;if(getenv("AIR_RUNTIME_MEMORY_INCLUDE_SWAP")&&atoi(getenv("AIR_RUNTIME_MEMORY_INCLUDE_SWAP")))budget+=(unsigned long long)si.totalswap*si.mem_unit;snprintf(memory,sizeof(memory),"%llu kB",budget/1024);fprintf(stderr,"AIR memory physical=%llu swap=%llu runtime total=%llu cpus=%d\n",(unsigned long long)si.totalram*si.mem_unit,(unsigned long long)si.totalswap*si.mem_unit,budget,processors);
 fj_method_define("com/adobe/air/utils/DeviceInfo","getCPUCount","()Ljava/lang/String;",1,constant_string,cpus);fj_method_define("com/adobe/air/utils/DeviceInfo","getTotalMemory","()Ljava/lang/String;",1,constant_string,memory);fj_method_define("com/adobe/air/utils/DeviceInfo","getHardwareInfo","()Ljava/lang/String;",1,constant_string,"aarch64 Linux");
 fj_method_define("com/adobe/air/AndroidCamera","areAnyCamerasSupportedOnDevice","()Z",1,constant_int,NULL);fj_method_define("com/adobe/air/AndroidCamera","areMultipleCamerasSupportedOnDevice","()Z",1,constant_int,NULL);
 fj_method_define("com/harman/services/AIRRuntimeCheck","getBuildModel","()Ljava/lang/String;",1,constant_string,"TrimUI Brick");fj_method_define("com/harman/services/AIRRuntimeCheck","removeSplash","()V",1,noop,NULL);
 fj_method_define(wrapper,"IsGamePreviewMode","()Z",0,constant_int,NULL);
 fj_method_define(entry,"getRuntimeDataDirectory","()Ljava/lang/String;",1,constant_string,data);
 fj_method_define(entry,"getAppCacheDirectory","()Ljava/lang/String;",1,constant_string,cache);
 fj_method_define(entry,"getPackageName","()Ljava/lang/String;",1,constant_string,"air.com.ubisoft.brawl.halla.platform.fighting.action.pvp");
 fj_method_define(entry,"GetLibCorePath","()Ljava/lang/String;",0,constant_string,core);
 fj_method_define(wrapper,"GetLibCorePath","()Ljava/lang/String;",0,constant_string,core);
 fj_class_define("android/content/Context",NULL);fj_class_define("android/app/Activity","android/content/Context");fj_class_define("android/app/NativeActivity","android/app/Activity");fj_class_define("android/app/Application","android/content/Context");
 jobject context=fj_new_by_name("android/app/Activity",NULL,NULL),view=fj_new_by_name("com/adobe/air/AIRWindowSurfaceView",NULL,NULL);
 jobject app=fj_new_by_name("android/app/Application",NULL,NULL),aw=fj_new_by_name(wrapper,NULL,NULL);
 jobject info=fj_new_by_name("android/content/pm/ApplicationInfo",NULL,NULL);static char libs[2200],apk[2200];snprintf(libs,sizeof(libs),"%s/lib",cwd);snprintf(apk,sizeof(apk),"%s/base.apk",cwd);
 fj_set_obj(info,"nativeLibraryDir","Ljava/lang/String;",fj_string(libs));fj_set_obj(info,"sourceDir","Ljava/lang/String;",fj_string(apk));fj_set_obj(info,"dataDir","Ljava/lang/String;",fj_string(data));fj_set_obj(info,"packageName","Ljava/lang/String;",fj_string("air.com.ubisoft.brawl.halla.platform.fighting.action.pvp"));
 fj_set_int(info,"flags",0x20000004); /* APK manifest: hardwareAccelerated=true; executable code present. */
 jobject package_manager=fj_new_by_name("android/content/pm/PackageManager",NULL,NULL);
 fj_method_define("android/content/Context","getPackageManager","()Landroid/content/pm/PackageManager;",0,constant_object,package_manager);
 fj_method_define("android/content/pm/PackageManager","getApplicationInfo","(Ljava/lang/String;I)Landroid/content/pm/ApplicationInfo;",0,constant_object,info);
 fj_method_define("android/content/pm/PackageManager","getInstallerPackageName","(Ljava/lang/String;)Ljava/lang/String;",0,constant_object,NULL);
 jobject audio_manager=fj_new_by_name("android/media/AudioManager",NULL,NULL);
 fj_method_define("android/content/Context","getSystemService","(Ljava/lang/String;)Ljava/lang/Object;",0,system_service,audio_manager);
 fj_method_define("android/media/AudioManager","getProperty","(Ljava/lang/String;)Ljava/lang/String;",0,audio_property,NULL);
 fj_method_define("android/media/AudioManager","isBluetoothA2dpOn","()Z",0,constant_int,NULL);
 fj_method_define("android/media/AudioManager","isBluetoothScoOn","()Z",0,constant_int,NULL);
 fj_static_int("android/media/AudioManager","STREAM_MUSIC",3);
 fj_method_define("android/media/AudioTrack","getNativeOutputSampleRate","(I)I",1,constant_int,(void *)48000);
 fj_method_define("com/adobe/air/utils/Utils","GetNativeLibraryPath","(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",1,native_library,libs);
 fj_method_define("com/adobe/air/utils/Utils","GetNativeExtensionPath","(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",1,native_library,libs);
 fj_method_define("com/adobe/air/utils/Utils","GetTelemetrySettings","(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",1,constant_object,NULL);
 fj_method_define(wrapper,"GetRuntimeDataDirectory","()Ljava/lang/String;",0,constant_string,data);
 fj_method_define(wrapper,"GetAppDataDirectory","()Ljava/lang/String;",0,constant_string,data);
 fj_method_define(wrapper,"GetAppCacheDirectory","()Ljava/lang/String;",0,constant_string,cache);
 fj_method_define("com/adobe/air/AndroidProxySelector","getProxyUrl","(Ljava/lang/String;)Ljava/lang/String;",1,constant_object,NULL);
 jobject locale=fj_new_by_name("java/util/Locale",NULL,NULL);fj_method_define("java/util/Locale","getDefault","()Ljava/util/Locale;",1,constant_object,locale);fj_method_define("java/util/Locale","getLanguage","()Ljava/lang/String;",0,constant_string,"en");fj_method_define("java/util/Locale","getCountry","()Ljava/lang/String;",0,constant_string,"US");fj_method_define("java/util/Locale","toString","()Ljava/lang/String;",0,constant_string,"en_US");
 fj_method_define("android/content/Context","createPackageContext","(Ljava/lang/String;I)Landroid/content/Context;",0,package_context,context);
 fj_method_define("android/content/Context","getApplicationInfo","()Landroid/content/pm/ApplicationInfo;",0,constant_object,info);
 fj_method_define("android/content/Context","getPackageName","()Ljava/lang/String;",0,constant_string,"air.com.ubisoft.brawl.halla.platform.fighting.action.pvp");
 fj_method_define("android/content/Context","getAssets","()Landroid/content/res/AssetManager;",0,constant_object,fj_new_by_name("android/content/res/AssetManager",NULL,NULL));
 fj_method_define("android/content/Context","getApplicationContext","()Landroid/content/Context;",0,constant_object,app);
 fj_method_define("android/content/Context","getClassLoader","()Ljava/lang/ClassLoader;",0,constant_object,fj_new_by_name("java/lang/ClassLoader",NULL,NULL));
 fj_method_define("java/lang/ClassLoader","loadClass","(Ljava/lang/String;)Ljava/lang/Class;",0,load_class,NULL);
 fj_method_define(wrapper,"GetAndroidActivityWrapper","()Lcom/adobe/air/AndroidActivityWrapper;",1,constant_object,aw);
 fj_method_define(wrapper,"getActivity","()Landroid/app/Activity;",0,constant_object,context);
 fj_method_define(wrapper,"getApplicationContext","()Landroid/content/Context;",0,constant_object,context);
 jvalue a[]={fj_l(fj_string(descriptor)),fj_l(fj_string(assets)),fj_l(fj_string("")),fj_l(fj_string("air.com.ubisoft.brawl.halla.platform.fighting.action.pvp")),fj_l(view),fj_l(app),fj_l(context),fj_l(aw),fj_z(0),fj_z(0)};
 fprintf(stderr,"AIR EntryMainWrapper descriptor=%s root=%s\n",descriptor,assets);
 air_files_setup(cwd,assets);
 air_fre_setup(cwd,aw);
 android_set_asset_dir(assets);android_set_asset_apk(apk);
 if(!air_fre_init_jni(context))return 1;
 air_egl_setup();if(!air_egl_ready())return 1;
 air_input_setup(view);
 int queued_window=getenv("AIR_QUEUE_WINDOW_EVENTS")&&atoi(getenv("AIR_QUEUE_WINDOW_EVENTS"));if(queued_window)enqueue_window(1,1,0,view);
 fj_push_frame();fj_invoke_native(so_sym(module,"Java_com_adobe_air_Entrypoints_EntryMainWrapper"),fj_env(),fj_new_by_name(entry,NULL,NULL),"(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/Object;Ljava/lang/Object;Ljava/lang/Object;Ljava/lang/Object;ZZ)V",a);fj_pop_frame();
 fprintf(stderr,"AIR EntryMainWrapper returned\n");
 fj_call_native("com/adobe/air/AIRWindowSurfaceView","nativeSurfaceCreated","()V",view);
 if(queued_window)enqueue_window(2,width,height,view);else{fj_call_native("com/adobe/air/AIRWindowSurfaceView","nativeOnFormatChangeListener","(I)V",view,1);fj_call_native("com/adobe/air/AIRWindowSurfaceView","nativeOnSizeChangedListener","(IIZ)V",view,width,height,1);}
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeSetVisible","(Z)V",aw,1);
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeActivateEvent","()V",aw);
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeOnFocusListener","(Z)V",aw,1);
 if(queued_window)enqueue_window(3,0,0,view);else fj_call_native("com/adobe/air/AIRWindowSurfaceView","nativeForceReDraw","()V",view);
 event_loop();
 fprintf(stderr,"AIR stopping runtime\n");
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeOnFocusListener","(Z)V",aw,0);
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeDeactivateEvent","()V",aw);
 fj_call_native("com/adobe/air/AndroidActivityWrapper","nativeSetVisible","(Z)V",aw,0);
 fj_call_native("com/adobe/air/Entrypoints","EntryStopRuntimeNative","()V",fj_new_by_name(entry,NULL,NULL));
 fprintf(stderr,"AIR runtime stopped\n");
 return 0;
}
static int air_finite(double value){return isfinite(value);}
static void air_thread_exit(void *result){
 if(syscall(SYS_gettid)==getpid()){uintptr_t base=0,caller=(uintptr_t)__builtin_return_address(0);const char *owner=so_module_at((void *)caller,&base);fprintf(stderr,"AIR main thread requested pthread_exit caller=%s+%lx result=%p\n",owner?owner:"host",(unsigned long)(caller-base),result);_exit(70);}
 pthread_exit(result);
}
static char *air_environment(const char *name){char *value=getenv(name);if(name&&!strncmp(name,"MMGC_HEAP",9))fprintf(stderr,"AIR heap option %s=%s\n",name,value?value:"(default)");return value;}
static void air_random(void *buffer,size_t count){unsigned char *p=buffer;while(count){ssize_t n=getrandom(p,count,0);if(n<0&&errno==EINTR)continue;if(n<=0)abort();p+=n;count-=n;}}
static int bitmap_unsupported(void){fprintf(stderr,"AIR PROBE: Android bitmap API called; not implemented\n");abort();}
int android_shims_api_level(void){return 23;}
static const so_shim logs[]={
 {"__android_log_write",(void *)__android_log_write},
 {"__android_log_print",(void *)__android_log_print},
 {"__android_log_vprint",(void *)__android_log_vprint},
 {"__android_log_buf_write",(void *)__android_log_buf_write},
 {"__isfinite",(void *)air_finite}, {"arc4random_buf",(void *)air_random},
 {"getenv",(void *)air_environment},
 {"pthread_exit",(void *)air_thread_exit},
 {"AndroidBitmap_getInfo",(void *)bitmap_unsupported},
 {"AndroidBitmap_lockPixels",(void *)bitmap_unsupported},
 {"AndroidBitmap_unlockPixels",(void *)bitmap_unsupported},
 {NULL,NULL}};
static const so_shim sound_shims[]={
 {"slCreateEngine",(void *)slCreateEngine},
 {"slQueryNumSupportedEngineInterfaces",(void *)slQueryNumSupportedEngineInterfaces},
 {"slQuerySupportedEngineInterfaces",(void *)slQuerySupportedEngineInterfaces},
 {"SL_IID_ENGINE",(void *)&SL_IID_ENGINE},{"SL_IID_PLAY",(void *)&SL_IID_PLAY},
 {"SL_IID_BUFFERQUEUE",(void *)&SL_IID_BUFFERQUEUE},{"SL_IID_ANDROIDCONFIGURATION",(void *)&SL_IID_ANDROIDCONFIGURATION},
 {"SL_IID_ANDROIDSIMPLEBUFFERQUEUE",(void *)&SL_IID_ANDROIDSIMPLEBUFFERQUEUE},
 {"SL_IID_OUTPUTMIX",(void *)&SL_IID_OUTPUTMIX},{"SL_IID_VOLUME",(void *)&SL_IID_VOLUME},
 {NULL,NULL}};
static const so_shim asset_shims[]={
 {"AAssetManager_fromJava",(void *)AAssetManager_fromJava},{"AAssetManager_open",(void *)AAssetManager_open},
 {"AAssetManager_openDir",(void *)AAssetManager_openDir},{"AAssetDir_close",(void *)AAssetDir_close},
 {"AAsset_close",(void *)AAsset_close},{"AAsset_getLength",(void *)AAsset_getLength},
 {"AAsset_read",(void *)AAsset_read},{"AAsset_seek",(void *)AAsset_seek},
 {NULL,NULL}};
static void report(const char *name,int function,void *user){fprintf(stderr,"IMPORT %s %s\n",function?"function":"data",name);}
static void bind_export(so_module *module,const char *cls,const char *name,const char *sig,const char *symbol){
 if(fj_native(cls,name,sig))return;
 void *fn=so_sym(module,symbol);if(!fn){fprintf(stderr,"AIR missing native export %s\n",symbol);abort();}
 JNIEnv *env=fj_env();jclass java_class=fj_class_define(cls,NULL);JNINativeMethod binding={(char *)name,(char *)sig,fn};
 if((*env)->RegisterNatives(env,java_class,&binding,1)){fprintf(stderr,"AIR cannot bind %s\n",symbol);abort();}
}
int main(int argc,char **argv){
 if(argc<2||argc>3)return 2;
 if(argc==3 && chdir(argv[2]))return 2;
 setvbuf(stderr,NULL,_IONBF,0);
 memory_fd=open("/proc/self/mem",O_RDONLY|O_CLOEXEC);
 air_alloc_setup(memory_fd);
 struct sigaction action={0};action.sa_sigaction=crash;action.sa_flags=SA_SIGINFO;sigemptyset(&action.sa_mask);sigaction(SIGSEGV,&action,NULL);sigaction(SIGABRT,&action,NULL);sigaction(SIGBUS,&action,NULL);
 signal(SIGINT,request_stop);signal(SIGTERM,request_stop);
 setup_file_trace();
 so_add_shims(logs); so_add_shims(sound_shims);so_add_shims(asset_shims);so_add_shims(egl_shims); so_add_shims(bionic_compat_table());
 so_register_fake_lib("liblog.so",logs);
 so_register_fake_lib("libjnigraphics.so",logs);
 so_register_fake_lib("libOpenSLES.so",sound_shims);so_register_fake_lib("libandroid.so",asset_shims);
 so_module *module=so_load(argv[1],NULL);
 if(!module){fprintf(stderr,"LOAD FAILED: %s\n",so_error());return 1;}
 so_foreach_unresolved(module,report,NULL);
 fprintf(stderr,"UNRESOLVED %d\n",so_unresolved_count(module));
 fprintf(stderr,"JNI_OnLoad %s\n",so_sym(module,"JNI_OnLoad")?"present":"absent");
 if(!so_unresolved_count(module)){
  so_run_init(module);fj_init();
  fj_static_int("android/os/Build$VERSION","SDK_INT",23);fj_static_string("android/os/Build$VERSION","CODENAME","REL");fj_static_string("android/os/Build$VERSION","RELEASE","6.0");fj_method_define("android/os/Build$VERSION","<init>","()V",0,noop,NULL);
  jint (*entry)(JavaVM *,void *)=so_sym(module,"JNI_OnLoad");
  if(entry)fprintf(stderr,"JNI_OnLoad result %x\n",entry(fj_vm(),NULL));
  bind_export(module,"com/adobe/air/AndroidActivityWrapper","nativeOnFocusListener","(Z)V","Java_com_adobe_air_AndroidActivityWrapper_nativeOnFocusListener");
  if(so_sym(module,"Java_com_adobe_air_AndroidActivityWrapper_nativeLowMemoryEvent"))bind_export(module,"com/adobe/air/AndroidActivityWrapper","nativeLowMemoryEvent","()V","Java_com_adobe_air_AndroidActivityWrapper_nativeLowMemoryEvent");
  bind_export(module,"com/adobe/air/Entrypoints","EntryStopRuntimeNative","()V","Java_com_adobe_air_Entrypoints_EntryStopRuntimeNative");
  if(getenv("AIR_START")){int result=start_air(module);fflush(NULL);_exit(result);}
 }
 return so_unresolved_count(module)?1:0;
}
