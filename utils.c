#include "protocol.h"
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

// Validate path security (prevent path traversal attacks)
int validate_path(const char *path) {
    if (path == NULL || strlen(path) == 0) {
        return 0;
    }
    
    // Check if it contains ".."
    if (strstr(path, "..") != NULL) {
        return 0;
    }
    
    // Check if it starts with / (absolute path)
    if (path[0] == '/') {
        return 0;
    }
    
    return 1;
}

// Get version file path
// For example: folder/foo.txt, version=2 -> folder/.versions/foo.txt.v2
void get_version_path(const char *base_path, int version, char *version_path) {
    char dir[MAX_PATH];
    char filename[MAX_PATH];
    
    // Separate directory and filename
    const char *last_slash = strrchr(base_path, '/');
    if (last_slash != NULL) {
        strncpy(dir, base_path, last_slash - base_path);
        dir[last_slash - base_path] = '\0';
        strcpy(filename, last_slash + 1);
        sprintf(version_path, "%s/.versions/%s.v%d", dir, filename, version);
    } else {
        sprintf(version_path, ".versions/%s.v%d", base_path, version);
    }
}

// Get metadata file path
// For example: folder/foo.txt -> folder/.versions/foo.txt.meta
void get_metadata_path(const char *file_path, char *meta_path) {
    char dir[MAX_PATH];
    char filename[MAX_PATH];
    
    const char *last_slash = strrchr(file_path, '/');
    if (last_slash != NULL) {
        strncpy(dir, file_path, last_slash - file_path);
        dir[last_slash - file_path] = '\0';
        strcpy(filename, last_slash + 1);
        sprintf(meta_path, "%s/.versions/%s.meta", dir, filename);
    } else {
        sprintf(meta_path, ".versions/%s.meta", file_path);
    }
}

// Check disk space
int check_disk_space(const char *path, long required_size) {
    struct statvfs stat;
    
    if (statvfs(path, &stat) != 0) {
        return 0;
    }
    
    unsigned long available = stat.f_bsize * stat.f_bavail;
    return (available > required_size);
}

// Create directory (recursive)
int create_directory_recursive(const char *path) {
    char tmp[MAX_PATH];
    char *p = NULL;
    size_t len;
    
    snprintf(tmp, sizeof(tmp), "%s", path);
    len = strlen(tmp);
    
    if (tmp[len - 1] == '/') {
        tmp[len - 1] = 0;
    }
    
    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    
    return mkdir(tmp, 0755);
}