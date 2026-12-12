/******************************************************************************
- Filename:    omni_hash.h
- Author:      <michkochris@gmail.com>
- Date:        2025-01-02
- Description: Package hash table data structure definitions and search function declarations
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_HASH_H
#define OMNI_HASH_H

#include "omni_portable.h"
#include <stddef.h>

/* --- Hash Table Configuration --- */
#define INITIAL_HASH_TABLE_SIZE 2
#define GROW_LOAD_FACTOR_THRESHOLD 0.75
#define SHRINK_LOAD_FACTOR_THRESHOLD 0.25
#define MIN_HASH_TABLE_SIZE 2
#define MAX_SUGGESTIONS 10

/* --- Unified PkgInfo Structure --- */
/* This is the unified struct that will be used across the application.
 * It's the single source of truth for all package data. */
typedef struct PkgInfo {
    char *package_name;
    char *version;
    char *architecture;
    char *maintainer;
    char *description;
    char *depends;
    char *pre_depends; /* Support for critical pre-dependencies */
    char *provides; /* Added support for Virtual Packages */
    char *build_depends; /* NEW: Support for Build-Depends */
    char *build_depends_indep;
    char *build_depends_arch;
    char *conflicts;
    char *breaks;
    char *recommends;
    char *suggests;
    char *installed_size;
    char *section;
    char *priority;
    char *homepage;
    char *filename;
    char *multi_arch;  /* Support for Multi-Arch: same/foreign/allowed */
    char *source_name; /* Support for Source: pkg (version) */
    char *preinst;
    char *postinst;
    char *prerm;
    char *postrm;
    bool md5_verified;
    char **file_list;
    int file_count;
    char *control_dir_path; /* Re-added: Path to the extracted 'control' directory. */
    char *data_dir_path;    /* Re-added: Path to the extracted 'data' directory. */
    char *extraction_workspace_path; /* NEW: The top-level extraction directory. */
} PkgInfo;

/* --- Hash Table Node Structure --- */
typedef struct omni_hash_node {
    PkgInfo data; /* Use the new PkgInfo struct */
    struct omni_hash_node *next;
} omni_hash_node_t;

/* --- Provides Mapping Node --- */
typedef struct omni_provides_node {
    char *virtual_name;
    struct omni_hash_node *provider;
    struct omni_provides_node *next;
} omni_provides_node_t;

/* --- Hash Table Structure --- */
typedef struct omni_hash_table {
    omni_hash_node_t **buckets;
    size_t size;
    size_t count;
    omni_provides_node_t **provides_buckets;
    size_t provides_size;
} omni_hash_table_t;

/* --- Global Variables --- */
extern bool g_verbose_mode;
extern omni_hash_table_t *omni_main_hash_table;

/* --- Function Prototypes --- */

/**
 * @brief Creates and initializes a new hash table.
 * @param initial_size The desired initial size of the hash table.
 * @return A pointer to the new hash table, or NULL on failure.
 */
omni_hash_table_t* omni_hash_create_table(size_t initial_size);

/**
 * @brief Searches the hash table for a package.
 * @param table A pointer to the hash table.
 * @param name The name of the package to search for.
 * @return A pointer to the package info, or NULL if not found.
 */
PkgInfo* omni_hash_search(omni_hash_table_t *table, const char *name);

/**
 * @brief Adds a package to the hash table with deep copy.
 * @param table A pointer to the hash table.
 * @param pkg_info The package info to add.
 * @return 0 on success, -1 on failure.
 */
int omni_hash_add_package(omni_hash_table_t *table, const PkgInfo *pkg_info);

/**
 * @brief Removes a package from the hash table.
 * @param table A pointer to the hash table.
 * @param name The name of the package to remove.
 */
void omni_hash_remove_package(omni_hash_table_t *table, const char *name);

/**
 * @brief Destroys the hash table and frees all memory.
 * @param table A pointer to the hash table to destroy.
 */
void omni_hash_destroy_table(omni_hash_table_t *table);

/**
 * @brief Clears all entries from the hash table without destroying the table itself.
 * @param table A pointer to the hash table to clear.
 */
void omni_hash_clear_table(omni_hash_table_t *table);

/**
 * @brief Prints package information from the hash table.
 * @param pkg_info A pointer to the package info to print.
 */
void omni_hash_print_package_info(const PkgInfo *pkg_info);

/**
 * @brief Lists all packages in the hash table.
 * @param table A pointer to the hash table.
 */
void omni_hash_list_packages(omni_hash_table_t *table);

/**
 * @brief Checks if a package is provided as a virtual package in the hash table.
 * @param table A pointer to the hash table.
 * @param pkg_name The name of the package to check.
 * @return 1 if provided, 0 otherwise.
 */
int is_package_provided_by_table(omni_hash_table_t *table, const char *pkg_name);

/**
 * @brief Frees all allocated memory in a hash package info structure.
 * @param pkg_info Pointer to the package info structure to free.
 */
void omni_hash_free_package_info(PkgInfo *pkg_info);

#endif /* OMNI_HASH_H */
