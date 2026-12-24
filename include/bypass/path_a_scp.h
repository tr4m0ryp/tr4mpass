/*
 * path_a_scp.h -- SCP file transfer declarations for Path A.
 *
 * Internal to the bypass module. Extracted from path_a_ssh_helpers.c.
 */

#ifndef TR4MPASS_PATH_A_SCP_H
#define TR4MPASS_PATH_A_SCP_H

#include "bypass/path_a_ssh_internal.h"
#include <sys/types.h>

/*
 * ssh_scp_upload -- Push a local file to remote_path via SCP.
 * The destination inode is created with the given unix mode.
 * Returns 0 on success, -1 on any error.
 */
int ssh_scp_upload(ssh_sess_t *sess, const char *local_path,
                   const char *remote_path, mode_t mode);

#endif /* TR4MPASS_PATH_A_SCP_H */
