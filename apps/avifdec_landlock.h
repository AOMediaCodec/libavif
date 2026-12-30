// SPDX-License-Identifier: BSD-2-Clause
#ifndef AVIFDEC_LANDLOCK_H
#define AVIFDEC_LANDLOCK_H

#include <stdio.h>

// The option remains recognizable on every platform. Never report success
// without the minimum file and TCP policy, even with old build headers.
#if defined(__linux__) && defined(__has_include) && !defined(AVIFDEC_DISABLE_LANDLOCK)
#if __has_include(<linux/landlock.h>) && __has_include(<sys/prctl.h>) && __has_include(<sys/syscall.h>)
#include <fcntl.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#if defined(SYS_landlock_create_ruleset) && defined(SYS_landlock_restrict_self) && defined(SYS_landlock_add_rule) && \
    defined(LANDLOCK_ACCESS_NET_CONNECT_TCP)
#define AVIFDEC_HAVE_LANDLOCK 1
#endif
#endif
#endif

#if defined(AVIFDEC_HAVE_LANDLOCK)
// Reserve a new file without replacing anything. Authorize the file object,
// never its parent directory. Existing writers reopen it with fopen("wb").
static int avifdecAllowOutput(int ruleset, const char * filename)
{
    const int output = open(filename, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (output < 0) {
        perror("avifdec: Landlock requires a new output file");
        return -1;
    }
    const struct landlock_path_beneath_attr rule = { .allowed_access = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_TRUNCATE,
                                                     .parent_fd = output };
    const long status = syscall(SYS_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule, 0U);
    if (status != 0) {
        perror("avifdec: Landlock output rule");
    }
    if (close(output) != 0) {
        perror("avifdec: closing reserved output");
        return -1;
    }
    return status == 0 ? 0 : -1;
}
#endif

// Called once by the CLI after opening the input, before parsing or starting
// decoder workers. The restriction persists until process exit.
static int avifdecEnterLandlock(const char * outputFilename)
{
#if defined(AVIFDEC_HAVE_LANDLOCK)
    const long abi = syscall(SYS_landlock_create_ruleset, NULL, 0UL, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 0) {
        perror("avifdec: Landlock ABI query");
        return -1;
    }
    if (abi < 4) {
        fprintf(stderr, "avifdec: Landlock ABI 4 or newer required (found %ld)\n", abi);
        return -1;
    }

    // The already open input and standard streams remain usable.
    struct landlock_ruleset_attr policy = { 0 };
    policy.handled_access_fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE |
                               LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                               LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                               LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                               LANDLOCK_ACCESS_FS_MAKE_SYM | LANDLOCK_ACCESS_FS_REFER | LANDLOCK_ACCESS_FS_TRUNCATE;
    policy.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
#if defined(LANDLOCK_ACCESS_FS_IOCTL_DEV)
    if (abi >= 5) {
        policy.handled_access_fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
    }
#endif
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET)
    if (abi >= 6) {
        policy.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
    }
#endif
#if defined(LANDLOCK_ACCESS_FS_RESOLVE_UNIX)
    if (abi >= 9) {
        policy.handled_access_fs |= LANDLOCK_ACCESS_FS_RESOLVE_UNIX;
    }
#endif
#if defined(LANDLOCK_ACCESS_NET_BIND_UDP) && defined(LANDLOCK_ACCESS_NET_CONNECT_SEND_UDP)
    if (abi >= 10) {
        policy.handled_access_net |= LANDLOCK_ACCESS_NET_BIND_UDP | LANDLOCK_ACCESS_NET_CONNECT_SEND_UDP;
    }
#endif

    const long fd = syscall(SYS_landlock_create_ruleset, &policy, sizeof(policy), 0U);
    if (fd < 0) {
        perror("avifdec: Landlock ruleset creation");
        return -1;
    }
    int result = -1;
    if (prctl(PR_SET_NO_NEW_PRIVS, 1UL, 0UL, 0UL, 0UL) != 0) {
        perror("avifdec: Landlock no_new_privs");
    } else if (outputFilename && (avifdecAllowOutput((int)fd, outputFilename) != 0)) {
        // The helper reported the error. Never continue with a partial policy.
        result = -1;
    } else if (syscall(SYS_landlock_restrict_self, (int)fd, 0U) != 0) {
        perror("avifdec: Landlock enforcement");
    } else {
        result = 0;
    }
    if (close((int)fd) != 0) {
        perror("avifdec: Landlock ruleset close");
        return -1;
    }
    return result;
#else
    (void)outputFilename;
    fprintf(stderr, "avifdec: Landlock unavailable in this build (requires Linux and ABI 4 headers)\n");
    return -1;
#endif
}

#endif // AVIFDEC_LANDLOCK_H
