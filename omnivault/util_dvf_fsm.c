/******************************************************************************
 * Filename:    util_dvf_fsm.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Strict Finite State Machine (FSM) transaction engine for util_dvf
 *              wired onto Layer 0 Fedora RPM 4-gate zero-disk-touch primitives.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "util_dvf_portable.h"
#include "util_dvf_fsm.h"
#include "util_dvf_config.h"
#include "utility_tri_pkg.h"
#include "utility_network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int util_dvf_fsm_init(DvfTransactionContext *ctx, const char *pkg_name, const char *version) {
    if (!ctx) return -1;
    memset(ctx, 0, sizeof(DvfTransactionContext));
    ctx->state = DVF_STATE_IDLE;
    if (pkg_name) snprintf(ctx->package_name, sizeof(ctx->package_name), "%s", pkg_name);
    if (version) snprintf(ctx->version, sizeof(ctx->version), "%s", version);
    snprintf(ctx->staging_dir, sizeof(ctx->staging_dir), "/tmp/dvf_stage_%u", (unsigned int)rand());
    return 0;
}

const char *util_dvf_state_to_string(DvfState state) {
    switch (state) {
        case DVF_STATE_IDLE: return "STATE_IDLE";
        case DVF_STATE_RESOLVING: return "STATE_RESOLVING";
        case DVF_STATE_VERIFYING: return "STATE_VERIFYING";
        case DVF_STATE_TRANSACTION_PREP: return "STATE_TRANSACTION_PREP";
        case DVF_STATE_EXECUTING: return "STATE_EXECUTING";
        case DVF_STATE_COMMITTED: return "STATE_COMMITTED";
        case DVF_STATE_ROLLED_BACK: return "STATE_ROLLED_BACK";
        case DVF_STATE_CLEANUP: return "STATE_CLEANUP";
        case DVF_STATE_FAILED: return "STATE_FAILED";
        default: return "UNKNOWN_STATE";
    }
}

DvfState util_dvf_fsm_transition(DvfTransactionContext *ctx, DvfState next_state) {
    if (!ctx) return DVF_STATE_FAILED;
    if (g_dvf_verbose_mode) {
        fprintf(stderr, "[DVF-FSM] Transition: %s -> %s [Pkg: %s]\n",
                util_dvf_state_to_string(ctx->state),
                util_dvf_state_to_string(next_state),
                ctx->package_name);
    }
    ctx->state = next_state;
    return ctx->state;
}

DvfState util_dvf_execute_transaction(DvfTransactionContext *ctx) {
    const utility_tri_repo_ops_t *ops;
    struct stat st;
    char pkg_file_path[UTILITY_CFG_PATH_MAX];
    char expected_sha[65];
    utility_error_t rc;

    if (!ctx) return DVF_STATE_FAILED;
    ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_FEDORA);
    if (!ops) {
        return util_dvf_fsm_transition(ctx, DVF_STATE_FAILED);
    }

    pkg_file_path[0] = '\0';
    expected_sha[0] = '\0';

    util_dvf_fsm_transition(ctx, DVF_STATE_RESOLVING);
    if (strcmp(ctx->version, "remove") == 0) {
        if (g_dvf_verbose_mode) {
            fprintf(stderr, "[DVF-RESOLVE] Locating installed package '%s' in %s...\n",
                    ctx->package_name, g_dvf_repo_paths.installed_pkg_bin);
        }
        if (g_dvf_dry_run) {
            fprintf(stderr, "[DVF-DRYRUN] Would LIFO-uninstall '%s' from %s.\n",
                    ctx->package_name, g_dvf_layer0_cfg.target_root);
            util_dvf_fsm_transition(ctx, DVF_STATE_COMMITTED);
            return util_dvf_fsm_transition(ctx, DVF_STATE_CLEANUP);
        }
        util_dvf_fsm_transition(ctx, DVF_STATE_EXECUTING);
        rc = ops->remove_primitive(&g_dvf_layer0_cfg, ctx->package_name);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "[DVF-ERROR] Remove failed for '%s' (code %d)\n",
                    ctx->package_name, (int)rc);
            return util_dvf_fsm_transition(ctx, DVF_STATE_FAILED);
        }
        util_dvf_fsm_transition(ctx, DVF_STATE_COMMITTED);
        ctx->committed = 1;
        util_dvf_fsm_transition(ctx, DVF_STATE_CLEANUP);
        return util_dvf_fsm_transition(ctx, DVF_STATE_IDLE);
    }

    if (stat(ctx->package_name, &st) == 0 && S_ISREG(st.st_mode)) {
        snprintf(pkg_file_path, sizeof(pkg_file_path), "%s", ctx->package_name);
    } else {
        const char *names[1];
        utility_dl_job_t jobs[1];
        char url_bufs[1][UTILITY_CFG_URL_MAX];
        char dest_bufs[1][UTILITY_CFG_PATH_MAX];
        char sha_bufs[1][65];
        size_t job_count = 0;

        names[0] = ctx->package_name;
        rc = ops->build_download_jobs(&g_dvf_layer0_cfg, names, 1, jobs, url_bufs, dest_bufs, sha_bufs, &job_count);
        if (rc != UTILITY_SUCCESS || job_count == 0) {
            fprintf(stderr, "[DVF-ERROR] Package '%s' not found in %s (code %d)\n",
                    ctx->package_name, g_dvf_repo_paths.pkginfo_bin, (int)rc);
            return util_dvf_fsm_transition(ctx, DVF_STATE_FAILED);
        }
        if (g_dvf_dry_run) {
            fprintf(stderr, "[DVF-DRYRUN] Would fetch %s and install into %s.\n",
                    url_bufs[0], g_dvf_layer0_cfg.target_root);
            util_dvf_fsm_transition(ctx, DVF_STATE_COMMITTED);
            return util_dvf_fsm_transition(ctx, DVF_STATE_CLEANUP);
        }
        rc = utility_repo_download_multiple(&g_dvf_layer0_cfg, jobs, job_count, NULL, NULL);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "[DVF-ERROR] Download failed for '%s' (code %d)\n",
                    ctx->package_name, (int)rc);
            return util_dvf_fsm_transition(ctx, DVF_STATE_FAILED);
        }
        snprintf(pkg_file_path, sizeof(pkg_file_path), "%s", dest_bufs[0]);
        memcpy(expected_sha, sha_bufs[0], 65);
    }

    util_dvf_fsm_transition(ctx, DVF_STATE_VERIFYING);
    if (g_dvf_verbose_mode) {
        fprintf(stderr, "[DVF-VERIFY] Running Layer 0 4-gate ArchGate & SHA-256 audit on %s...\n", pkg_file_path);
    }

    util_dvf_fsm_transition(ctx, DVF_STATE_TRANSACTION_PREP);
    if (g_dvf_dry_run) {
        fprintf(stderr, "[DVF-DRYRUN] Dry run enabled. Skipping extraction into %s.\n",
                g_dvf_layer0_cfg.target_root);
        util_dvf_fsm_transition(ctx, DVF_STATE_COMMITTED);
        return util_dvf_fsm_transition(ctx, DVF_STATE_CLEANUP);
    }

    util_dvf_fsm_transition(ctx, DVF_STATE_EXECUTING);
    rc = ops->install_primitive(
        &g_dvf_layer0_cfg,
        pkg_file_path,
        expected_sha[0] ? expected_sha : NULL,
        g_dvf_layer0_cfg.arch
    );
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "[DVF-ERROR] Install failed for '%s' (code %d)\n",
                ctx->package_name, (int)rc);
        return util_dvf_fsm_transition(ctx, DVF_STATE_FAILED);
    }

    util_dvf_fsm_transition(ctx, DVF_STATE_COMMITTED);
    ctx->committed = 1;
    if (g_dvf_verbose_mode) {
        fprintf(stderr, "[DVF-COMMIT] Transaction successfully committed for %s into %s.\n",
                ctx->package_name, g_dvf_layer0_cfg.target_root);
    }

    util_dvf_fsm_transition(ctx, DVF_STATE_CLEANUP);
    return util_dvf_fsm_transition(ctx, DVF_STATE_IDLE);
}
