/******************************************************************************
 * Filename:    pacfiend_cli.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Uniform professional CLI dispatcher for pacfiend matching
 *              arch-utils (deb-pkg / rpm-pkg / arch-pkg), util_dvf, & runepkg.
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef PACFIEND_CLI_H
#define PACFIEND_CLI_H

#ifdef __cplusplus
extern "C" {
#endif

int pacfiend_dispatch_args(int argc, char **argv);
int pacfiend_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PACFIEND_CLI_H */
