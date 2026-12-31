/******************************************************************************
- Filename:    omnivault_security.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Layer 1/2 C++20 Security Policy, SO_PEERCRED Rule Evaluation,
               *_host Isolation Enforcement, Capability Drop & Plain-Text Audit
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNI_SECURITY_H
#define OMNI_SECURITY_H

#include "utility_security.h"
#include "utility_config.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

utility_error_t omni_sec_eval_broker_policy(
    const utility_sec_peercred_t *cred,
    const char *conf_path,
    const char *verb
)
#ifdef __cplusplus
    noexcept
#endif
;

utility_error_t omni_sec_check_host_isolation(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro,
    const char *target_root
)
#ifdef __cplusplus
    noexcept
#endif
;

utility_error_t omni_sec_drop_capabilities(void)
#ifdef __cplusplus
    noexcept
#endif
;

utility_error_t omni_sec_audit_log(
    FILE *out,
    const utility_sec_peercred_t *cred,
    const char *verb,
    const char *result
)
#ifdef __cplusplus
    noexcept
#endif
;

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SECURITY_H */
