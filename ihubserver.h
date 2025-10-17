#ifndef IHUBSERVER
#define IHUBSERVER

void associate_action_job(char *action, char* (*job)(char **params, int nparams));
void add_client_to_groupe(int client_fd, char* connectionID, char *groupeID);
void send_to_caller(char *action, char **params, int n);
void send_to_all(char *action, char **params, int n);
void send_to_others(char *action, char **params, int n);
void send_to_group(char *groupeID,char *action, char **params, int n);
void run_server(int port);

#endif
