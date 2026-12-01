#ifndef CHATBOT_H
#define CHATBOT_H

#include <stddef.h>

void bot_load(const char *filename);
void load_allowlist(const char *filename);
void bot_reply(const char *msg, char *reply, size_t reply_size);
void run_cmd(const char *cmd, char *reply, size_t reply_size);

#endif