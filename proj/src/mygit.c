
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <errno.h>
#ifdef _WIN32
#include <direct.h>
#define MYGIT_MKDIR(path) _mkdir(path)
#else
#define MYGIT_MKDIR(path) mkdir(path, 0755)
#endif
#include "sha1.h"

#define REPO_DIR      ".mygit"
#define OBJECTS_DIR   ".mygit/objects"
#define INDEX_FILE    ".mygit/index"
#define HEAD_FILE     ".mygit/HEAD"

/* ---------- small utilities ---------- */

static void die(const char *msg) {
    fprintf(stderr, "mygit: %s\n", msg);
    exit(1);
}

static int repo_exists(void) {
    struct stat st;
    return stat(REPO_DIR, &st) == 0 && S_ISDIR(st.st_mode);
}

static void require_repo(void) {
    if (!repo_exists()) die("not a mygit repository (run 'mygit init' first)");
}

/* Read an entire file into a malloc'd buffer. Sets *len. Caller frees. */
static unsigned char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc(size + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, size, f);
    fclose(f);
    buf[got] = '\0';
    *len = got;
    return buf;
}

static void write_file(const char *path, const unsigned char *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) die("could not write file");
    fwrite(data, 1, len, f);
    fclose(f);
}

/* ---------- object storage (content-addressable) ---------- */

/* Serializes as "<type> <size>\0<content>" and hashes THAT whole buffer,
 * mirroring how Git derives object ids. Returns hex hash in out_hash[41]. */
static void object_path(const char *hash, char *path_out, size_t path_out_sz) {
    char dir[3] = { hash[0], hash[1], '\0' };
    snprintf(path_out, path_out_sz, "%s/%s", OBJECTS_DIR, dir);
}

static void store_object(const char *type, const unsigned char *content, size_t len, char out_hash[41]) {
    char header[64];
    int header_len = snprintf(header, sizeof(header), "%s %lu", type, (unsigned long)len);
    size_t full_len = (size_t)header_len + 1 + len; /* +1 for the NUL separator */
    unsigned char *full = malloc(full_len);
    memcpy(full, header, header_len);
    full[header_len] = '\0';
    memcpy(full + header_len + 1, content, len);

    sha1_hex(full, full_len, out_hash);

    char dir[64];
    object_path(out_hash, dir, sizeof(dir));
    MYGIT_MKDIR(dir); /* fine if it already exists */

    char filepath[128];
    snprintf(filepath, sizeof(filepath), "%s/%s", dir, out_hash + 2);

    struct stat st;
    if (stat(filepath, &st) != 0) { /* only write if not already stored (dedup!) */
        write_file(filepath, full, full_len);
    }
    free(full);
}

/* Loads a stored object's raw bytes (header + content). Caller frees. */
static unsigned char *load_object_raw(const char *hash, size_t *out_len) {
    char dir[64];
    object_path(hash, dir, sizeof(dir));
    char filepath[128];
    snprintf(filepath, sizeof(filepath), "%s/%s", dir, hash + 2);
    return read_file(filepath, out_len);
}

/* ---------- index (staging area): lines of "<hash> <filename>" ---------- */

typedef struct { char hash[41]; char filename[256]; } IndexEntry;

static int load_index(IndexEntry **out_entries) {
    size_t len;
    unsigned char *buf = read_file(INDEX_FILE, &len);
    if (!buf) { *out_entries = NULL; return 0; }

    int capacity = 16, count = 0;
    IndexEntry *entries = malloc(capacity * sizeof(IndexEntry));
    char *line = strtok((char *)buf, "\n");
    while (line) {
        if (strlen(line) > 0) {
            if (count == capacity) { capacity *= 2; entries = realloc(entries, capacity * sizeof(IndexEntry)); }
            sscanf(line, "%40s %255[^\n]", entries[count].hash, entries[count].filename);
            count++;
        }
        line = strtok(NULL, "\n");
    }
    free(buf);
    *out_entries = entries;
    return count;
}

static void save_index(IndexEntry *entries, int count) {
    FILE *f = fopen(INDEX_FILE, "w");
    if (!f) die("could not write index");
    for (int i = 0; i < count; i++) {
        fprintf(f, "%s %s\n", entries[i].hash, entries[i].filename);
    }
    fclose(f);
}

/* ---------- HEAD ---------- */

static void get_head(char out_hash[41]) {
    size_t len;
    unsigned char *buf = read_file(HEAD_FILE, &len);
    if (!buf || len == 0) { out_hash[0] = '\0'; if (buf) free(buf); return; }
    strncpy(out_hash, (char *)buf, 40);
    out_hash[40] = '\0';
    free(buf);
}

static void set_head(const char *hash) {
    write_file(HEAD_FILE, (const unsigned char *)hash, strlen(hash));
}

/* ---------- commands ---------- */

