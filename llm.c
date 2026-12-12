

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <cjson/cJSON.h>
#include "llm.h"

#define API_URL "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent"

struct Memory
{
    char data[65536];
    size_t size;
};

// Receive Gemini response
static size_t receive_data(void *ptr, size_t size,
                           size_t nmemb, void *userdata)
{
    size_t total = size * nmemb;
    struct Memory *mem = userdata;

    if (total >= sizeof(mem->data) - mem->size)
        return 0;

    memcpy(mem->data + mem->size, ptr, total);

    mem->size += total;
    mem->data[mem->size] = '\0';

    return total;
}

// Send question and receive answer
void llm_reply(const char *msg, char *reply,
               size_t reply_size)
{
    if (reply_size == 0)
        return;

    const char *key = getenv("GEMINI_API_KEY");

    if (key == NULL || key[0] == '\0')
    {
        snprintf(reply, reply_size,
                 "Gemini API key is missing");
        return;
    }

    CURL *curl = curl_easy_init();

    if (curl == NULL)
    {
        snprintf(reply, reply_size,
                 "LLM initialization failed");
        return;
    }

    struct Memory response = {0};
    struct curl_slist *headers = NULL;

    char api_header[1024];

    snprintf(api_header, sizeof(api_header),
             "x-goog-api-key: %s", key);

    headers = curl_slist_append(headers,
                               "Content-Type: application/json");

    struct curl_slist *temp =
        curl_slist_append(headers, api_header);

    if (temp == NULL)
    {
        snprintf(reply, reply_size, "Header error");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return;
    }

    headers = temp;

    // Create JSON request
    cJSON *root = cJSON_CreateObject();

    cJSON *contents =
        cJSON_AddArrayToObject(root, "contents");

    cJSON *content = cJSON_CreateObject();

    cJSON_AddItemToArray(contents, content);

    cJSON *parts =
        cJSON_AddArrayToObject(content, "parts");

    cJSON *part = cJSON_CreateObject();

    cJSON_AddStringToObject(part, "text", msg);
    cJSON_AddItemToArray(parts, part);

    cJSON *config =
        cJSON_AddObjectToObject(root, "generationConfig");

    cJSON_AddNumberToObject(config, "maxOutputTokens", 2048);

    char *json_data = cJSON_PrintUnformatted(root);

    if (json_data == NULL)
    {
        snprintf(reply, reply_size, "JSON error");
        cJSON_Delete(root);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return;
    }

    // Configure HTTP request
    curl_easy_setopt(curl, CURLOPT_URL, API_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_data);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
                     receive_data);

    curl_easy_setopt(curl, CURLOPT_WRITEDATA,
                     &response);

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    // Send request
    CURLcode result = curl_easy_perform(curl);

    if (result != CURLE_OK)
    {
        snprintf(reply, reply_size,
                 "LLM is currently unavailable");
    }
    else
    {
        // Parse Gemini response
        cJSON *res = cJSON_Parse(response.data);

        cJSON *candidates =
            cJSON_GetObjectItem(res, "candidates");

        cJSON *candidate =
            cJSON_GetArrayItem(candidates, 0);

        cJSON *answer_content =
            cJSON_GetObjectItem(candidate, "content");

        cJSON *answer_parts =
            cJSON_GetObjectItem(answer_content, "parts");

        cJSON *answer_part =
            cJSON_GetArrayItem(answer_parts, 0);

        cJSON *answer =
            cJSON_GetObjectItem(answer_part, "text");

        if (cJSON_IsString(answer))
        {
            snprintf(reply, reply_size,
                     "%s", answer->valuestring);
        }
        else
        {
            cJSON *error =
                cJSON_GetObjectItem(res, "error");

            cJSON *message =
                cJSON_GetObjectItem(error, "message");

            if (cJSON_IsString(message))
                snprintf(reply, reply_size,
                         "Gemini error: %s",
                         message->valuestring);
            else
                snprintf(reply, reply_size,
                         "No answer received");
        }

        cJSON_Delete(res);
    }

    // Free resources
    cJSON_free(json_data);
    cJSON_Delete(root);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
}
