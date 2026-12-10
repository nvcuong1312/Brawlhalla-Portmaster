#define _GNU_SOURCE
#include "so_loader.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <string.h>
#include <malloc.h>
#include <sys/mman.h>

#define COUNT 131072
typedef struct {uintptr_t pointer,pc[5];size_t size;unsigned long long sequence;char action;} allocation;
typedef struct {allocation current,previous;} slot;
static slot history[COUNT];
static unsigned long long sequence;
static unsigned long long dropped;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static int memory_fd=-1,enabled;
static size_t minimum_size=96,live_bytes,reported_bytes;
static void summary_locked(void){
 allocation *largest[6]={0};size_t heap=0,mapped=0;
 for(int n=0;n<COUNT;n++){allocation *item=&history[n].current;if(item->action!='M'&&item->action!='C'&&item->action!='A')continue;if(item->action=='A')mapped+=item->size;else heap+=item->size;for(int i=0;i<6;i++)if(!largest[i]||item->size>largest[i]->size){for(int j=5;j>i;j--)largest[j]=largest[j-1];largest[i]=item;break;}}
 fprintf(stderr,"ALLOC LIVE heap=%zu mapped=%zu dropped=%llu\n",heap,mapped,dropped);
 for(int n=0;n<6&&largest[n];n++){allocation *item=largest[n];fprintf(stderr,"ALLOC LARGE action=%c size=%zu",item->action,item->size);for(int j=0;j<3&&item->pc[j];j++){uintptr_t base=0;const char *owner=so_module_at((void *)item->pc[j],&base);fprintf(stderr," caller%d=%s+%lx",j,owner?owner:"host",(unsigned long)(item->pc[j]-base));}fprintf(stderr,"\n");}
}

static void record(void *pointer,size_t size,char action,void *caller,void *frame_pointer){
 if(!pointer)return;
 if((action=='M'||action=='C'||action=='A')&&size<minimum_size)return;
 size_t hash=((uintptr_t)pointer>>4)*11400714819323198485ull%COUNT;
 if(action=='F'||action=='R'){int known=0;pthread_mutex_lock(&mutex);for(size_t i=0;i<128;i++){slot *entry=&history[(hash+i)%COUNT];if(entry->current.pointer==(uintptr_t)pointer){known=1;break;}if(!entry->current.pointer)break;}pthread_mutex_unlock(&mutex);if(!known)return;}
 allocation item={0};item.pointer=(uintptr_t)pointer;item.size=size;item.action=action;item.pc[0]=(uintptr_t)caller;
 uintptr_t frame[2],fp=(uintptr_t)frame_pointer,start=fp;
 if(pread(memory_fd,frame,sizeof(frame),(off_t)fp)==sizeof(frame))fp=frame[0];else fp=0;
 for(int i=1;i<5&&fp>start&&fp<start+16*1024*1024&&!(fp&15);i++){if(pread(memory_fd,frame,sizeof(frame),(off_t)fp)!=sizeof(frame))break;item.pc[i]=frame[1];if(frame[0]<=fp)break;fp=frame[0];}
 pthread_mutex_lock(&mutex);item.sequence=++sequence;int stored=0;
 for(size_t i=0;i<128;i++){slot *entry=&history[(hash+i)%COUNT];if(!entry->current.pointer||entry->current.pointer==(uintptr_t)pointer){if(!item.size)item.size=entry->current.size;if(entry->current.action=='M'||entry->current.action=='C'||entry->current.action=='A')live_bytes-=entry->current.size;entry->previous=entry->current;entry->current=item;if(action=='M'||action=='C'||action=='A')live_bytes+=item.size;stored=1;break;}}if(!stored)dropped++;if(live_bytes>=reported_bytes+64*1024*1024){reported_bytes=live_bytes;summary_locked();}pthread_mutex_unlock(&mutex);
}
#define RECORD(pointer,size,action) record(pointer,size,action,__builtin_return_address(0),__builtin_frame_address(0))
static void *allocate(size_t size){void *p=malloc(size);RECORD(p,size,'M');return p;}
static void *zero_allocate(size_t count,size_t size){void *p=calloc(count,size);RECORD(p,count*size,'C');return p;}
static void release(void *pointer){RECORD(pointer,0,'F');free(pointer);}
static void *resize(void *pointer,size_t size){uintptr_t old=(uintptr_t)pointer;void *p=realloc(pointer,size);if((p&&(uintptr_t)p!=old)||!size)RECORD((void *)old,0,'R');if(p)RECORD(p,size,'M');return p;}
static void *aligned_allocate(size_t alignment,size_t size){void *p=memalign(alignment,size);RECORD(p,size,'M');return p;}
static int aligned_posix(void **pointer,size_t alignment,size_t size){int result=posix_memalign(pointer,alignment,size);if(!result)RECORD(*pointer,size,'M');return result;}
static void *map_memory(void *address,size_t length,int prot,int flags,int fd,off_t offset){void *p=mmap(address,length,prot,flags,fd,offset);if(p!=MAP_FAILED)RECORD(p,length,'A');return p;}
static int unmap_memory(void *address,size_t length){int result=munmap(address,length);if(!result)RECORD(address,length,'U');return result;}
static const so_shim shims[]={{"malloc",(void *)allocate},{"calloc",(void *)zero_allocate},{"free",(void *)release},{"realloc",(void *)resize},{"memalign",(void *)aligned_allocate},{"posix_memalign",(void *)aligned_posix},{"mmap",(void *)map_memory},{"mmap64",(void *)map_memory},{"munmap",(void *)unmap_memory},{NULL,NULL}};
void air_alloc_setup(int descriptor){memory_fd=descriptor;enabled=getenv("AIR_TRACE_ALLOCATIONS")&&atoi(getenv("AIR_TRACE_ALLOCATIONS"));if(getenv("AIR_TRACE_MIN"))minimum_size=strtoul(getenv("AIR_TRACE_MIN"),NULL,10);if(enabled){so_add_shims(shims);fprintf(stderr,"AIR native allocation tracing enabled minimum=%zu\n",minimum_size);}}
void air_alloc_dump(uintptr_t pointer){
 if(!enabled||!pointer)return;
 if(pthread_mutex_trylock(&mutex)){fprintf(stderr,"ALLOC trace was busy\n");return;}
 int matches=0;
 for(int n=0;n<COUNT&&matches<12;n++)for(int generation=0;generation<2;generation++){allocation *item=generation?&history[n].previous:&history[n].current;if(!item->pointer||item->pointer>pointer||(pointer-item->pointer>=item->size&&pointer-item->pointer>64))continue;fprintf(stderr,"ALLOC %llu %c pointer=%lx delta=%lu size=%zu\n",item->sequence,item->action,(unsigned long)item->pointer,(unsigned long)(pointer-item->pointer),item->size);for(int i=0;i<5&&item->pc[i];i++){uintptr_t base=0;const char *owner=so_module_at((void *)item->pc[i],&base);fprintf(stderr,"ALLOC caller %d %lx %s+%lx\n",i,(unsigned long)item->pc[i],owner?owner:"host",(unsigned long)(item->pc[i]-base));}matches++;}
 fprintf(stderr,"ALLOC matches=%d recorded=%llu dropped=%llu\n",matches,sequence,dropped);pthread_mutex_unlock(&mutex);
}
