// This file contains the handlers for other commands
// Should be merged with rfserver.c or compiled as a separate module

// Handle GET command (supports version)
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
    
    // Get file lock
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

// Handle LS command (display version information)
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
    
    // Load version information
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

// Load version information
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

// Save version information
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

// Need to add to rfserver.c or create header file
extern int check_disk_space(const char *path, long required_size);
extern int create_directory_recursive(const char *path);
extern int validate_path(const char *path);
extern void get_version_path(const char *base_path, int version, char *version_path);
extern void get_metadata_path(const char *file_path, char *meta_path);
extern pthread_mutex_t file_mutex;
extern char storage_root[];