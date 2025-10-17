#ifndef IHUBCLIENT
#define IHUBCLIENT

void On(char *action, void (*job)(char **params, int nparams));
char* Invoke(char *action, char** params, int nparams);
int startConnection(char *url);

#endif
