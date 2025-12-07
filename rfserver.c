#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include "protocol.h"

// Global variables
int server_socket = -1;
pthread_mutex_t file_mutex = PTHREAD_MUTEX_INITIALIZER;
char storage_root[MAX_PATH] = "./storage";

// Forward declarations
void *handle_client(void *client_socket);
int handle_write(int client_sock, CommandMessage *cmd);
int handle_get(int client_sock, CommandMessage *cmd);
int handle_rm(int client_sock, CommandMessage *cmd);
int handle_ls(int client_sock, CommandMessage *cmd);
FileVersionInfo* load_version_info(const char *file_path);
int save_version_info(const char *file_path, FileVersionInfo *info);

// External function declarations (from utils.c)
extern int validate_path(const char *path);
extern void get_version_path(const char *base_path, int version, char *version_path);
extern void get_metadata_path(const char *file_path, char *meta_path);
extern int check_disk_space(const char *path, long required_size);
extern int create_directory_recursive(const char *path);

// Signal handler (CTRL-C)
void sigint_handler(int sig) {
    printf("\n\nShutting down server...\n");
    if (server_socket >= 0) {
        close(server_socket);
    }
    pthread_mutex_destroy(&file_mutex);
    exit(0);
}

// Initialize storage directory
void init_storage() {
    struct stat st = {0};
    
    // Create main storage directory
    if (stat(storage_root, &st) == -1) {
        mkdir(storage_root, 0755);
        printf("Created storage directory: %s\n", storage_root);
    }
    
    // Create versions directory
    char version_dir[MAX_PATH];
    sprintf(version_dir, "%s/.versions", storage_root);
    if (stat(version_dir, &st) == -1) {
        mkdir(version_dir, 0755);
        printf("Created versions directory: %s\n", version_dir);
    }
}

// Main function
int main(int argc, char *argv[]) {
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_size;
    
    // Set up signal handler
    signal(SIGINT, sigint_handler);
    
    // Initialize storage
    init_storage();
    
    // Create socket
    server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        printf("ERROR: Failed to create socket\n");
        return 1;
    }
    
    // Allow port reuse
    int opt = 1;
    if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        printf("WARNING: Failed to set SO_REUSEADDR\n");
    }
    
    // Configure server address
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT);
    server_addr.sin_addr.s_addr = INADDR_ANY;
    
    // Bind
    if (bind(server_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        printf("ERROR: Failed to bind to port %d\n", SERVER_PORT);
        close(server_socket);
        return 1;
    }
    
    // Listen
    if (listen(server_socket, 10) < 0) {
        printf("ERROR: Failed to listen on port %d\n", SERVER_PORT);
        close(server_socket);
        return 1;
    }
    
    printf("Remote File Server started on port %d\n", SERVER_PORT);
    printf("Storage root: %s\n", storage_root);
    printf("Press CTRL-C to stop the server\n\n");
    
    // Main loop: accept client connections
    client_size = sizeof(client_addr);
    while (1) {
        int *client_sock = malloc(sizeof(int));
        if (client_sock == NULL) {
            printf("ERROR: Failed to allocate memory\n");
            continue;
        }
        
        *client_sock = accept(server_socket, (struct sockaddr*)&client_addr, &client_size);
        
        if (*client_sock < 0) {
            printf("ERROR: Failed to accept client connection\n");
            free(client_sock);
            continue;
        }
        
        printf("Client connected from %s:%d\n", 
               inet_ntoa(client_addr.sin_addr), 
               ntohs(client_addr.sin_port));
        
        // Create thread to handle client
        pthread_t thread_id;
        if (pthread_create(&thread_id, NULL, handle_client, client_sock) != 0) {
            printf("ERROR: Failed to create thread\n");
            close(*client_sock);
            free(client_sock);
            continue;
        }
        
        // Detach thread, automatically reclaim resources
        pthread_detach(thread_id);
    }
    
    close(server_socket);
    return 0;
}

