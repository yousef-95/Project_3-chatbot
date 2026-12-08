CC = gcc
CFLAGS = -Wall -Wextra
all : relaybotd relay

relaybotd : server.c chatbot.c rio.c 
	$(CC) $(CFLAGS) server.c chatbot.c rio.c -o relaybotd

relay : client.c rio.c 
	$(CC) $(CFLAGS) client.c rio.c -o relay

clean :
	rm -f relay relaybotd