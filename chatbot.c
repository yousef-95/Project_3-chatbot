
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include "chatbot.h"

char questions[100][1026];
char answers[100][1026];
char commands[100][100];

int count = 0;
int cmd_count = 0;


// Load responses into memory
void bot_load(const char *filename)
{
    FILE *fp;
    char line[2048];
    char *question;
    char *answer;

    fp = fopen(filename, "r");

    if (fp == NULL)
    {
        perror("Responses file");
        exit(1);
    }

    count = 0;

    while (count < 100 &&
           fgets(line, sizeof(line), fp) != NULL)
    {
        question = strtok(line, "|");
        answer = strtok(NULL, "\r\n");

        if (question != NULL && answer != NULL)
        {
            snprintf(questions[count], 1026, "%s", question);
            snprintf(answers[count], 1026, "%s", answer);

            count++;
        }
    }

    fclose(fp);
}


// Load allowed commands
void load_allowlist(const char *filename)
{
    FILE *fp;
    char line[100];

    fp = fopen(filename, "r");

    if (fp == NULL)
    {
        perror("Allowlist file");
        exit(1);
    }

    cmd_count = 0;

    while (cmd_count < 100 &&
           fgets(line, sizeof(line), fp) != NULL)
    {
        line[strcspn(line, "\r\n")] = '\0';

        if (strlen(line) > 0)
        {
            strcpy(commands[cmd_count], line);
            cmd_count++;
        }
    }

    fclose(fp);
}


// Find the correct response
static void find_reply(const char *msg, char *reply,
                       size_t reply_size)
{
    int i;

    for (i = 0; i < count; i++)
    {
        if (strcmp(msg, questions[i]) == 0)
        {
            snprintf(reply, reply_size, "%s", answers[i]);
            return;
        }
    }

    snprintf(reply, reply_size, "I don't understand");
}


// Execute an allowed Unix command
static void execute_cmd(const char *cmd, char *reply,
                        size_t reply_size)
{
    int i;
    int found = 0;
    int fd[2];
    int status;
    pid_t pid;
    ssize_t n;
    char buffer[1024];
    size_t total = 0;

    const char *command = cmd;
    const char *seconds = NULL;

    // Check sleep command and its argument
    if (strncmp(cmd, "sleep ", 6) == 0)
    {
        command = "sleep";
        seconds = cmd + 6;

        if (*seconds == '\0' ||
            strspn(seconds, "0123456789") != strlen(seconds))
        {
            snprintf(reply, reply_size, "Invalid sleep time");
            return;
        }
    }

    // Check if the command is allowed
    for (i = 0; i < cmd_count; i++)
    {
        if (strcmp(command, commands[i]) == 0)
        {
            found = 1;
            break;
        }
    }

    if (found == 0)
    {
        snprintf(reply, reply_size, "Command not allowed");
        return;
    }

    if (strcmp(command, "sleep") == 0 && seconds == NULL)
    {
        snprintf(reply, reply_size, "Usage: sleep <seconds>");
        return;
    }

    // Create command output pipe
    if (pipe(fd) == -1)
    {
        snprintf(reply, reply_size, "Pipe failed");
        return;
    }

    // Restore default SIGCHLD behavior in chatbot process
    signal(SIGCHLD, SIG_DFL);

    pid = fork();

    if (pid == -1)
    {
        close(fd[0]);
        close(fd[1]);

        snprintf(reply, reply_size, "Fork failed");
        return;
    }

    if (pid == 0)
    {
        close(fd[0]);

        // Redirect command output
        if (dup2(fd[1], STDOUT_FILENO) == -1 ||
            dup2(fd[1], STDERR_FILENO) == -1)
            _exit(1);

        close(fd[1]);

        // Set a 5-second time limit
        sigset_t mask;

        sigemptyset(&mask);
        sigaddset(&mask, SIGALRM);
        sigprocmask(SIG_UNBLOCK, &mask, NULL);

        signal(SIGALRM, SIG_DFL);
        alarm(5);

        // Execute sleep with the requested time
        if (seconds != NULL)
        {
            execlp("sleep", "sleep", seconds, (char *)NULL);
        }
        else
        {
            execlp(cmd, cmd, (char *)NULL);
        }

        perror("Command failed");
        _exit(1);
    }
    else
    {
        close(fd[1]);

        // Read command output
        while ((n = read(fd[0], buffer,
                         sizeof(buffer))) != 0)
        {
            if (n < 0)
            {
                if (errno == EINTR)
                    continue;

                break;
            }

            for (i = 0; i < n; i++)
            {
                if (total < reply_size - 1)
                {
                    reply[total] = buffer[i];
                    total++;
                }
            }
        }

        reply[total] = '\0';

        close(fd[0]);

        // Wait for the command process
        pid_t result;

        do
        {
            result = waitpid(pid, &status, 0);
        }
        while (result == -1 && errno == EINTR);

        if (result > 0 && WIFSIGNALED(status))
        {
            if (WTERMSIG(status) == SIGALRM)
            {
                snprintf(reply, reply_size,
                         "Command timed out");
            }
        }

        // Return a message when sleep finishes successfully
        if (result > 0 && WIFEXITED(status) &&
            WEXITSTATUS(status) == 0 && seconds != NULL)
        {
            snprintf(reply, reply_size,
                     "Sleep completed successfully");
        }
    }
}


