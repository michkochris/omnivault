/******************************************************************************
 * Filename:    omni_completion.h
 * Author:      <michkochris@gmail.com>
 * Date:        2025-01-04
 * Description: Shell auto-completion function declarations and helper definitions
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNI_COMPLETION_H
#define OMNI_COMPLETION_H

#include "omni_portable.h"
#include "omni_bridge.h"
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#ifdef __cplusplus
extern "C" {
#endif

int is_completion_trigger(char *argv[]);
int prefix_search_and_print(const char *prefix);
int repo_prefix_search_and_print(const char *prefix);
int repo_src_prefix_search_and_print(const char *prefix);
void complete_file_paths(const char *partial);
void complete_target_profiles(const char *partial);
void handle_binary_completion(const char *partial, const char *prev);
void handle_print_autopool(void);
int omni_completion_get_repo_suggestions(const char *search_name,
                                         char suggestions[][PATH_MAX],
                                         int max_suggestions);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_COMPLETION_H */
