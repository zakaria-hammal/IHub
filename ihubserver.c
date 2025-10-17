#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <cjson/cJSON.h>
#include <fcntl.h>
#include "ihubserver.h"

#define MAX_EVENTS 128

static int count = 0;
static int current_client_fd;

static void base64_encode(char *dest, char *src, size_t src_len)
{
    BIO *bio, *b64;
    BUF_MEM *bufferPtr;

    b64 = BIO_new(BIO_f_base64());
    bio = BIO_new(BIO_s_mem());
    bio = BIO_push(b64, bio);

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL);
    BIO_write(bio, src, src_len);
    BIO_flush(bio);

    BIO_get_mem_ptr(bio, &bufferPtr);
    memcpy(dest, bufferPtr->data, bufferPtr->length);
    dest[bufferPtr->length] = '\0';

    BIO_free_all(bio);
}

typedef struct action_job action_job;
struct action_job
{
    char *action;
    char* (*job)(char **params, int nparams);  
};

typedef struct AJListNode AJListNode;
struct AJListNode 
{
    action_job *aJob;
    AJListNode* next;
};

typedef struct AJList AJList;
struct AJList 
{
    AJListNode* head;
    int numeber_of_elements;
};

static AJList jobs =
{
    .numeber_of_elements = 0,
    .head = NULL
};

typedef struct Client Client;
struct Client
{
    int client_socket_fd;
    char *connectionID;
};

typedef struct GroupeNode GroupeNode;
struct GroupeNode
{
    Client client;
    GroupeNode *next;
};

typedef struct Groupe Groupe;
struct Groupe
{
    GroupeNode *head;
    int numeber_of_elements;
};

typedef struct GroupeListNode GroupeListNode;
struct GroupeListNode
{
    char *groupeID;
    Groupe groupe;
    GroupeListNode *next;
};

typedef struct GroupeList GroupeList;
struct GroupeList
{
    GroupeListNode *head;
    int numeber_of_elements;
};

static GroupeList groupes = 
{
    .numeber_of_elements = 0,
    .head = NULL
};

static Groupe all =
{
    .numeber_of_elements = 0,
    .head = NULL
};

void associate_action_job(char *action, char* (*job)(char **params, int nparams))
{
    AJListNode *p = jobs.head;

    while (p) 
    {
        if (!strcmp(p->aJob->action, action)) 
        {
            p->aJob->job = job;
            return;
        }

        p = p->next;
    }

    AJListNode *node = malloc(sizeof(AJListNode));
    node->aJob = malloc(sizeof(action_job));
    node->aJob->action = malloc(strlen(action) + 1);
    strcpy(node->aJob->action, action);
    node->aJob->job = job;

    node->next = jobs.head;
    jobs.head = node;
    (jobs.numeber_of_elements)++;
}

void add_client_to_groupe(int client_fd, char* connectionID, char *groupeID)
{
    GroupeListNode *p = groupes.head;
    GroupeNode *gn = malloc(sizeof(GroupeNode));
    if (!gn) return;
    
    gn->client.client_socket_fd = client_fd;
    gn->client.connectionID = malloc(strlen(connectionID) + 1);
    if (!gn->client.connectionID) {
        free(gn);
        return;
    }
    strcpy(gn->client.connectionID, connectionID);
    gn->next = NULL;

    while (p) {
        if (!strcmp(p->groupeID, groupeID)) {
            gn->next = p->groupe.head;
            p->groupe.head = gn;
            (p->groupe.numeber_of_elements)++;
            return;
        }
        p = p->next;
    }

    p = malloc(sizeof(GroupeListNode));
    if (!p) {
        free(gn->client.connectionID);
        free(gn);
        return;
    }
    
    p->groupeID = malloc(strlen(groupeID) + 1);
    if (!p->groupeID) {
        free(p);
        free(gn->client.connectionID);
        free(gn);
        return;
    }
    strcpy(p->groupeID, groupeID);
    p->groupe.head = gn;
    p->groupe.numeber_of_elements = 1;
    p->next = groupes.head;
    groupes.head = p;
    groupes.numeber_of_elements++;
}

