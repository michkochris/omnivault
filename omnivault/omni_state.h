/******************************************************************************
- Filename:    omni_state.h
- Author:      <michkochris@gmail.com>
- Date:        2026-03-04
- Description: Finite State Machine (FSM) transaction state definitions, transaction context types, and rollback declarations
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_STATE_H
#define OMNI_STATE_H

#include "omni_portable.h"
#include "omni_config.h"
#include "omni_defensive.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* --- FSM Transactional States --- */
typedef enum {
    OMNI_STATE_IDLE = 0,
    OMNI_STATE_PREPARING,   /* Resolving dependencies, acquiring locks, setting up paths */
    OMNI_STATE_FETCHING,    /* Downloading packages or unpacking source runes */
    OMNI_STATE_VALIDATING,  /* SHA256/MD5 hashing, GPG signature verification */
    OMNI_STATE_STAGING,     /* Extracting payload to temporary staging sysroot */
    OMNI_STATE_COMMITTING,  /* Atomic file renaming/swapping and DB update */
    OMNI_STATE_ROLLBACK,    /* Error handler: restoring previous state / purging staging */
    OMNI_STATE_CLEANUP,     /* Purging temporary build/download directories */
    OMNI_STATE_FAILED       /* Terminal abort state */
} RunepkgState;

/* --- Journal Action Types for Rollback --- */
typedef enum {
    OMNI_ACTION_CREATE = 0,   /* File created: rollback deletes it */
    OMNI_ACTION_OVERWRITE,    /* File overwritten: rollback restores backup */
    OMNI_ACTION_DELETE        /* File deleted: rollback restores backup */
} RunepkgJournalAction;

/* --- Journal Entry Node --- */
typedef struct RunepkgJournalEntry {
    RunepkgJournalAction action;
    char target_path[PATH_MAX];
    char backup_path[PATH_MAX];
    struct RunepkgJournalEntry *next;
} RunepkgJournalEntry;

/* --- Transaction Context --- */
typedef struct TransactionContext {
    RunepkgState state;
    char package_name[256];
    char version[128];
    char staging_dir[PATH_MAX];
    char install_dir[PATH_MAX];
    char log_dir[PATH_MAX];
    char timestamp[32];
    RunepkgJournalEntry *journal_head;
    int journal_count;
    int lock_fd;
    int sig_pipe[2];
    volatile sig_atomic_t abort_requested;
    bool committed;
    bool cleanup_enabled;
} TransactionContext;

/* --- FSM Lifecycle Core --- */

/**
 * @brief Initializes a transaction context with package details and paths
 * @param ctx Pointer to TransactionContext struct
 * @param pkg_name Package name
 * @param version Package version string
 * @return 0 on success, non-zero on error
 */
int omni_fsm_init(TransactionContext *ctx, const char *pkg_name, const char *version);

/**
 * @brief Returns the string representation of an FSM state
 * @param state RunepkgState enum value
 * @return String description of state
 */
const char *omni_state_to_string(RunepkgState state);

/**
 * @brief Transition FSM state and record transition in transaction log
 * @param ctx Pointer to TransactionContext
 * @param next_state New state to transition to
 * @return New state
 */
RunepkgState omni_fsm_transition(TransactionContext *ctx, RunepkgState next_state);

/**
 * @brief Main FSM state dispatch loop executing full transaction pipeline
 * @param ctx Pointer to TransactionContext
 * @return Final RunepkgState (OMNI_STATE_IDLE on success, OMNI_STATE_FAILED on error)
 */
RunepkgState omni_execute_transaction(TransactionContext *ctx);

/* --- FSM Step Handlers --- */
int step_prepare(TransactionContext *ctx);
int step_validate(TransactionContext *ctx);
int step_stage(TransactionContext *ctx);
int step_commit(TransactionContext *ctx);
int step_rollback(TransactionContext *ctx);
int step_cleanup(TransactionContext *ctx);

/* --- Journal Helpers --- */
int omni_journal_record_create(TransactionContext *ctx, const char *target_path);
int omni_journal_record_overwrite(TransactionContext *ctx, const char *target_path, const char *backup_path);
int omni_journal_record_delete(TransactionContext *ctx, const char *target_path, const char *backup_path);
void omni_journal_free(TransactionContext *ctx);

/* --- Signal Trap & Self-Pipe Management --- */
void omni_fsm_install_signal_handlers(TransactionContext *ctx);
void omni_fsm_restore_signal_handlers(void);
void omni_fsm_check_signals(TransactionContext *ctx);

/* --- Process Locking --- */
int omni_fsm_acquire_lock(TransactionContext *ctx);
void omni_fsm_release_lock(TransactionContext *ctx);

/* --- Thread Local Context Accessors --- */
void omni_set_current_tx(TransactionContext *ctx);
TransactionContext *omni_get_current_tx(void);

/* --- Startup Crash Recovery & Audit --- */
int omni_fsm_recover_orphaned_transactions(void);
int omni_fsm_list_transactions(void);
int omni_fsm_inspect_transaction(const char *target);

#endif /* OMNI_STATE_H */
