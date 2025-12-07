#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/stat.h>
#include "protocol.h"

// Send WRITE command
int cmd_write(int sock, const char *local_path, const char *remote_path) {
    CommandMessage cmd;
    ResponseMessage resp;
    FILE *fp;
    char buffer[BUFFER_SIZE];
    size_t bytes_read;
    struct stat st;
    
    // Open local file
    fp = fopen(local_path, "rb");
    if (fp == NULL) {
        printf("ERROR: Cannot open local file '%s'\n", local_path);
        return -1;
    }
    
    // Get file size
    stat(local_path, &st);
    
    // Prepare command message
    memset(&cmd, 0, sizeof(cmd));
    strcpy(cmd.command, CMD_WRITE);
    strcpy(cmd.arg1, local_path);
    strcpy(cmd.arg2, remote_path);
    cmd.file_size = st.st_size;
    cmd.version = 0;
    
    // Send command
    if (send(sock, &cmd, sizeof(cmd), 0) < 0) {
        printf("ERROR: Failed to send command\n");
        fclose(fp);
        return -1;
    }
    
    printf("Uploading '%s' to '%s' (%ld bytes)...\n", 
           local_path, remote_path, cmd.file_size);
    
    // Send file data
    long total_sent = 0;
    while ((bytes_read = fread(buffer, 1, BUFFER_SIZE, fp)) > 0) {
        if (send(sock, buffer, bytes_read, 0) < 0) {
            printf("ERROR: Failed to send file data\n");
            fclose(fp);
            return -1;
        }
        total_sent += bytes_read;
    }
    fclose(fp);
    
    printf("Sent %ld bytes\n", total_sent);
    
    // Receive response
    if (recv(sock, &resp, sizeof(resp), 0) < 0) {
        printf("ERROR: Failed to receive response\n");
        return -1;
    }
    
    if (resp.status == STATUS_OK) {
        printf("SUCCESS: %s\n", resp.message);
        return 0;
    } else {
        printf("ERROR: %s (status=%d)\n", resp.message, resp.status);
        return -1;
    }
}

// Send GET command
int cmd_get(int sock, const char *remote_path, const char *local_path, int version) {
    CommandMessage cmd;
    ResponseMessage resp;
    FILE *fp;
    char buffer[BUFFER_SIZE];
    
    // Prepare command message
    memset(&cmd, 0, sizeof(cmd));
    strcpy(cmd.command, CMD_GET);
    strcpy(cmd.arg1, remote_path);
    strcpy(cmd.arg2, local_path);
    cmd.version = version;
    
    // Send command
    if (send(sock, &cmd, sizeof(cmd), 0) < 0) {
        printf("ERROR: Failed to send command\n");
        return -1;
    }
    
    // Receive response
    if (recv(sock, &resp, sizeof(resp), 0) < 0) {
        printf("ERROR: Failed to receive response\n");
        return -1;
    }
    
    if (resp.status != STATUS_OK) {
        printf("ERROR: %s (status=%d)\n", resp.message, resp.status);
        return -1;
    }
    
    printf("Downloading '%s' to '%s' (%ld bytes)...\n", 
           remote_path, local_path, resp.data_size);
    
        // Open local file for writing
    fp = fopen(local_path, "wb");
    if (fp == NULL) {
        printf("ERROR: Cannot create local file '%s'\n", local_path);
        return -1;
    }
    
    // Receive file data
    long remaining = resp.data_size;
    long total_received = 0;
    while (remaining > 0) {
        int to_read = (remaining < BUFFER_SIZE) ? remaining : BUFFER_SIZE;
        int bytes = recv(sock, buffer, to_read, 0);
        
        if (bytes <= 0) {
            printf("ERROR: Connection lost while receiving file\n");
            fclose(fp);
            return -1;
        }
        
        fwrite(buffer, 1, bytes, fp);
        remaining -= bytes;
        total_received += bytes;
    }
    
    fclose(fp);
    printf("SUCCESS: Downloaded %ld bytes\n", total_received);
    return 0;
}

// Send RM command
int cmd_rm(int sock, const char *remote_path) {
    CommandMessage cmd;
    ResponseMessage resp;
    
    // Prepare command message
    memset(&cmd, 0, sizeof(cmd));
    strcpy(cmd.command, CMD_RM);
    strcpy(cmd.arg1, remote_path);
    
    // Send command
    if (send(sock, &cmd, sizeof(cmd), 0) < 0) {
        printf("ERROR: Failed to send command\n");
        return -1;
    }
    
    // Receive response
    if (recv(sock, &resp, sizeof(resp), 0) < 0) {
        printf("ERROR: Failed to receive response\n");
        return -1;
    }
    
    if (resp.status == STATUS_OK) {
        printf("SUCCESS: %s\n", resp.message);
        return 0;
    } else {
        printf("ERROR: %s (status=%d)\n", resp.message, resp.status);
        return -1;
    }
}

