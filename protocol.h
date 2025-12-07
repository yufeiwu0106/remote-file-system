#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <time.h>

#define MAX_PATH 512
#define MAX_COMMAND 16
#define BUFFER_SIZE 8192
#define MAX_VERSIONS 100
#define SERVER_PORT 7768
#define SERVER_IP "127.0.0.1"

// Command types
#define CMD_WRITE "WRITE"
#define CMD_GET "GET"
#define CMD_RM "RM"
#define CMD_LS "LS"
#define CMD_STOP "STOP"

// Response status codes
#define STATUS_OK 0
#define STATUS_ERROR -1
#define STATUS_FILE_NOT_FOUND -2
#define STATUS_OUT_OF_STORAGE -3
#define STATUS_INVALID_PATH -4

// Protocol message structure
typedef struct {
    char command[MAX_COMMAND];      // command: WRITE, GET, RM, LS
    char arg1[MAX_PATH];             // first argument (local path/remote path)
    char arg2[MAX_PATH];             // second argument (remote path/local path)
    long file_size;                  // file size (bytes)
    int version;                     // requested version number (0=latest, >0=specific version)
} CommandMessage;

// Response message structure
typedef struct {
    int status;                      // status code
    long data_size;                  // returned data size
    char message[256];               // error or success message
} ResponseMessage;

// File version information
typedef struct {
    char filename[MAX_PATH];
    int current_version;
    int version_count;
    time_t timestamps[MAX_VERSIONS];
} FileVersionInfo;

// Utility function declarations
int validate_path(const char *path);
void get_version_path(const char *base_path, int version, char *version_path);
void get_metadata_path(const char *file_path, char *meta_path);

#endif // PROTOCOL_H