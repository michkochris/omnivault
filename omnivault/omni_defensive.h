/******************************************************************************
- Filename:    omni_defensive.h
- Author:      <michkochris@gmail.com>
- Date:        2025-01-04
- Description: Security-hardened memory management utilities and defensive programming declarations
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_DEFENSIVE_H
#define OMNI_DEFENSIVE_H

#include "omni_portable.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Security Limits --- */
#define OMNI_MAX_STRING_LEN      (1024 * 1024)  /* 1MB max string */
#define OMNI_MAX_PATH_LEN        4096           /* 4KB max path */
#define OMNI_MAX_FILE_COUNT      100000         /* 100K max files */
#define OMNI_MAX_ALLOC_SIZE      (256 * 1024 * 1024) /* 256MB max allocation */

/* --- Defensive Return Codes --- */
typedef enum {
    OMNI_SUCCESS = 0,
    OMNI_ERROR_NULL_POINTER = -1,
    OMNI_ERROR_INVALID_SIZE = -2,
    OMNI_ERROR_MEMORY_ALLOCATION = -3,
    OMNI_ERROR_BUFFER_OVERFLOW = -4,
    OMNI_ERROR_INVALID_INPUT = -5,
    OMNI_ERROR_SIZE_LIMIT = -6
} omni_error_t;

/* --- Secure Memory Management --- */

/**
 * @brief Secure malloc with size validation and zero initialization
 * @param size Size to allocate (must be > 0 and < OMNI_MAX_ALLOC_SIZE)
 * @return Allocated memory or NULL on failure
 */
void* omni_secure_malloc(size_t size);

/**
 * @brief Secure calloc with overflow detection
 * @param count Number of elements
 * @param size Size of each element
 * @return Allocated and zeroed memory or NULL on failure
 */
void* omni_secure_calloc(size_t count, size_t size);

/**
 * @brief Secure realloc with size validation
 * @param ptr Existing pointer (can be NULL)
 * @param new_size New size (must be < OMNI_MAX_ALLOC_SIZE)
 * @return Reallocated memory or NULL on failure
 */
void* omni_secure_realloc(void* ptr, size_t new_size);

/**
 * @brief Secure string duplication with length validation
 * @param str Source string (must not be NULL)
 * @return Duplicated string or NULL on failure
 */
char* omni_secure_strdup(const char* str);

/**
 * @brief Secure string duplication with maximum length
 * @param str Source string (must not be NULL)
 * @param max_len Maximum length to copy
 * @return Duplicated string or NULL on failure
 */
char* omni_secure_strndup(const char* str, size_t max_len);

/**
 * @brief Secure free with automatic NULL setting and optional wiping
 * @param ptr Pointer to the pointer to free
 * @param size Size of the memory to wipe (0 = don't wipe)
 */
void omni_secure_free(void** ptr, size_t size);

/* --- Secure String Operations --- */

/**
 * @brief Secure string copy with bounds checking
 * @param dest Destination buffer
 * @param dest_size Size of destination buffer
 * @param src Source string
 * @return OMNI_SUCCESS or error code
 */
omni_error_t omni_secure_strcpy(char* dest, size_t dest_size, const char* src);

/**
 * @brief Secure string concatenation with bounds checking
 * @param dest Destination buffer
 * @param dest_size Size of destination buffer
 * @param src Source string to append
 * @return OMNI_SUCCESS or error code
 */
omni_error_t omni_secure_strcat(char* dest, size_t dest_size, const char* src);

/**
 * @brief Secure path concatenation with validation
 * @param dir Directory path (must not be NULL)
 * @param file File name (must not be NULL)
 * @return Allocated path string or NULL on failure
 */
char* omni_secure_path_concat(const char* dir, const char* file);

/**
 * @brief Secure formatted string creation
 * @param max_len Maximum length for result
 * @param format Format string
 * @param ... Format arguments
 * @return Allocated formatted string or NULL on failure
 */
char* omni_secure_sprintf(size_t max_len, const char* format, ...);

/**
 * @brief Secure snprintf wrapper with bounds checking
 * @param dest Destination buffer
 * @param dest_size Size of destination buffer
 * @param format Format string
 * @param ... Format arguments
 * @return Number of characters written (excluding null) or -1 on error
 */
int omni_secure_snprintf(char* dest, size_t dest_size, const char* format, ...);

/* --- Input Validation --- */

/**
 * @brief Validate pointer is not NULL
 * @param ptr Pointer to check
 * @param name Name for error messages
 * @return OMNI_SUCCESS or OMNI_ERROR_NULL_POINTER
 */
omni_error_t omni_validate_pointer(const void* ptr, const char* name);

/**
 * @brief Validate string is not NULL and has reasonable length
 * @param str String to validate
 * @param max_len Maximum allowed length
 * @param name Name for error messages
 * @return OMNI_SUCCESS or error code
 */
omni_error_t omni_validate_string(const char* str, size_t max_len, const char* name);

/**
 * @brief Validate size is within reasonable limits
 * @param size Size to validate
 * @param max_size Maximum allowed size
 * @param name Name for error messages
 * @return OMNI_SUCCESS or error code
 */
omni_error_t omni_validate_size(size_t size, size_t max_size, const char* name);

/**
 * @brief Validate file count is reasonable
 * @param count File count to validate
 * @return OMNI_SUCCESS or OMNI_ERROR_SIZE_LIMIT
 */
omni_error_t omni_validate_file_count(int count);

/* --- Secure File Operations --- */

/**
 * @brief Secure file reading with size limits
 * @param filepath Path to file (must be validated)
 * @param max_size Maximum file size to read
 * @param out_size Pointer to store actual size read
 * @return Allocated buffer with file contents or NULL on failure
 */
char* omni_secure_read_file(const char* filepath, size_t max_size, size_t* out_size);

/**
 * @brief Validate path for security (no .. traversal, etc.)
 * @param path Path to validate
 * @return OMNI_SUCCESS or error code
 */
omni_error_t omni_validate_path(const char* path);

/* --- Memory Debugging (if enabled) --- */
#ifdef OMNI_DEBUG_MEMORY
void omni_memory_stats(void);
size_t omni_memory_usage(void);
#endif

/* --- Defensive Validation Functions --- */

/**
 * @brief Validates package installation against binary conflicts/breaks index.
 * @param pkg_name Package name to validate.
 * @param pkg_version Package version to validate.
 * @param error_buf Buffer to receive conflict description if invalid.
 * @param err_size Size of error_buf.
 * @return OMNI_SUCCESS (0) if valid, OMNI_ERROR_INVALID_INPUT (-5) if conflict found.
 */
omni_error_t omni_defensive_validate_conflicts(const char *pkg_name, const char *pkg_version, char *error_buf, size_t err_size);

/**
 * @brief Checks if a package name is a critical host infrastructure package.
 * @param pkg_name Package name to check.
 * @return 1 if critical host package, 0 if normal application package.
 */
int omni_defensive_is_critical_host_pkg(const char *pkg_name);

/**
 * @brief Validates package installation against critical host protection rules.
 * @param pkg_name Package name to validate.
 * @param install_root Target installation root.
 * @return OMNI_SUCCESS (0) if allowed, OMNI_ERROR_INVALID_INPUT (-5) if blocked.
 */
omni_error_t omni_defensive_check_critical_host_package(const char *pkg_name, const char *install_root);

/* --- Error Messages --- */
const char* omni_error_string(omni_error_t error);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_DEFENSIVE_H */