// Client handler thread
void *handle_client(void *client_socket) {
    int sock = *(int*)client_socket;
    free(client_socket);
    
    CommandMessage cmd;
    ResponseMessage resp;
    
    // Receive command
    int bytes = recv(sock, &cmd, sizeof(cmd), 0);
    if (bytes <= 0) {
        printf("Client disconnected\n");
        close(sock);
        pthread_exit(NULL);
    }
    
    printf("Received command: %s %s %s\n", cmd.command, cmd.arg1, cmd.arg2);
    
    // Handle STOP command
    if (strcmp(cmd.command, CMD_STOP) == 0) {
        printf("Received STOP command. Shutting down...\n");
        close(sock);
        close(server_socket);
        exit(0);
    }
    
    // Route to handler function
    int result = STATUS_ERROR;
    if (strcmp(cmd.command, CMD_WRITE) == 0) {
        result = handle_write(sock, &cmd);
    }
    else if (strcmp(cmd.command, CMD_GET) == 0) {
        result = handle_get(sock, &cmd);
    }
    else if (strcmp(cmd.command, CMD_RM) == 0) {
        result = handle_rm(sock, &cmd);
    }
    else if (strcmp(cmd.command, CMD_LS) == 0) {
        result = handle_ls(sock, &cmd);
    }
    else {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_ERROR;
        sprintf(resp.message, "Unknown command: %s", cmd.command);
        send(sock, &resp, sizeof(resp), 0);
    }
    
    printf("Command completed with status: %d\n", result);
    close(sock);
    pthread_exit(NULL);
}

// Handle WRITE command (with version control)
int handle_write(int client_sock, CommandMessage *cmd) {
    ResponseMessage resp;
    FILE *fp;
    char buffer[BUFFER_SIZE];
    char full_path[MAX_PATH];
    char dir_path[MAX_PATH];
    
    // Validate path
    if (!validate_path(cmd->arg2)) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_INVALID_PATH;
        sprintf(resp.message, "Invalid path: %s", cmd->arg2);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_INVALID_PATH;
    }
    
    // Build full path
    sprintf(full_path, "%s/%s", storage_root, cmd->arg2);
    
    // Check disk space
    if (!check_disk_space(storage_root, cmd->file_size)) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_OUT_OF_STORAGE;
        strcpy(resp.message, "Out of storage space");
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_OUT_OF_STORAGE;
    }
    
    // Create directory structure
    strcpy(dir_path, full_path);
    char *last_slash = strrchr(dir_path, '/');
    if (last_slash != NULL) {
        *last_slash = '\0';
        create_directory_recursive(dir_path);
    }
    
    // Ensure .versions directory exists
    sprintf(dir_path, "%s/.versions", storage_root);
    create_directory_recursive(dir_path);
    
    // Acquire file lock
    pthread_mutex_lock(&file_mutex);
    
    // Load version info
    FileVersionInfo *info = load_version_info(cmd->arg2);
    
    // If file exists, save as old version
    if (access(full_path, F_OK) == 0) {
        char version_path[MAX_PATH];
        get_version_path(full_path, info->current_version, version_path);
        
        // Create version directory
        char *vs = strrchr(version_path, '/');
        if (vs != NULL) {
            char vdir[MAX_PATH];
            strncpy(vdir, version_path, vs - version_path);
            vdir[vs - version_path] = '\0';
            create_directory_recursive(vdir);
        }
        
        rename(full_path, version_path);
        printf("Saved old version as: %s\n", version_path);
    }
    
    // Open new file
    fp = fopen(full_path, "wb");
    if (fp == NULL) {
        pthread_mutex_unlock(&file_mutex);
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_ERROR;
        sprintf(resp.message, "Cannot create file: %s", cmd->arg2);
        send(client_sock, &resp, sizeof(resp), 0);
        free(info);
        return STATUS_ERROR;
    }
    
    // Receive file data
    long remaining = cmd->file_size;
    long total_received = 0;
    while (remaining > 0) {
        int to_read = (remaining < BUFFER_SIZE) ? remaining : BUFFER_SIZE;
        int bytes = recv(client_sock, buffer, to_read, 0);
        
        if (bytes <= 0) {
            fclose(fp);
            remove(full_path);
            pthread_mutex_unlock(&file_mutex);
            free(info);
            return STATUS_ERROR;
        }
        
        fwrite(buffer, 1, bytes, fp);
        remaining -= bytes;
        total_received += bytes;
    }
    
    fclose(fp);
    
    // Update version info
    info->current_version++;
    info->version_count++;
    info->timestamps[info->current_version] = time(NULL);
    save_version_info(cmd->arg2, info);
    free(info);
    
    pthread_mutex_unlock(&file_mutex);
    
    printf("File written: %s (%ld bytes, version %d)\n", 
           full_path, total_received, info->current_version);
    
    // Send success response
    memset(&resp, 0, sizeof(resp));
    resp.status = STATUS_OK;
    sprintf(resp.message, "File written successfully (version %d)", info->current_version);
    send(client_sock, &resp, sizeof(resp), 0);
    
    return STATUS_OK;
}

