#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <pipe.h>
#include <stdbool.h>

void keyboard_init(void);

extern volatile bool kb_raw_mode;
extern pipe_t kb_pipe;
extern pipe_t kb_pipe_raw;

extern void keyboard_int_handler(void);

#endif // !KEYBOARD_H
