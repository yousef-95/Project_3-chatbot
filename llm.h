#ifndef LLM_H
#define LLM_H

#include <stddef.h>

void llm_reply(const char *msg, char *reply,
               size_t reply_size);

#endif