// Handle GET command (with version support)
int handle_get(int client_sock, CommandMessage *cmd) {
    ResponseMessage resp;
    FILE *fp;
    char buffer[BUFFER_SIZE];
    char full_path[MAX_PATH];
    struct stat st;
    
    // Validate path
    if (!validate_path(cmd->arg1)) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_INVALID_PATH;
        sprintf(resp.message, "Invalid path: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_INVALID_PATH;
    }
    
    // Build file path
    if (cmd->version > 0) {
        // Request specific version
        char base_path[MAX_PATH];
        sprintf(base_path, "%s/%s", storage_root, cmd->arg1);
        get_version_path(base_path, cmd->version, full_path);
    } else {
        // Request current version
        sprintf(full_path, "%s/%s", storage_root, cmd->arg1);
    }
    
    // Open file
    fp = fopen(full_path, "rb");
    if (fp == NULL) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_FILE_NOT_FOUND;
        sprintf(resp.message, "File not found: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_FILE_NOT_FOUND;
    }
    
    // Get file size
    stat(full_path, &st);
    
    // Send success response header
    memset(&resp, 0, sizeof(resp));
    resp.status = STATUS_OK;
    resp.data_size = st.st_size;
    sprintf(resp.message, "File found");
    send(client_sock, &resp, sizeof(resp), 0);
    
    // Send file data
    long total_sent = 0;
    size_t bytes_read;
    while ((bytes_read = fread(buffer, 1, BUFFER_SIZE, fp)) > 0) {
        if (send(client_sock, buffer, bytes_read, 0) < 0) {
            fclose(fp);
            printf("ERROR: Failed to send file data\n");
            return STATUS_ERROR;
        }
        total_sent += bytes_read;
    }
    
    fclose(fp);
    printf("File sent: %s (%ld bytes)\n", full_path, total_sent);
    
    return STATUS_OK;
}

