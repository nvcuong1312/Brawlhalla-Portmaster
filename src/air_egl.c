#define _GNU_SOURCE
#include "fakejni.h"
#include "android_shims.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static EGLDisplay display=EGL_NO_DISPLAY;
static EGLConfig configs[512],config;
static EGLint count;
static EGLContext context=EGL_NO_CONTEXT;
static EGLSurface surface=EGL_NO_SURFACE,pbuffer=EGL_NO_SURFACE;
static int width,height,swaps;
static int context_version;
static int init(void){
 if(display!=EGL_NO_DISPLAY)return EGL_SUCCESS;
 display=eglGetDisplay(EGL_DEFAULT_DISPLAY);EGLint major,minor;
 if(!eglInitialize(display,&major,&minor))return eglGetError();eglBindAPI(EGL_OPENGL_ES_API);
 EGLint attrs[]={EGL_SURFACE_TYPE,EGL_WINDOW_BIT|EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_NONE};
 if(!eglChooseConfig(display,attrs,configs,512,&count)||!count)return EGL_BAD_CONFIG;
 config=configs[0];width=ANativeWindow_getWidth(android_window_get());height=ANativeWindow_getHeight(android_window_get());
 for(int i=0;i<count;i++){EGLint r,g,b,a,depth,stencil;eglGetConfigAttrib(display,configs[i],EGL_RED_SIZE,&r);eglGetConfigAttrib(display,configs[i],EGL_GREEN_SIZE,&g);eglGetConfigAttrib(display,configs[i],EGL_BLUE_SIZE,&b);eglGetConfigAttrib(display,configs[i],EGL_ALPHA_SIZE,&a);eglGetConfigAttrib(display,configs[i],EGL_DEPTH_SIZE,&depth);eglGetConfigAttrib(display,configs[i],EGL_STENCIL_SIZE,&stencil);fprintf(stderr,"AIR EGL config %d rgba=%d/%d/%d/%d depth=%d stencil=%d\n",i,r,g,b,a,depth,stencil);}
 fprintf(stderr,"AIR EGL %s %d.%d, %d configs %dx%d\n",eglQueryString(display,EGL_VENDOR),major,minor,count,width,height);return EGL_SUCCESS;
}
static int make_context(void){if(context!=EGL_NO_CONTEXT)return EGL_SUCCESS;int result=init();if(result!=EGL_SUCCESS)return result;EGLint attrs[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};context=eglCreateContext(display,config,EGL_NO_CONTEXT,attrs);context_version=3;if(context==EGL_NO_CONTEXT){eglGetError();attrs[1]=2;context_version=2;context=eglCreateContext(display,config,EGL_NO_CONTEXT,attrs);}return context==EGL_NO_CONTEXT?eglGetError():EGL_SUCCESS;}
static int create_window(void){int result=make_context();if(result!=EGL_SUCCESS)return result;
 if(surface==EGL_NO_SURFACE){const char *vendor=eglQueryString(display,EGL_VENDOR);EGLNativeWindowType win=vendor&&(strstr(vendor,"Imagination")||strstr(vendor,"PowerVR"))?(EGLNativeWindowType)0:(EGLNativeWindowType)android_window_native_handle(android_window_get());surface=eglCreateWindowSurface(display,config,win,NULL);if(surface==EGL_NO_SURFACE)return eglGetError();}
 if(!eglMakeCurrent(display,surface,surface,context))return eglGetError();static int reported;if(!reported++){fprintf(stderr,"AIR GL %s renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));}return EGL_SUCCESS;
}
static void capture(void){
 unsigned char *pixels=malloc((size_t)width*height*4);if(!pixels)return;
 GLint alignment=4,row_length=0,skip_rows=0,skip_pixels=0,pack_buffer=0,framebuffer=0;
 glGetIntegerv(GL_PACK_ALIGNMENT,&alignment);
 if(context_version>=3){glGetIntegerv(GL_PACK_ROW_LENGTH,&row_length);glGetIntegerv(GL_PACK_SKIP_ROWS,&skip_rows);glGetIntegerv(GL_PACK_SKIP_PIXELS,&skip_pixels);glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack_buffer);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&framebuffer);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glBindFramebuffer(GL_READ_FRAMEBUFFER,0);}
 else{glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glBindFramebuffer(GL_FRAMEBUFFER,0);}
 glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 if(context_version>=3){glBindFramebuffer(GL_READ_FRAMEBUFFER,framebuffer);glPixelStorei(GL_PACK_ROW_LENGTH,row_length);glPixelStorei(GL_PACK_SKIP_ROWS,skip_rows);glPixelStorei(GL_PACK_SKIP_PIXELS,skip_pixels);glBindBuffer(GL_PIXEL_PACK_BUFFER,pack_buffer);}
 else glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
 glPixelStorei(GL_PACK_ALIGNMENT,alignment);
 fprintf(stderr,"AIR capture state fbo=%d row=%d skip=%d/%d pbo=%d\n",framebuffer,row_length,skip_rows,skip_pixels,pack_buffer);
 unsigned char *row=malloc((size_t)width*3);FILE *file=row?fopen("dev/frame.ppm.new","wb"):NULL;if(file){int ok=fprintf(file,"P6\n%d %d\n255\n",width,height)>0;for(int y=height-1;y>=0&&ok;y--){for(int x=0;x<width;x++)memcpy(row+x*3,pixels+((size_t)y*width+x)*4,3);ok=fwrite(row,1,(size_t)width*3,file)==(size_t)width*3;}if(fclose(file))ok=0;if(ok)rename("dev/frame.ppm.new","dev/frame.ppm");else unlink("dev/frame.ppm.new");}free(row);free(pixels);
}
static jvalue egl_call(JNIEnv *e,jobject self,const jvalue *a,void *user){
 const char *name=user;
 if(!strcmp(name,"InitEGL"))return fj_i(init());
 if(!strcmp(name,"GetNumConfigs")){init();jarray array=fj_array_new("I",4);jint *data=fj_array_data(array);data[0]=data[1]=data[3]=count;data[2]=0;return fj_l(array);}
 if(!strcmp(name,"GetConfigs")){init();jarray array=fj_array_new("I",count*12);jint *data=fj_array_data(array);const EGLint attrs[]={EGL_SURFACE_TYPE,0,EGL_RED_SIZE,EGL_GREEN_SIZE,EGL_BLUE_SIZE,EGL_ALPHA_SIZE,EGL_BUFFER_SIZE,EGL_DEPTH_SIZE,EGL_STENCIL_SIZE,EGL_SAMPLES,0,0};for(int i=0;i<count;i++)for(int j=0;j<12;j++){EGLint value=0;if(j==1)value=i;else if(attrs[j])eglGetConfigAttrib(display,configs[i],attrs[j],&value);data[i*12+j]=value;}return fj_l(array);}
 if(!strcmp(name,"SetConfig")){int i=a[0].i;if(i<0||i>=count)return fj_z(0);int changed=config!=configs[i];config=configs[i];fprintf(stderr,"AIR EGL selected config %d changed=%d\n",i,changed);return fj_z(changed);}
 if(!strcmp(name,"CreateGLContext")){if(context!=EGL_NO_CONTEXT&&a[0].z){EGLint attrs[]={EGL_CONTEXT_CLIENT_VERSION,context_version,EGL_NONE};EGLContext replacement=eglCreateContext(display,config,context,attrs);if(replacement==EGL_NO_CONTEXT)return fj_i(eglGetError());eglDestroyContext(display,context);context=replacement;}return fj_i(make_context());}
 if(!strcmp(name,"CreateDummySurfaceAndContext")){int result=make_context();if(result!=EGL_SUCCESS)return fj_i(result);if(pbuffer==EGL_NO_SURFACE){EGLint attrs[]={EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};pbuffer=eglCreatePbufferSurface(display,config,attrs);}if(pbuffer==EGL_NO_SURFACE)return fj_i(eglGetError());return fj_i(eglMakeCurrent(display,pbuffer,pbuffer,context)?EGL_SUCCESS:eglGetError());}
 if(!strcmp(name,"CreateWindowSurface"))return fj_i(create_window());
 if(!strcmp(name,"MakeGLCurrent")){EGLSurface target=surface!=EGL_NO_SURFACE?surface:pbuffer;return fj_i(eglMakeCurrent(display,target,target,context)?EGL_SUCCESS:eglGetError());}
 if(!strcmp(name,"HasGLContext"))return fj_z(context!=EGL_NO_CONTEXT);
 if(!strcmp(name,"GetSurfaceWidth"))return fj_i(width);if(!strcmp(name,"GetSurfaceHeight"))return fj_i(height);
 if(!strcmp(name,"SwapEGLBuffers")){swaps++;int enabled=!getenv("AIR_CAPTURE")||atoi(getenv("AIR_CAPTURE"));int interval=getenv("AIR_CAPTURE_EVERY")?atoi(getenv("AIR_CAPTURE_EVERY")):0;if(enabled&&(swaps==1||swaps==5||swaps==30||swaps==60||swaps==120||swaps==300||swaps==600||swaps==1200||(interval>0&&swaps%interval==0)||access("shot.req",F_OK)==0)){capture();unlink("shot.req");fprintf(stderr,"AIR frame captured at swap %d\n",swaps);}eglSwapBuffers(display,surface);return fj_v();}
 if(!strcmp(name,"IsARGBSurface")){EGLint bits=0;eglGetConfigAttrib(display,config,EGL_ALPHA_SIZE,&bits);return fj_z(bits>0);}
 if(!strcmp(name,"IsBufferPreserve"))return fj_z(0);if(!strcmp(name,"IsEmulator"))return fj_z(0);
 if(!strcmp(name,"DestroyWindowSurface")){if(surface==EGL_NO_SURFACE)return fj_z(0);eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);EGLBoolean ok=eglDestroySurface(display,surface);surface=EGL_NO_SURFACE;return fj_z(ok);}
 if(!strcmp(name,"DestroyGLContext")){if(context==EGL_NO_CONTEXT)return fj_z(0);eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);EGLBoolean ok=eglDestroyContext(display,context);context=EGL_NO_CONTEXT;return fj_z(ok);}
 if(!strcmp(name,"ReleaseGPUResources")){eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);return fj_v();}
 if(!strcmp(name,"TerminateEGL")){if(display!=EGL_NO_DISPLAY)eglTerminate(display);display=EGL_NO_DISPLAY;return fj_v();}
 return fj_v();
}
static jobject egl_object;
static jvalue get_egl(JNIEnv *e,jobject self,const jvalue *a,void *u){return fj_l((*e)->NewLocalRef(e,egl_object));}
static jvalue valid_surface(JNIEnv *e,jobject self,const jvalue *a,void *u){return fj_z(surface!=EGL_NO_SURFACE);}
static jvalue layout(JNIEnv *e,jobject self,const jvalue *a,void *u){if(surface==EGL_NO_SURFACE)create_window();return fj_v();}
void air_egl_setup(void){
 const char *names[]={"InitEGL","GetNumConfigs","GetConfigs","SetConfig","CreateGLContext","CreateDummySurfaceAndContext","CreateWindowSurface","MakeGLCurrent","HasGLContext","GetSurfaceWidth","GetSurfaceHeight","SwapEGLBuffers","IsARGBSurface","IsBufferPreserve","IsEmulator","DestroyWindowSurface","DestroyGLContext","ReleaseGPUResources","TerminateEGL"};
 const char *sigs[]={"()I","()[I","(ZZ)[I","(I)Z","(Z)I","()I","(Landroid/view/SurfaceView;I)I","()I","()Z","()I","()I","()V","()Z","()Z","()Z","()Z","()Z","()V","()V"};
 for(int i=0;i<19;i++)fj_method_define("com/adobe/air/FlashEGL",names[i],sigs[i],0,egl_call,(void *)names[i]);
 fj_class_define("com/adobe/air/FlashEGL10","com/adobe/air/FlashEGL");egl_object=fj_new_by_name("com/adobe/air/FlashEGL10",NULL,NULL);
 fj_method_define("com/adobe/air/AndroidActivityWrapper","getEgl","()Lcom/adobe/air/FlashEGL;",0,get_egl,NULL);
 fj_method_define("com/adobe/air/FlashEGLFactory","CreateFlashEGL","()Lcom/adobe/air/FlashEGL;",1,get_egl,NULL);
 fj_method_define("com/adobe/air/AndroidActivityWrapper","isSurfaceValid","()Z",0,valid_surface,NULL);
 fj_method_define("com/adobe/air/AndroidActivityWrapper","planeKickCascade","()V",0,layout,NULL);
}
int air_egl_ready(void){int result=create_window();fprintf(stderr,"AIR initial window result=%x\n",result);return result==EGL_SUCCESS;}
