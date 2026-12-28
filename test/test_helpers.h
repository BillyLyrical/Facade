#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#ifndef TEST_HELPERS_H
#define TEST_HELPERS_H

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <errno.h>

static char test_fixture_dir[512];
static char test_home_dir[512];

static const char *fpath(const char *name) {
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/%s", test_fixture_dir, name);
	return buf;
}

static const char *fpath_squiz(void) {
	static char buf[512];
	char exe[512];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (len > 0) {
		exe[len] = '\0';
		char *sl = strrchr(exe, '/');
		if (sl) {
			*sl = '\0';
			snprintf(buf, sizeof(buf), "%s/../../facade/src/squiz/squiz", exe);
			return buf;
		}
	}
	return "../../facade/src/squiz/squiz";
}

static void init_fixture_dir(void) {
	char exe[512];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (len > 0) {
		exe[len] = '\0';
		char *sl = strrchr(exe, '/');
		if (sl) {
			*sl = '\0';
			snprintf(test_fixture_dir, sizeof(test_fixture_dir), "%s/fixtures", exe);
		}
	} else {
		snprintf(test_fixture_dir, sizeof(test_fixture_dir), "fixtures");
	}
	snprintf(test_home_dir, sizeof(test_home_dir), "../.face");
}

/* Run argv and capture combined stdout+stderr. No shell — argv is data.
 * Tricky: popen("cmd 'path'") in tests is still command injection. */
static int run_argv(char *const argv[], char *out, int out_cap) {
	int pipefd[2];
	if (pipe(pipefd) != 0) return -1;
	pid_t pid = fork();
	if (pid < 0) {
		close(pipefd[0]);
		close(pipefd[1]);
		return -1;
	}
	if (pid == 0) {
		close(pipefd[0]);
		dup2(pipefd[1], 1);
		dup2(pipefd[1], 2);
		close(pipefd[1]);
		execvp(argv[0], argv);
		_exit(127);
	}
	close(pipefd[1]);
	if (out && out_cap > 0) {
		int pos = 0;
		out[0] = '\0';
		while (pos < out_cap - 1) {
			ssize_t n = read(pipefd[0], out + pos, (size_t)(out_cap - 1 - pos));
			if (n <= 0) break;
			pos += (int)n;
		}
		out[pos] = '\0';
	} else {
		char sink[256];
		while (read(pipefd[0], sink, sizeof sink) > 0) {}
	}
	close(pipefd[0]);
	int st;
	if (waitpid(pid, &st, 0) < 0) return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int copy_file(const char *src, const char *dst) {
	FILE *in = fopen(src, "rb");
	if (!in) return -1;
	FILE *o = fopen(dst, "wb");
	if (!o) {
		fclose(in);
		return -1;
	}
	char buf[4096];
	size_t n;
	int rc = 0;
	while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
		if (fwrite(buf, 1, n, o) != n) {
			rc = -1;
			break;
		}
	}
	fclose(in);
	fclose(o);
	return rc;
}

/* mkdir -p without a shell. */
static void mkdir_p(const char *path) {
	char tmp[512];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p != '/') continue;
		*p = '\0';
		mkdir(tmp, 0755);
		*p = '/';
	}
	mkdir(tmp, 0755);
}

/* rm -rf without a shell. Test scratch only. */
static void remove_tree(const char *path) {
	DIR *d = opendir(path);
	if (d) {
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL) {
			if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
				continue;
			char child[600];
			snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
			struct stat st;
			if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode))
				remove_tree(child);
			else
				unlink(child);
		}
		closedir(d);
	}
	rmdir(path);
}

#endif /* TEST_HELPERS_H */

