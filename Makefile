CC = gcc
CFLAGS = -Wall -Wextra -pthread

all : relaybotd relay

relaybotd: server.c chatbot.c rio.c llm.c
	$(CC) $(CFLAGS) server.c chatbot.c rio.c llm.c -o relaybotd -lcurl -lcjson

relay : client.c rio.c 
	$(CC) $(CFLAGS) client.c rio.c -o relay

clean :
	rm -f relay relaybotd