// Handle RM command
int handle_rm(int client_sock, CommandMessage *cmd) {
    ResponseMessage resp;
    char full_path[MAX_PATH];
    
    // Validate path
    if (!validate_path(cmd->arg1)) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_INVALID_PATH;
        sprintf(resp.message, "Invalid path: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_INVALID_PATH;
    }
    
    // Build full path
    sprintf(full_path, "%s/%s", storage_root, cmd->arg1);
    
    // Acquire file lock
    pthread_mutex_lock(&file_mutex);
    
    // Check if file exists
    if (access(full_path, F_OK) != 0) {
        pthread_mutex_unlock(&file_mutex);
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_FILE_NOT_FOUND;
        sprintf(resp.message, "File not found: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_FILE_NOT_FOUND;
    }
    
    // Delete file
    if (remove(full_path) != 0) {
        pthread_mutex_unlock(&file_mutex);
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_ERROR;
        sprintf(resp.message, "Failed to delete: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_ERROR;
    }
    
    pthread_mutex_unlock(&file_mutex);
    
    printf("File deleted: %s\n", full_path);
    
    // Send success response
    memset(&resp, 0, sizeof(resp));
    resp.status = STATUS_OK;
    sprintf(resp.message, "File deleted successfully");
    send(client_sock, &resp, sizeof(resp), 0);
    
    return STATUS_OK;
}

// Handle LS command (display version info)
int handle_ls(int client_sock, CommandMessage *cmd) {
    ResponseMessage resp;
    char output[BUFFER_SIZE];
    FileVersionInfo *info;
    
    // Validate path
    if (!validate_path(cmd->arg1)) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_INVALID_PATH;
        sprintf(resp.message, "Invalid path: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        return STATUS_INVALID_PATH;
    }
    
    // Load version info
    info = load_version_info(cmd->arg1);
    
    if (info->version_count == 0) {
        memset(&resp, 0, sizeof(resp));
        resp.status = STATUS_FILE_NOT_FOUND;
        sprintf(resp.message, "No version information for: %s", cmd->arg1);
        send(client_sock, &resp, sizeof(resp), 0);
        free(info);
        return STATUS_FILE_NOT_FOUND;
    }
    
    // Format output
    char *ptr = output;
    ptr += sprintf(ptr, "File: %s\n", cmd->arg1);
    ptr += sprintf(ptr, "Versions: %d\n\n", info->version_count);
    
    for (int i = 1; i <= info->current_version; i++) {
        char time_str[64];
        struct tm *tm_info = localtime(&info->timestamps[i]);
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);
        
        if (i == info->current_version) {
            ptr += sprintf(ptr, "Version %d: %s (current)\n", i, time_str);
        } else {
            ptr += sprintf(ptr, "Version %d: %s\n", i, time_str);
        }
    }
    
    free(info);
    
    // Send response
    memset(&resp, 0, sizeof(resp));
    resp.status = STATUS_OK;
    resp.data_size = strlen(output);
    strcpy(resp.message, "Version info retrieved");
    send(client_sock, &resp, sizeof(resp), 0);
    send(client_sock, output, strlen(output), 0);
    
    return STATUS_OK;
}

// Load version info
FileVersionInfo* load_version_info(const char *file_path) {
    FileVersionInfo *info = malloc(sizeof(FileVersionInfo));
    memset(info, 0, sizeof(FileVersionInfo));
    
    strcpy(info->filename, file_path);
    
    char meta_path[MAX_PATH];
    sprintf(meta_path, "%s/", storage_root);
    get_metadata_path(file_path, meta_path + strlen(meta_path));
    
    FILE *fp = fopen(meta_path, "rb");
    if (fp != NULL) {
        fread(info, sizeof(FileVersionInfo), 1, fp);
        fclose(fp);
    }
    
    return info;
}

// Save version info
int save_version_info(const char *file_path, FileVersionInfo *info) {
    char meta_path[MAX_PATH];
    sprintf(meta_path, "%s/", storage_root);
    get_metadata_path(file_path, meta_path + strlen(meta_path));
    
    // Ensure directory exists
    char dir_path[MAX_PATH];
    strcpy(dir_path, meta_path);
    char *last_slash = strrchr(dir_path, '/');
    if (last_slash != NULL) {
        *last_slash = '\0';
        create_directory_recursive(dir_path);
    }
    
    FILE *fp = fopen(meta_path, "wb");
    if (fp == NULL) {
        printf("ERROR: Cannot create metadata file: %s\n", meta_path);
        return -1;
    }
    
    fwrite(info, sizeof(FileVersionInfo), 1, fp);
    fclose(fp);
    
    return 0;
}