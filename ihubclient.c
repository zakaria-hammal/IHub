#include <sched.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <time.h>
#include <fcntl.h>
#include <signal.h>
#include <cjson/cJSON.h>
#include "ihubclient.h"

static int server_socket_fd;
static int ishttps = 0;
static SSL_CTX *ctx = NULL;
static SSL *ssl = NULL;
static char *connectionID = NULL;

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
    size_t length = bufferPtr->length;
    if (length > 0) {
        memcpy(dest, bufferPtr->data, length);
    }
    dest[length] = '\0';

    BIO_free_all(bio);
}

typedef struct action_job action_job;
struct action_job
{
    char *action;
    void (*job)(char **params, int nparams);  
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
    int number_of_elements;
};

static AJList jobs =
{
    .number_of_elements = 0,
    .head = NULL
};

static void handler(int sig)
{
    char chunk[4096];
    char *response_buffer = malloc(1);
    if (!response_buffer) return;
    
    response_buffer[0] = '\0';
    int total_received = 0;

    while (1) {
        ssize_t n;
        if (ishttps) {
            n = SSL_read(ssl, chunk, sizeof(chunk) - 1);
        } else {
            n = recv(server_socket_fd, chunk, sizeof(chunk) - 1, MSG_DONTWAIT);
        }
        
        if (n <= 0) {
            break;
        }

        chunk[n] = '\0';
        
        char *new_buffer = realloc(response_buffer, total_received + n + 1);
        if (!new_buffer) {
            perror("Realloc failed");
            break;
        }
        response_buffer = new_buffer;
        
        memcpy(response_buffer + total_received, chunk, n);
        total_received += n;
        response_buffer[total_received] = '\0';
    }
    
    if (total_received > 0) {
        cJSON *root = cJSON_Parse(response_buffer);
        if (root) {
            cJSON *action = cJSON_GetObjectItemCaseSensitive(root, "action");
            cJSON *params = cJSON_GetObjectItemCaseSensitive(root, "params");
            
            if (action && params && cJSON_IsArray(params)) {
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
                    while (p) {
                        if (!strcmp(p->aJob->action, action->valuestring)) {
                            p->aJob->job(sparams, n);
                            break;
                        }
                        p = p->next;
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
    
    free(response_buffer);
}

void On(char *action, void (*job)(char **params, int nparams))
{
    AJListNode *p = jobs.head;

    while (p) {
        if (!strcmp(p->aJob->action, action)) {
            p->aJob->job = job;
            return;
        }
        p = p->next;
    }

    AJListNode *node = malloc(sizeof(AJListNode));
    if (!node) return;
    
    node->aJob = malloc(sizeof(action_job));
    if (!node->aJob) {
        free(node);
        return;
    }
    
    node->aJob->action = malloc(strlen(action) + 1);
    if (!node->aJob->action) {
        free(node->aJob);
        free(node);
        return;
    }
    strcpy(node->aJob->action, action);
    node->aJob->job = job;

    node->next = jobs.head;
    jobs.head = node;
    (jobs.number_of_elements)++;
}

char* Invoke(char *action, char** params, int nparams)
{
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "action", action);
    if (connectionID) {
        cJSON_AddStringToObject(root, "connectionID", connectionID);
    }
    cJSON* params_array = cJSON_CreateArray();

    for (int i = 0; i < nparams; i++) {
        cJSON_AddItemToArray(params_array, cJSON_CreateString(params[i])); 
    }

    cJSON_AddItemToObject(root, "params", params_array);

    char* requestBuffer = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    if (requestBuffer == NULL) {
        perror("cJSON error !!!\n");
        return NULL;
    }

    if (ishttps) {
        SSL_write(ssl, requestBuffer, strlen(requestBuffer));
    } else {
        send(server_socket_fd, requestBuffer, strlen(requestBuffer), 0);
    }

    free(requestBuffer);
    
    char *response = malloc(32);
    strcpy(response, "invoke_sent");
    return response;
}

int startConnection(char *url)
{
    printf("Starting connection to: %s\n", url);
    
    char protocol[10] = {0};
    char http[10] = "http://";
    char https[10] = "https://";

    if(!strncmp(url, http, strlen(http))) {
        strcpy(protocol, http);
        ishttps = 0;
    }
    else if(!strncmp(url, https, strlen(https))) {
        strcpy(protocol, https);
        ishttps = 1;
    }
    else {
        fprintf(stderr, "Invalid protocol: %s\n", url);
        return -1;
    }

    char host[4096] = {0};
    const char *host_start = url + strlen(protocol);
    const char *path_start = strchr(host_start, '/');
    
    if (path_start) {
        size_t host_len = path_start - host_start;
        strncpy(host, host_start, host_len);
        host[host_len] = '\0';
    } else {
        strcpy(host, host_start);
    }

    char port[10] = "80";
    char *colon = strchr(host, ':');
    if (colon) {
        *colon = '\0';
        strcpy(port, colon + 1);
    } else if (ishttps) {
        strcpy(port, "443");
    }

    char path[4096] = "/";
    if (path_start) {
        strcpy(path, path_start);
    }

    server_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket_fd < 0) {
        perror("Socket creation failed");
        return -1;
    }
    
    int opt = 1;
    setsockopt(server_socket_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in server_address;
    memset(&server_address, 0, sizeof(server_address));
    
    if (strcmp(host, "localhost") == 0 || strcmp(host, "127.0.0.1") == 0) {
        server_address.sin_family = AF_INET;
        server_address.sin_port = htons(atoi(port));
        inet_pton(AF_INET, "127.0.0.1", &server_address.sin_addr);
        
        if (connect(server_socket_fd, (struct sockaddr*)&server_address, sizeof(server_address)) < 0) {
            perror("Connection failed");
            close(server_socket_fd);
            return -1;
        }
    } else {
        struct addrinfo hints = {0};
        struct addrinfo *res;
        
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        
        if (getaddrinfo(host, port, &hints, &res) != 0) {
            perror("getaddrinfo failed");
            close(server_socket_fd);
            return -1;
        }
        
        if (connect(server_socket_fd, res->ai_addr, res->ai_addrlen) < 0) {
            perror("Connection failed");
            freeaddrinfo(res);
            close(server_socket_fd);
            return -1;
        }
        freeaddrinfo(res);
    }

    if (ishttps) {
        SSL_library_init();
        SSL_load_error_strings();
        OpenSSL_add_all_algorithms();
        
        ctx = SSL_CTX_new(TLS_client_method());
        if (!ctx) {
            fprintf(stderr, "SSL_CTX_new failed\n");
            close(server_socket_fd);
            return -1;
        }
        
        ssl = SSL_new(ctx);
        SSL_set_fd(ssl, server_socket_fd);

        if (SSL_connect(ssl) != 1) {
            ERR_print_errors_fp(stderr);
            SSL_free(ssl);
            SSL_CTX_free(ctx);
            close(server_socket_fd);
            return -1;
        } 
    }

    char key[32];
    char enckey[100] = {0};
    
    srand(time(NULL));
    for (int i = 0; i < 16; i++) {
        key[i] = rand() & 0xFF;
    }
    base64_encode(enckey, key, 16);

    char requestBuffer[4096];
    snprintf(requestBuffer, sizeof(requestBuffer), 
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: %s\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n", path, host, enckey);

    if (ishttps) {
        SSL_write(ssl, requestBuffer, strlen(requestBuffer));
    } else {
        send(server_socket_fd, requestBuffer, strlen(requestBuffer), 0);
    }

    char response_buffer[4096];
    int total_received = 0;
    
    while (total_received < sizeof(response_buffer) - 1) {
        ssize_t n;
        if (ishttps) {
            n = SSL_read(ssl, response_buffer + total_received, sizeof(response_buffer) - total_received - 1);
        } else {
            n = recv(server_socket_fd, response_buffer + total_received, sizeof(response_buffer) - total_received - 1, 0);
        }
        
        if (n <= 0) {
            break;
        }
        total_received += n;
        response_buffer[total_received] = '\0';
        
        if (strstr(response_buffer, "\r\n\r\n")) {
            break;
        }
    }


    if (strstr(response_buffer, "101 Switching Protocols")) {
        char *accept_start = strstr(response_buffer, "Sec-WebSocket-Accept: ");
        if (accept_start) {
            accept_start += strlen("Sec-WebSocket-Accept: ");
            char *accept_end = strstr(accept_start, "\r\n");
            if (accept_end) {
                if (connectionID) free(connectionID);
                connectionID = malloc(accept_end - accept_start + 1);
                if (connectionID) {
                    strncpy(connectionID, accept_start, accept_end - accept_start);
                    connectionID[accept_end - accept_start] = '\0';
                    printf("Connection ID: %s\n", connectionID);
                }
            }
        }
        
        signal(SIGIO, handler);
        fcntl(server_socket_fd, F_SETOWN, getpid());
        fcntl(server_socket_fd, F_SETFL, O_ASYNC | O_NONBLOCK);
        
        return 0;
    } else {
        fprintf(stderr, "WebSocket handshake failed\n");
        return -1;
    }
}