// Send LS command
int cmd_ls(int sock, const char *remote_path) {
    CommandMessage cmd;
    ResponseMessage resp;
    char buffer[BUFFER_SIZE];
    
    // Prepare command message
    memset(&cmd, 0, sizeof(cmd));
    strcpy(cmd.command, CMD_LS);
    strcpy(cmd.arg1, remote_path);
    
    // Send command
    if (send(sock, &cmd, sizeof(cmd), 0) < 0) {
        printf("ERROR: Failed to send command\n");
        return -1;
    }
    
    // Receive response
    if (recv(sock, &resp, sizeof(resp), 0) < 0) {
        printf("ERROR: Failed to receive response\n");
        return -1;
    }
    
    if (resp.status != STATUS_OK) {
        printf("ERROR: %s (status=%d)\n", resp.message, resp.status);
        return -1;
    }
    
    // Receive version information data
    if (resp.data_size > 0) {
        int bytes = recv(sock, buffer, resp.data_size, 0);
        if (bytes > 0) {
            buffer[bytes] = '\0';
            printf("%s", buffer);
        }
    }
    
    return 0;
}

// Main function
int main(int argc, char *argv[]) {
    int socket_desc;
    struct sockaddr_in server_addr;
    char remote_path[MAX_PATH];
    char local_path[MAX_PATH];
    int version = 0;
    
    // Check command line arguments
    // STOP command only needs 2 args, others need at least 3
    if (argc < 2 || (argc < 3 && strcmp(argv[1], CMD_STOP) != 0)) {
        printf("Usage:\n");
        printf("  %s WRITE <local-file> [remote-file]\n", argv[0]);
        printf("  %s GET <remote-file> [local-file]\n", argv[0]);
        printf("  %s GET <remote-file>:v<N> [local-file]\n", argv[0]);
        printf("  %s RM <remote-file>\n", argv[0]);
        printf("  %s LS <remote-file>\n", argv[0]);
        printf("  %s STOP\n", argv[0]);
        return 1;
    }
    
    // Create socket
    socket_desc = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_desc < 0) {
        printf("ERROR: Failed to create socket\n");
        return 1;
    }
    
    // Configure server address
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT);
    server_addr.sin_addr.s_addr = inet_addr(SERVER_IP);
    
    // Connect to server
    if (connect(socket_desc, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        printf("ERROR: Cannot connect to server at %s:%d\n", SERVER_IP, SERVER_PORT);
        close(socket_desc);
        return 1;
    }
    
    printf("Connected to server at %s:%d\n", SERVER_IP, SERVER_PORT);
    
    int result = -1;
    
    // Process commands
    if (strcmp(argv[1], CMD_WRITE) == 0) {
        if (argc < 3) {
            printf("ERROR: WRITE requires local file path\n");
        } else {
            strcpy(local_path, argv[2]);
            if (argc >= 4) {
                strcpy(remote_path, argv[3]);
            } else {
                strcpy(remote_path, argv[2]); // Use local path as remote path
            }
            result = cmd_write(socket_desc, local_path, remote_path);
        }
    }
    else if (strcmp(argv[1], CMD_GET) == 0) {
        if (argc < 3) {
            printf("ERROR: GET requires remote file path\n");
        } else {
            // Parse version number (if any)
            char *colon = strchr(argv[2], ':');
            if (colon != NULL && strncmp(colon, ":v", 2) == 0) {
                strncpy(remote_path, argv[2], colon - argv[2]);
                remote_path[colon - argv[2]] = '\0';
                version = atoi(colon + 2);
            } else {
                strcpy(remote_path, argv[2]);
                version = 0;
            }
            
            if (argc >= 4) {
                strcpy(local_path, argv[3]);
            } else {
                // Extract filename as local path
                const char *filename = strrchr(remote_path, '/');
                strcpy(local_path, filename ? filename + 1 : remote_path);
            }
            result = cmd_get(socket_desc, remote_path, local_path, version);
        }
    }
    else if (strcmp(argv[1], CMD_RM) == 0) {
        if (argc < 3) {
            printf("ERROR: RM requires remote file path\n");
        } else {
            result = cmd_rm(socket_desc, argv[2]);
        }
    }
    else if (strcmp(argv[1], CMD_LS) == 0) {
        if (argc < 3) {
            printf("ERROR: LS requires remote file path\n");
        } else {
            result = cmd_ls(socket_desc, argv[2]);
        }
    }
    else if (strcmp(argv[1], CMD_STOP) == 0) {
        CommandMessage cmd;
        memset(&cmd, 0, sizeof(cmd));
        strcpy(cmd.command, CMD_STOP);
        send(socket_desc, &cmd, sizeof(cmd), 0);
        printf("Server stop command sent\n");
        result = 0;
    }
    else {
        printf("ERROR: Unknown command '%s'\n", argv[1]);
    }
    
    // Close socket
    close(socket_desc);
    return (result == 0) ? 0 : 1;
}