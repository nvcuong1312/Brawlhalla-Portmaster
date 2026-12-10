#define _GNU_SOURCE
#include "fakejni.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
typedef struct {int fd,error;char *path;} air_file;
static char game_root[4096],asset_root[4096];
static __thread int file_error;
static int resolve(const char *name,char *path,int asset){
 if(!name || strstr(name,"..")){file_error=EACCES;return 0;}
 if(!strncmp(name,"file://",7))name+=7;
 if(name[0]=='/')snprintf(path,4096,"%s",name);
 else snprintf(path,4096,"%s/%s",asset?asset_root:game_root,name);
 size_t n=strlen(game_root);if(strncmp(path,game_root,n)||path[n]!='/'){file_error=EACCES;return 0;}return 1;
}
static jvalue error_get(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);return fj_i(f?f->error:file_error);}
static jvalue open_file(JNIEnv *e,jobject self,const jvalue *a,void *u){
 char path[4096];const char *mode=fj_cstr(a[1].l);if(!resolve(fj_cstr(a[0].l),path,0))return fj_l(NULL);
 int flags=mode&&strchr(mode,'w')?O_RDWR|O_CREAT:O_RDONLY;
 if(mode&&strchr(mode,'t'))flags|=O_TRUNC;if(mode&&strchr(mode,'a'))flags|=O_APPEND;
 int fd=open(path,flags|O_CLOEXEC,0644);if(fd<0){file_error=errno;return fj_l(NULL);}
 air_file *f=calloc(1,sizeof(*f));f->fd=fd;f->path=strdup(path);file_error=0;return fj_l(fj_new_by_name("com/adobe/air/AIRFileDescriptorWrapper",f,NULL));
}
static jvalue file_read(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);if(!f)return fj_j(0);ssize_t n;do{n=read(f->fd,fj_array_data(a[0].l),fj_array_len(a[0].l));}while(n<0&&errno==EINTR);f->error=n<0?errno:0;return fj_j(n<0?0:n);}
static jvalue file_write(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);if(!f)return fj_z(0);size_t left=fj_array_len(a[0].l);unsigned char *p=fj_array_data(a[0].l);while(left){ssize_t n=write(f->fd,p,left);if(n<0&&errno==EINTR)continue;if(n<=0){f->error=errno;return fj_z(0);}p+=n;left-=n;}f->error=0;return fj_z(1);}
static jvalue file_seek(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);if(!f)return fj_j(-1);off_t result=lseek(f->fd,a[0].j,a[1].i);f->error=result<0?errno:0;return fj_j(result);}
static jvalue file_size(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);struct stat st;if(!f||fstat(f->fd,&st)){if(f)f->error=errno;return fj_j(-1);}return fj_j(st.st_size);}
static jvalue file_close(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);if(!f)return fj_z(0);int result=f->fd<0?0:close(f->fd);f->fd=-1;return fj_z(result==0);}
static jvalue file_flush(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);return fj_z(f&&fsync(f->fd)==0);}
static jvalue file_truncate(JNIEnv *e,jobject self,const jvalue *a,void *u){air_file *f=fj_data(self);return fj_z(f&&ftruncate(f->fd,lseek(f->fd,0,SEEK_CUR))==0);}
static jvalue path_exists(JNIEnv *e,jobject self,const jvalue *a,void *u){char path[4096];return fj_z(resolve(fj_cstr(a[0].l),path,(int)(intptr_t)u)&&access(path,F_OK)==0);}
static jvalue path_dir(JNIEnv *e,jobject self,const jvalue *a,void *u){char path[4096];struct stat st;return fj_z(resolve(fj_cstr(a[0].l),path,(int)(intptr_t)u)&&stat(path,&st)==0&&S_ISDIR(st.st_mode));}
static jvalue path_size(JNIEnv *e,jobject self,const jvalue *a,void *u){char path[4096];struct stat st;if(!resolve(fj_cstr(a[0].l),path,(int)(intptr_t)u)||stat(path,&st)){file_error=errno;return fj_j(0);}return fj_j(st.st_size);}
static jvalue mkdir_path(JNIEnv *e,jobject self,const jvalue *a,void *u){char path[4096];if(!resolve(fj_cstr(a[0].l),path,0))return fj_z(0);for(char *p=path+1;*p;p++)if(*p=='/'){*p=0;if(mkdir(path,0755)&&errno!=EEXIST){file_error=errno;return fj_z(0);}*p='/';}int result=mkdir(path,0755);return fj_z(result==0||errno==EEXIST);}
static int visible(const struct dirent *entry){return strcmp(entry->d_name,".")&&strcmp(entry->d_name,"..");}
static jvalue directory_list(JNIEnv *e,jobject self,const jvalue *a,void *u){
 char path[4096];struct dirent **entries=NULL;int count=resolve(fj_cstr(a[0].l),path,1)?scandir(path,&entries,visible,alphasort):-1;
 if(count<0){file_error=errno;count=0;}int types=(int)(intptr_t)u;
 jarray result=fj_array_new(types?"Z":"Ljava/lang/String;",count);
 for(int i=0;i<count;i++){
  if(types){char child[8192];struct stat st;snprintf(child,sizeof(child),"%s/%s",path,entries[i]->d_name);((jboolean *)fj_array_data(result))[i]=stat(child,&st)==0&&S_ISDIR(st.st_mode);}
  else (*e)->SetObjectArrayElement(e,(jobjectArray)result,i,fj_string(entries[i]->d_name));
  free(entries[i]);
 }free(entries);return fj_l(result);
}
static jvalue export_trust(JNIEnv *e,jobject self,const jvalue *a,void *u){
 char path[4096];if(!resolve(fj_cstr(a[0].l),path,0))return fj_z(0);
 for(char *p=path+strlen(game_root)+1;*p;p++)if(*p=='/'){*p=0;mkdir(path,0755);*p='/';}
 FILE *source=fopen("/etc/ssl/certs/ca-certificates.crt","rb");if(!source)return fj_z(0);FILE *target=fopen(path,"wb");if(!target){fclose(source);return fj_z(0);}
 char buffer[8192];size_t n;int ok=1;while((n=fread(buffer,1,sizeof(buffer),source)))if(fwrite(buffer,1,n,target)!=n){ok=0;break;}if(ferror(source))ok=0;fclose(source);if(fclose(target))ok=0;fprintf(stderr,"AIR trusted system CA export: %s\n",ok?"ready":"failed");return fj_z(ok);
}
void air_files_setup(const char *root,const char *assets){
 snprintf(game_root,sizeof(game_root),"%s",root);snprintf(asset_root,sizeof(asset_root),"%s",assets);
 const char *utils="com/adobe/air/AIRFileUtils",*wrap="com/adobe/air/AIRFileDescriptorWrapper",*manager="com/adobe/air/ApplicationFileManager";
 fj_method_define(utils,"OpenFile","(Ljava/lang/String;Ljava/lang/String;)Lcom/adobe/air/AIRFileDescriptorWrapper;",0,open_file,NULL);
 fj_method_define(utils,"LastError","()I",0,error_get,NULL);
 fj_method_define(utils,"FileExists","(Ljava/lang/String;)Z",0,path_exists,NULL);fj_method_define(utils,"FileIsDir","(Ljava/lang/String;)Z",0,path_dir,NULL);fj_method_define(utils,"FileSize","(Ljava/lang/String;)J",0,path_size,NULL);
 fj_method_define(utils,"DirEnsure","(Ljava/lang/String;)Z",0,mkdir_path,NULL);fj_method_define(utils,"DirEnsure2","(Ljava/lang/String;)Z",0,mkdir_path,NULL);
 fj_method_define(manager,"fileExists","(Ljava/lang/String;)Z",0,path_exists,(void *)1);fj_method_define(manager,"getLSize","(Ljava/lang/String;)J",0,path_size,(void *)1);fj_method_define(manager,"isDirectory","(Ljava/lang/String;)Z",0,path_dir,(void *)1);
 fj_method_define(manager,"readFileName","(Ljava/lang/String;)Z",0,path_exists,(void *)1);fj_method_define(manager,"addToCache","(Ljava/lang/String;)Z",0,path_exists,(void *)1);
 fj_method_define(manager,"appDirectoryNameList","(Ljava/lang/String;)[Ljava/lang/String;",0,directory_list,NULL);fj_method_define(manager,"appDirectoryTypeList","(Ljava/lang/String;)[Z",0,directory_list,(void *)1);
 fj_method_define(wrap,"Read","([B)J",0,file_read,NULL);fj_method_define(wrap,"Write","([B)Z",0,file_write,NULL);fj_method_define(wrap,"Seek","(JI)J",0,file_seek,NULL);fj_method_define(wrap,"Size","()J",0,file_size,NULL);fj_method_define(wrap,"Close","()Z",0,file_close,NULL);fj_method_define(wrap,"Flush","()Z",0,file_flush,NULL);fj_method_define(wrap,"Truncate","()Z",0,file_truncate,NULL);fj_method_define(wrap,"LastError","()I",0,error_get,NULL);
 fj_method_define("com/adobe/air/JavaTrustStoreHelper","enumerateRootCAs","(Ljava/lang/String;Ljava/lang/String;)Z",1,export_trust,NULL);
}