// Write all data to a pipe
static int write_data(int fd, const char *msg)
{
    size_t total = 0;
    size_t length = strlen(msg);
    ssize_t n;

    while (total < length)
    {
        n = write(fd, msg + total, length - total);

        if (n < 0 && errno == EINTR)
            continue;

        if (n <= 0)
            return -1;

        total += n;
    }

    return 0;
}


// Read data from a pipe
static void read_data(int fd, char *msg, size_t size)
{
    char buffer[1024];
    size_t total = 0;
    ssize_t n;
    int i;

    while ((n = read(fd, buffer, sizeof(buffer))) != 0)
    {
        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            break;
        }

        for (i = 0; i < n; i++)
        {
            if (total < size - 1)
            {
                msg[total] = buffer[i];
                total++;
            }
        }
    }

    msg[total] = '\0';
}


// Communication between server and chatbot
static void communicate(const char *msg, char *reply,
                        size_t reply_size, int is_cmd)
{
    int p1[2];
    int p2[2];
    pid_t pid;

    if (reply_size == 0)
        return;

    if (strlen(msg) >= 1026)
    {
        snprintf(reply, reply_size, "Message too long");
        return;
    }

    // Server to chatbot
    if (pipe(p1) == -1)
    {
        snprintf(reply, reply_size, "Pipe failed");
        return;
    }

    // Chatbot to server
    if (pipe(p2) == -1)
    {
        close(p1[0]);
        close(p1[1]);

        snprintf(reply, reply_size, "Pipe failed");
        return;
    }

    pid = fork();

    if (pid == -1)
    {
        close(p1[0]);
        close(p1[1]);
        close(p2[0]);
        close(p2[1]);

        snprintf(reply, reply_size, "Fork failed");
        return;
    }

    if (pid == 0)
    {
        char message[1026];
        char response[1026];

        close(p1[1]);
        close(p2[0]);

        // Receive message from server
        read_data(p1[0], message, sizeof(message));
        close(p1[0]);

        // Check message type
        if (is_cmd == 0)
        {
            find_reply(message, response,
                       sizeof(response));
        }
        else
        {
            execute_cmd(message, response,
                        sizeof(response));
        }

        // Send response to server
        write_data(p2[1], response);

        close(p2[1]);
        _exit(0);
    }
    else
    {
        close(p1[0]);
        close(p2[1]);

        // Send message to chatbot
        int result = write_data(p1[1], msg);
        close(p1[1]);

        // Receive chatbot response
        read_data(p2[0], reply, reply_size);
        close(p2[0]);

        while (waitpid(pid, NULL, 0) == -1 &&
               errno == EINTR)
        {
        }

        if (result == -1)
            snprintf(reply, reply_size, "Write failed");
    }
}


// Normal messages
void bot_reply(const char *msg, char *reply,
               size_t reply_size)
{
    communicate(msg, reply, reply_size, 0);
}


// Unix commands
void run_cmd(const char *cmd, char *reply,
             size_t reply_size)
{
    communicate(cmd, reply, reply_size, 1);
}
