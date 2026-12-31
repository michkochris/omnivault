/******************************************************************************
- Filename:    omnivault_security.cc
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Layer 1/2 C++20 Policy & Enforcement (wraps Layer 0 utility_security)
- LICENSE:     GPLv3
 ******************************************************************************/

#include "omnivault_security.h"
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

#if defined(__linux__)
#include <sys/prctl.h>
#endif

extern "C" {

utility_error_t omni_sec_eval_broker_policy(
    const utility_sec_peercred_t *cred,
    const char *conf_path,
    const char *verb
) noexcept {
    if (!cred || !verb || verb[0] == '\0') {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cred->uid == 0U) {
        return UTILITY_SUCCESS;
    }
    if (!conf_path || conf_path[0] == '\0') {
        return UTILITY_ERR_SEC_PEERCRED;
    }

#if defined(__cpp_exceptions)
    try {
#endif
        std::ifstream ifs(conf_path);
        if (!ifs.is_open()) {
            return UTILITY_ERR_SEC_PEERCRED;
        }
        std::string line;
        const std::string want_uid = "uid=" + std::to_string(cred->uid);
        const std::string want_verb = std::string("verb=") + verb;
        while (std::getline(ifs, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream iss(line);
            std::string action, tok_uid, tok_verb;
            if (!(iss >> action >> tok_uid >> tok_verb)) {
                continue;
            }
            if (action == "allow" &&
                (tok_uid == want_uid || tok_uid == "uid=*") &&
                (tok_verb == want_verb || tok_verb == "verb=*")) {
                return UTILITY_SUCCESS;
            }
        }
        return UTILITY_ERR_SEC_PEERCRED;
#if defined(__cpp_exceptions)
    } catch (...) {
        return UTILITY_ERR_SEC_PEERCRED;
    }
#endif
}

utility_error_t omni_sec_check_host_isolation(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro,
    const char *target_root
) noexcept {
    if (!cfg || !target_root) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (std::strcmp(target_root, "/") == 0) {
        if (!utility_tri_cfg_host_sync_enabled(cfg, distro)) {
            return UTILITY_ERR_LIVE_ROOT_BLOCKED;
        }
    }
    return UTILITY_SUCCESS;
}

utility_error_t omni_sec_drop_capabilities(void) noexcept {
#if defined(__linux__) && defined(PR_SET_NO_NEW_PRIVS)
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) != 0) {
        return UTILITY_ERROR;
    }
#endif
    return UTILITY_SUCCESS;
}

utility_error_t omni_sec_audit_log(
    FILE *out,
    const utility_sec_peercred_t *cred,
    const char *verb,
    const char *result
) noexcept {
    if (!out || !cred || !verb || !result) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    const long ts = static_cast<long>(std::time(nullptr));
    std::fprintf(out, "[AUDIT] ts=%ld uid=%lu pid=%ld verb=%s result=%s\n",
                 ts,
                 static_cast<unsigned long>(cred->uid),
                 static_cast<long>(cred->pid),
                 verb,
                 result);
    std::fflush(out);
    return UTILITY_SUCCESS;
}

} /* extern "C" */
