// SPDX-License-Identifier: BSD-2-Clause
// Run each policy in a fresh child so the test runner can remove its own fixtures.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "avifdec_landlock.h"
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(condition)                                                                   \
    do {                                                                                   \
        if (!(condition)) {                                                                \
            fprintf(stderr, "FAIL line %d: %s (errno=%d)\n", __LINE__, #condition, errno); \
            return 1;                                                                      \
        }                                                                                  \
    } while (0)

#if defined(AVIFDEC_HAVE_LANDLOCK)
static int tryBind(void)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -2;
    }
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int result = bind(fd, (const struct sockaddr *)&addr, sizeof(addr));
    const int saved = errno;
    close(fd);
    errno = saved;
    return result;
}

static void * checkWorker(void * context)
{
    const int fd = open("probe.txt", O_RDONLY);
    if (fd >= 0) {
        close(fd);
        return context;
    }
    return errno == EACCES ? NULL : context;
}
#endif

static int checkPolicy(const char * output)
{
#if !defined(AVIFDEC_HAVE_LANDLOCK)
    CHECK(avifdecEnterLandlock(output) != 0);
    return 77;
#else
    const long abi = syscall(SYS_landlock_create_ruleset, NULL, 0UL, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 4) {
        CHECK(avifdecEnterLandlock(output) != 0);
        return 77;
    }
    const int input = open("probe.txt", O_RDONLY);
    CHECK(input >= 0);
    const int writable = open("probe.txt", O_WRONLY);
    CHECK(writable >= 0);
    CHECK(close(writable) == 0);
    CHECK(tryBind() == 0);
    CHECK(avifdecEnterLandlock(output) == 0);
    if (output) {
        FILE * stream = fopen(output, "wb");
        CHECK(stream != NULL);
        CHECK(fputs("output", stream) >= 0);
        CHECK(fclose(stream) == 0);
        CHECK(open(output, O_RDONLY) == -1 && errno == EACCES);
    }
    char c = 0;
    CHECK(read(input, &c, 1) == 1 && c == 'A');
    CHECK(close(input) == 0);
    CHECK(open("probe.txt", O_RDONLY) == -1 && errno == EACCES);
    CHECK(open("probe.txt", O_WRONLY) == -1 && errno == EACCES);
    CHECK(open("fresh.txt", O_CREAT | O_EXCL | O_WRONLY, 0600) == -1 && errno == EACCES);
    CHECK(tryBind() == -1 && errno == EACCES);
    pthread_t worker;
    int failure = 1;
    void * status = NULL;
    CHECK(pthread_create(&worker, NULL, checkWorker, &failure) == 0);
    CHECK(pthread_join(worker, &status) == 0);
    CHECK(status == NULL);
    return 0;
#endif
}

static int runChild(const char * output)
{
    const pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        _exit(checkPolicy(output));
    }
    int status;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status));
    return WEXITSTATUS(status);
}

int main(void)
{
    char directory[] = "avifdec-landlock-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);
    const int cwd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    CHECK(cwd >= 0);
    CHECK(chdir(directory) == 0);
    FILE * input = fopen("probe.txt", "wx");
    CHECK(input != NULL);
    CHECK(fputs("AVIF", input) >= 0);
    CHECK(fclose(input) == 0);
    int status = runChild(NULL);
    if (status == 0) {
        status = runChild("out.dat");
        if (status == 0) {
            FILE * result = fopen("out.dat", "rb");
            CHECK(result != NULL);
            CHECK(fgetc(result) == 'o');
            CHECK(fclose(result) == 0);
        }
    }
    CHECK(unlink("probe.txt") == 0);
    CHECK(unlink("out.dat") == 0 || errno == ENOENT);
    CHECK(unlink("fresh.txt") == 0 || errno == ENOENT);
    CHECK(fchdir(cwd) == 0);
    CHECK(close(cwd) == 0);
    CHECK(rmdir(directory) == 0);
    if (status == 0) {
        puts("PASS: info and single-file policies, I/O restrictions, TCP bind, new threads");
    }
    return status;
}
