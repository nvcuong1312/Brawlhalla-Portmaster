#define _GNU_SOURCE
#include "air_input.h"
#include "android_shims.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <unistd.h>
static SDL_GameController *pad;
static jobject game_view,touch_handler;
static int quitting,tap_up;
static int quit_held;
static Uint32 quit_started;
static float tap_x,tap_y;
static void key(int code,int unicode,int down){jvalue args[]={fj_i(down?0:1),fj_i(code),fj_i(unicode),fj_z(0),fj_z(0),fj_z(0),fj_z(0),fj_z(0)};fj_call_native_a("com/adobe/air/AIRWindowSurfaceView","nativeOnKeyListener","(IIIZZZZZ)Z",game_view,args);}
static void touch(int action,float x,float y){jvalue args[]={fj_i(action),fj_f(x),fj_f(y),fj_f(action==4?0:1),fj_i(0),fj_f(1),fj_f(1),fj_z(1),fj_l(NULL),fj_i(0)};fj_call_native_a("com/adobe/air/customHandler","nativeOnTouchCallback","(IFFFIFFZ[FI)Z",touch_handler,args);}
static int android_key(SDL_Keycode key){if(key>='a'&&key<='z')return 29+key-'a';if(key>='0'&&key<='9')return 7+key-'0';switch(key){case SDLK_RETURN:return 66;case SDLK_ESCAPE:return 4;case SDLK_SPACE:return 62;case SDLK_BACKSPACE:return 67;case SDLK_UP:return 19;case SDLK_DOWN:return 20;case SDLK_LEFT:return 21;case SDLK_RIGHT:return 22;default:return 0;}}
void air_input_setup(jobject view){game_view=view;touch_handler=fj_new_by_name("com/adobe/air/customHandler",NULL,NULL);SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");if(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER|SDL_INIT_JOYSTICK|SDL_INIT_EVENTS))fprintf(stderr,"AIR SDL input: %s\n",SDL_GetError());}
void air_input_poll(void){
 if(pad&&!SDL_GameControllerGetAttached(pad)){SDL_GameControllerClose(pad);pad=NULL;}
 if(!pad)for(int i=0;i<SDL_NumJoysticks();i++)if(SDL_IsGameController(i)){pad=SDL_GameControllerOpen(i);if(pad){fprintf(stderr,"AIR controller: %s\n",SDL_GameControllerName(pad));break;}}
 SDL_GameControllerUpdate();
 if(pad&&SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_BACK)&&SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_START)){Uint32 now=SDL_GetTicks();if(!quit_held){quit_held=1;quit_started=now;}else if((Uint32)(now-quit_started)>=750)quitting=1;}else quit_held=0;
 SDL_Event event;
 while(SDL_PollEvent(&event)){
  if(event.type==SDL_QUIT)quitting=1;
  if(event.type==SDL_KEYDOWN||event.type==SDL_KEYUP){int code=android_key(event.key.keysym.sym);if(code)key(code,event.key.keysym.sym<128?event.key.keysym.sym:0,event.type==SDL_KEYDOWN);}
  if(event.type==SDL_MOUSEBUTTONDOWN||event.type==SDL_MOUSEBUTTONUP)touch(event.type==SDL_MOUSEBUTTONDOWN?2:4,event.button.x,event.button.y);
  if(event.type==SDL_MOUSEMOTION)touch(1,event.motion.x,event.motion.y);
 }
 if(tap_up){touch(4,tap_x,tap_y);tap_up=0;}
 if(access("dev/tap.req",F_OK)==0){FILE *f=fopen("dev/tap.req","r");int ok=f&&fscanf(f,"%f %f",&tap_x,&tap_y)==2;if(f)fclose(f);unlink("dev/tap.req");if(ok&&tap_x>=0&&tap_y>=0&&tap_x<ANativeWindow_getWidth(android_window_get())&&tap_y<ANativeWindow_getHeight(android_window_get())){touch(2,tap_x,tap_y);tap_up=1;}}
 if(access("dev/key.req",F_OK)==0){FILE *f=fopen("dev/key.req","r");int code=0,ok=f&&fscanf(f,"%d",&code)==1;if(f)fclose(f);unlink("dev/key.req");if(ok&&code>=0&&code<=288){key(code,code==66?13:0,1);key(code,code==66?13:0,0);}}
}
int air_input_device(void){return pad?SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)):-1;}
const char *air_input_device_name(void){return pad?SDL_GameControllerName(pad):"Device Not Found";}
int air_input_quit(void){return quitting;}
float air_input_axis(int axis){if(!pad)return 0;int value=0;switch(axis){case 0:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_LEFTX);break;case 1:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_LEFTY);break;case 11:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_RIGHTX);break;case 14:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_RIGHTY);break;case 17:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_TRIGGERLEFT);break;case 18:value=SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_TRIGGERRIGHT);break;case 15:return (float)SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_RIGHT)-SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_LEFT);case 16:return (float)SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_DOWN)-SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_UP);default:return 0;}return value<0?value/32768.f:value/32767.f;}
float air_input_button(int key){if(!pad)return 0;SDL_GameControllerButton button;switch(key){case 96:button=SDL_CONTROLLER_BUTTON_A;break;case 97:button=SDL_CONTROLLER_BUTTON_B;break;case 99:button=SDL_CONTROLLER_BUTTON_X;break;case 100:button=SDL_CONTROLLER_BUTTON_Y;break;case 102:button=SDL_CONTROLLER_BUTTON_LEFTSHOULDER;break;case 103:button=SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;break;case 104:return air_input_axis(17)>.5;case 105:return air_input_axis(18)>.5;case 106:button=SDL_CONTROLLER_BUTTON_LEFTSTICK;break;case 107:button=SDL_CONTROLLER_BUTTON_RIGHTSTICK;break;case 108:button=SDL_CONTROLLER_BUTTON_START;break;case 109:button=SDL_CONTROLLER_BUTTON_BACK;break;case 82:button=SDL_CONTROLLER_BUTTON_GUIDE;break;case 19:button=SDL_CONTROLLER_BUTTON_DPAD_UP;break;case 20:button=SDL_CONTROLLER_BUTTON_DPAD_DOWN;break;case 21:button=SDL_CONTROLLER_BUTTON_DPAD_LEFT;break;case 22:button=SDL_CONTROLLER_BUTTON_DPAD_RIGHT;break;default:return 0;}return SDL_GameControllerGetButton(pad,button);}
