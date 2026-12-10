#include "fakejni.h"
void air_input_setup(jobject view);
void air_input_poll(void);
int air_input_device(void);
const char *air_input_device_name(void);
float air_input_axis(int axis);
float air_input_button(int key);
int air_input_quit(void);