void send_to_caller(char *action, char **params, int n)
{
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "action", action);
    cJSON* params_array = cJSON_CreateArray();

    for (int i = 0; i < n; i++) 
    {
        cJSON_AddItemToArray(params_array, cJSON_CreateString(params[i])); 
    }

    cJSON_AddItemToObject(root, "params", params_array);

    char* requestBuffer = cJSON_Print(root);
    cJSON_Delete(root);

    if (requestBuffer == NULL)
    {
        perror("cJSON error !!!\n");
        return;
    }

    send(current_client_fd, requestBuffer, strlen(requestBuffer), 0);
}

void send_to_all(char *action, char **params, int n)
{
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "action", action);
    cJSON* params_array = cJSON_CreateArray();

    for (int i = 0; i < n; i++) 
    {
        cJSON_AddItemToArray(params_array, cJSON_CreateString(params[i])); 
    }

    cJSON_AddItemToObject(root, "params", params_array);

    char* requestBuffer = cJSON_Print(root);
    cJSON_Delete(root);

    if (requestBuffer == NULL)
    {
        perror("cJSON error !!!\n");
        return;
    }
    
    GroupeNode *q = all.head;
    
    while (q) 
    {
        send(q->client.client_socket_fd, requestBuffer, strlen(requestBuffer), 0);
        q = q->next;
    }
    
}

void send_to_others(char *action, char **params, int n)
{
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "action", action);
    cJSON* params_array = cJSON_CreateArray();

    for (int i = 0; i < n; i++) 
    {
        cJSON_AddItemToArray(params_array, cJSON_CreateString(params[i])); 
    }

    cJSON_AddItemToObject(root, "params", params_array);

    char* requestBuffer = cJSON_Print(root);
    cJSON_Delete(root);

    if (requestBuffer == NULL)
    {
        perror("cJSON error !!!\n");
        return;
    }
    
    GroupeNode *q = all.head;
    
    while (q) 
    {
        if (q->client.client_socket_fd != current_client_fd) 
        {
            send(q->client.client_socket_fd, requestBuffer, strlen(requestBuffer), 0);
        }
        
        q = q->next;
    }
    
}

void send_to_group(char *groupeID,char *action, char **params, int n)
{
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "action", action);
    cJSON* params_array = cJSON_CreateArray();

    for (int i = 0; i < n; i++) 
    {
        cJSON_AddItemToArray(params_array, cJSON_CreateString(params[i])); 
    }

    cJSON_AddItemToObject(root, "params", params_array);

    char* requestBuffer = cJSON_Print(root);
    cJSON_Delete(root);

    if (requestBuffer == NULL)
    {
        perror("cJSON error !!!\n");
        return;
    }
    
    GroupeListNode *q = groupes.head;
    
    while (q && strcmp(q->groupeID, groupeID)) 
    {
        q = q->next;
    }
    
    if (q) 
    {
        GroupeNode *p = q->groupe.head;

        while (p) 
        {
            send(p->client.client_socket_fd, requestBuffer, strlen(requestBuffer), 0);
            p = p->next;
        }
    }
}