static void cmd_init(void) {
    if (repo_exists()) die("repository already initialized");
    MYGIT_MKDIR(REPO_DIR);
    MYGIT_MKDIR(OBJECTS_DIR);
    write_file(HEAD_FILE, (const unsigned char *)"", 0);
    write_file(INDEX_FILE, (const unsigned char *)"", 0);
    printf("Initialized empty mygit repository in %s/\n", REPO_DIR);
}

static void cmd_add(const char *filename) {
    require_repo();
    size_t len;
    unsigned char *content = read_file(filename, &len);
    if (!content) die("file not found");

    char hash[41];
    store_object("blob", content, len, hash);
    free(content);

    IndexEntry *entries;
    int count = load_index(&entries);

    int found = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(entries[i].filename, filename) == 0) {
            strcpy(entries[i].hash, hash);
            found = 1;
            break;
        }
    }
    if (!found) {
        entries = realloc(entries, (count + 1) * sizeof(IndexEntry));
        strcpy(entries[count].hash, hash);
        strncpy(entries[count].filename, filename, 255);
        count++;
    }
    save_index(entries, count);
    free(entries);
    printf("staged %s (%s)\n", filename, hash);
}

static void cmd_commit(const char *message) {
    require_repo();
    IndexEntry *entries;
    int count = load_index(&entries);
    if (count == 0) die("nothing staged (use 'mygit add <file>' first)");

    char parent[41];
    get_head(parent);

    /* Build the commit body as plain text. Its hash depends on the parent
     * hash, the message, AND every staged blob hash — so any change
     * anywhere in history changes every commit hash after it. */
    char body[8192];
    int off = 0;
    off += snprintf(body + off, sizeof(body) - off, "parent %s\n", parent[0] ? parent : "none");
    off += snprintf(body + off, sizeof(body) - off, "timestamp %ld\n", (long)time(NULL));
    off += snprintf(body + off, sizeof(body) - off, "\n%s\n\nfiles:\n", message);
    for (int i = 0; i < count; i++) {
        off += snprintf(body + off, sizeof(body) - off, "%s %s\n", entries[i].hash, entries[i].filename);
    }
    free(entries);

    char commit_hash[41];
    store_object("commit", (unsigned char *)body, off, commit_hash);
    set_head(commit_hash);

    printf("[%.7s] %s\n", commit_hash, message);
}

static void cmd_log(void) {
    require_repo();
    char cur[41];
    get_head(cur);
    if (cur[0] == '\0') { printf("no commits yet\n"); return; }

    while (cur[0] != '\0') {
        size_t len;
        unsigned char *raw = load_object_raw(cur, &len);
        if (!raw) die("corrupt object store: missing commit");

        /* skip "commit <size>\0" header */
        char *content = (char *)raw + strlen((char *)raw) + 1;

        char parent[41] = "";
        long timestamp = 0;
        sscanf(content, "parent %40s", parent);
        char *ts_line = strstr(content, "timestamp ");
        if (ts_line) sscanf(ts_line, "timestamp %ld", &timestamp);

        char *msg_start = strstr(content, "\n\n");
        char message[512] = "";
        if (msg_start) {
            msg_start += 2;
            char *msg_end = strstr(msg_start, "\n\n");
            size_t mlen = msg_end ? (size_t)(msg_end - msg_start) : strlen(msg_start);
            if (mlen > sizeof(message) - 1) mlen = sizeof(message) - 1;
            strncpy(message, msg_start, mlen);
            message[mlen] = '\0';
        }

        printf("commit %s\n", cur);
        if (timestamp) printf("Date:   %s", ctime(&timestamp));
        printf("\n    %s\n\n", message);

        free(raw);
        if (strcmp(parent, "none") == 0 || parent[0] == '\0') break;
        strcpy(cur, parent);
    }
}

static void cmd_cat_file(const char *hash) {
    require_repo();
    size_t len;
    unsigned char *raw = load_object_raw(hash, &len);
    if (!raw) die("no such object");
    char *content = (char *)raw + strlen((char *)raw) + 1;
    printf("type:    %.*s\n", (int)(content - (char*)raw - 1), raw);
    printf("--- content ---\n%s\n", content);
    free(raw);
}

/* ---------- entry point ---------- */

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: mygit <init|add|commit|log|cat-file> ...\n");
        return 1;
    }

    if (strcmp(argv[1], "init") == 0) {
        cmd_init();
    } else if (strcmp(argv[1], "add") == 0) {
        if (argc < 3) die("usage: mygit add <file>");
        cmd_add(argv[2]);
    } else if (strcmp(argv[1], "commit") == 0) {
        if (argc < 4 || strcmp(argv[2], "-m") != 0) die("usage: mygit commit -m \"message\"");
        cmd_commit(argv[3]);
    } else if (strcmp(argv[1], "log") == 0) {
        cmd_log();
    } else if (strcmp(argv[1], "cat-file") == 0) {
        if (argc < 3) die("usage: mygit cat-file <hash>");
        cmd_cat_file(argv[2]);
    } else {
        fprintf(stderr, "unknown command: %s\n", argv[1]);
        return 1;
    }
    return 0;
}