void run_server(int port)
{
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return;
    }
    
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr*)&address, sizeof(address)) < 0) {
        perror("bind");
        close(server_fd);
        return;
    }
    
    if (listen(server_fd, SOMAXCONN) < 0) {
        perror("listen");
        close(server_fd);
        return;
    }

    int epoll_fd = epoll_create1(0);
    if (epoll_fd < 0) {
        perror("epoll_create1");
        close(server_fd);
        return;
    }

    struct epoll_event ev, events[MAX_EVENTS];
    ev.events = EPOLLIN;
    ev.data.fd = server_fd;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &ev) < 0) {
        perror("epoll_ctl");
        close(epoll_fd);
        close(server_fd);
        return;
    }

    printf("Server running on port: %d\n", port);

    while (1) {
        int nfds = epoll_wait(epoll_fd, events, MAX_EVENTS, -1);
        if (nfds == -1) {
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nfds; i++) {
            if (events[i].data.fd == server_fd) {
                int client_fd = accept(server_fd, NULL, NULL);
                if (client_fd < 0) {
                    perror("accept");
                    continue;
                }

                char buffer[4096];
                ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
                if (bytes_read > 0) {
                    buffer[bytes_read] = '\0';
                    
                    char *key_start = strstr(buffer, "Sec-WebSocket-Key: ");
                    if (key_start) {
                        key_start += strlen("Sec-WebSocket-Key: ");
                        char *key_end = strstr(key_start, "\r\n");
                        if (key_end) {
                            char client_key[100];
                            int key_len = key_end - key_start;
                            strncpy(client_key, key_start, key_len);
                            client_key[key_len] = '\0';
                            
                            char accept_key[100] = {0};
                            base64_encode(accept_key, client_key, strlen(client_key));
                            
                            char response[1024];
                            snprintf(response, sizeof(response),
                                "HTTP/1.1 101 Switching Protocols\r\n"
                                "Upgrade: websocket\r\n"
                                "Connection: Upgrade\r\n"
                                "Sec-WebSocket-Accept: %s\r\n"
                                "\r\n", accept_key);
                            
                            send(client_fd, response, strlen(response), 0);
                            
                            GroupeNode *node = malloc(sizeof(GroupeNode));
                            if (node) {
                                node->client.client_socket_fd = client_fd;
                                node->client.connectionID = malloc(strlen(accept_key) + 1);
                                if (node->client.connectionID) {
                                    strcpy(node->client.connectionID, accept_key);
                                }
                                node->next = all.head;
                                all.head = node;
                                all.numeber_of_elements++;
                            }
                            
                            ev.events = EPOLLIN | EPOLLET;
                            ev.data.fd = client_fd;
                            epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &ev);
                        }
                    }
                }
            } else {
                int client_fd = events[i].data.fd;
                current_client_fd = client_fd;
                
                char buffer[4096];
                ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
                
                if (bytes_read <= 0) {
                    if (bytes_read == 0) {
                        printf("Client %d disconnected\n", client_fd);
                    }
                    
                    GroupeNode *prev = NULL;
                    GroupeNode *current = all.head;
                    while (current) {
                        if (current->client.client_socket_fd == client_fd) {
                            if (prev) {
                                prev->next = current->next;
                            } else {
                                all.head = current->next;
                            }
                            free(current->client.connectionID);
                            free(current);
                            all.numeber_of_elements--;
                            break;
                        }
                        prev = current;
                        current = current->next;
                    }
                    
                    close(client_fd);
                    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL);
                } else { 
                    buffer[bytes_read] = '\0';
                    
                    cJSON *root = cJSON_Parse(buffer);
                    if (root) {
                        cJSON *action = cJSON_GetObjectItemCaseSensitive(root, "action");
                        cJSON *params = cJSON_GetObjectItemCaseSensitive(root, "params");
                        
                        if (action && cJSON_IsString(action) && params && cJSON_IsArray(params)) {
                            int n = cJSON_GetArraySize(params);
                            char **sparams = malloc(n * sizeof(char*));
                            
                            if (sparams) {
                                cJSON *item;
                                int i = 0;
                                cJSON_ArrayForEach(item, params) {
                                    if (cJSON_IsString(item)) {
                                        sparams[i] = malloc(strlen(item->valuestring) + 1);
                                        strcpy(sparams[i], item->valuestring);
                                        i++;
                                    }
                                }

                                AJListNode *p = jobs.head;
                                char *response = NULL;
                                while (p) {
                                    if (!strcmp(p->aJob->action, action->valuestring)) {
                                        response = p->aJob->job(sparams, n);
                                        break;
                                    }
                                    p = p->next;
                                }
                                
                                if (response) {
                                    cJSON *response_json = cJSON_CreateObject();
                                    cJSON_AddStringToObject(response_json, "response", response);
                                    char *response_str = cJSON_PrintUnformatted(response_json);
                                    if (response_str) {
                                        send(client_fd, response_str, strlen(response_str), 0);
                                        free(response_str);
                                    }
                                    cJSON_Delete(response_json);
                                }
                                
                                for (int j = 0; j < i; j++) {
                                    free(sparams[j]);
                                }
                                free(sparams);
                            }
                        }
                        cJSON_Delete(root);
                    }
                }
            }
        }
    }
    
    close(epoll_fd);
    close(server_fd);
}
