// Requirements: FLS-T-001, FLS-T-013, FLS-T-014 (host adapter scope only)
#define _GNU_SOURCE 1
#include "unity.h"
#include "hal/host/file_media.h"
#include "hal/host/sd_file_media.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SIZE 256u

/* Linker wrappers belong only to this executable, never the production API. */
typedef enum {
    NONE, LOAD_OPEN, LOAD_READ, LOAD_EXTRA, STREAM_CLOSE, TEMP_CREATE,
    STREAM_OPEN, IMAGE_WRITE, IMAGE_FLUSH, FILE_SYNC, PUBLISH,
    DIR_OPEN, DIR_SYNC, DIR_CLOSE
} fault_t;
static fault_t fault;
static unsigned fault_hits;
static irr_file_media_t *nested_save;
static int nested_result;
static char first_temp[1024], second_temp[1024];
static unsigned temp_count;

static int fail(fault_t point)
{
    if (fault != point) {
        return 0;
    }
    ++fault_hits;
    errno = EIO;
    return 1;
}

FILE *__real_fopen(const char *, const char *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    if (fail(LOAD_OPEN)) {
        errno = EACCES;
        return NULL;
    }
    return __real_fopen(path, mode);
}
size_t __real_fread(void *, size_t, size_t, FILE *);
size_t __wrap_fread(void *ptr, size_t size, size_t count, FILE *stream)
{
    return fail(LOAD_READ) ? 0u : __real_fread(ptr, size, count, stream);
}
int __real_fgetc(FILE *);
int __wrap_fgetc(FILE *stream)
{
    return fail(LOAD_EXTRA) ? 0 : __real_fgetc(stream);
}
int __real_fclose(FILE *);
int __wrap_fclose(FILE *stream)
{
    int result = __real_fclose(stream);
    return fail(STREAM_CLOSE) ? EOF : result;
}
int __real_mkstemp(char *);
int __wrap_mkstemp(char *path)
{
    if (fail(TEMP_CREATE)) {
        return -1;
    }
    int fd = __real_mkstemp(path);
    if (fd >= 0) {
        if (temp_count == 0u) {
            (void)snprintf(first_temp, sizeof(first_temp), "%s", path);
        } else {
            (void)snprintf(second_temp, sizeof(second_temp), "%s", path);
        }
        ++temp_count;
        if (nested_save != NULL) {
            irr_file_media_t *other = nested_save;
            nested_save = NULL;
            nested_result = irr_file_media_save(other);
        }
    }
    return fd;
}
FILE *__real_fdopen(int, const char *);
FILE *__wrap_fdopen(int fd, const char *mode)
{
    return fail(STREAM_OPEN) ? NULL : __real_fdopen(fd, mode);
}
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
size_t __wrap_fwrite(const void *ptr, size_t size, size_t count, FILE *stream)
{
    if (fail(IMAGE_WRITE)) {
        return __real_fwrite(ptr, size, count / 2u, stream);
    }
    return __real_fwrite(ptr, size, count, stream);
}
int __real_fflush(FILE *);
int __wrap_fflush(FILE *stream)
{
    return fail(IMAGE_FLUSH) ? EOF : __real_fflush(stream);
}
static int is_directory(int fd)
{
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISDIR(st.st_mode);
}
int __real_fsync(int);
int __wrap_fsync(int fd)
{
    return fail(is_directory(fd) ? DIR_SYNC : FILE_SYNC) ? -1 : __real_fsync(fd);
}
int __real_rename(const char *, const char *);
int __wrap_rename(const char *old_path, const char *new_path)
{
    return fail(PUBLISH) ? -1 : __real_rename(old_path, new_path);
}
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...)
{
    if ((flags & O_DIRECTORY) != 0 && fail(DIR_OPEN)) {
        return -1;
    }
    if ((flags & O_CREAT) != 0) {
        va_list args;
        va_start(args, flags);
        mode_t mode = (mode_t)va_arg(args, int);
        va_end(args);
        return __real_open(path, flags, mode);
    }
    return __real_open(path, flags);
}
int __real_close(int);
int __wrap_close(int fd)
{
    int inject = is_directory(fd) && fail(DIR_CLOSE);
    int result = __real_close(fd);
    return inject ? -1 : result;
}

static uint8_t backing[SIZE];
static irr_media_t media;
static irr_file_media_t fm;
static char directory[128], path[256], other_path[256];

void setUp(void)
{
    fault = NONE;
    fault_hits = 0u;
    temp_count = 0u;
    nested_save = NULL;
    (void)snprintf(directory, sizeof(directory), "/tmp/kilo/file-media-XXXXXX");
    TEST_ASSERT_NOT_NULL(mkdtemp(directory));
    (void)snprintf(path, sizeof(path), "%s/image", directory);
    (void)snprintf(other_path, sizeof(other_path), "%s/other", directory);
    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_MCU_FLASH, backing, SIZE, 8u);
    irr_file_media_init(&fm, &media, path);
}

void tearDown(void)
{
    fault = NONE;
    nested_save = NULL;
    DIR *dir = opendir(directory);
    if (dir != NULL) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (strcmp(entry->d_name, ".") != 0 &&
                strcmp(entry->d_name, "..") != 0) {
                char name[512];
                (void)snprintf(name, sizeof(name), "%s/%s", directory, entry->d_name);
                (void)remove(name);
            }
        }
        (void)closedir(dir);
    }
    (void)rmdir(directory);
}

static void write_image(size_t length)
{
    FILE *stream = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(stream);
    for (size_t i = 0u; i < length; ++i) {
        TEST_ASSERT_NOT_EQUAL(EOF, fputc(0x37, stream));
    }
    TEST_ASSERT_EQUAL_INT(0, fclose(stream));
}

static void assert_reopened(uint8_t value)
{
    uint8_t actual[SIZE], expected[SIZE];
    memset(actual, 0, sizeof(actual));
    memset(expected, value, sizeof(expected));
    irr_media_t fresh;
    irr_file_media_t reader;
    irr_media_init(&fresh, IRR_MEDIA_MCU_FLASH, actual, SIZE, 8u);
    irr_file_media_init(&reader, &fresh, path);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_load(&reader));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, actual, SIZE);
}

static void assert_unchanged(void)
{
    uint8_t expected[SIZE];
    memset(expected, 0xFF, sizeof(expected));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, backing, SIZE);
}

static void test_save_load_roundtrip(void)
{
    memset(backing, 0xA6, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&fm));
    assert_reopened(0xA6);
}

static void test_missing_and_bad_lengths(void)
{
    irr_sd_file_media_t sd = {&media, path};
    TEST_ASSERT_EQUAL_INT(1, irr_file_media_load(&fm));
    TEST_ASSERT_EQUAL_INT(1, irr_sd_file_media_load(&sd));
    assert_unchanged();
    const size_t lengths[] = {0u, 1u, SIZE - 1u, SIZE + 1u, SIZE * 2u};
    for (size_t i = 0u; i < sizeof(lengths) / sizeof(lengths[0]); ++i) {
        write_image(lengths[i]);
        TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&fm));
        TEST_ASSERT_EQUAL_INT(-1, irr_sd_file_media_load(&sd));
        assert_unchanged();
    }
}

static void test_not_directory_and_directory_image(void)
{
    write_image(SIZE);
    (void)snprintf(other_path, sizeof(other_path), "%s/image/child", directory);
    fm.path = other_path;
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&fm));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&fm));
    fm.path = directory;
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&fm));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&fm));
    assert_unchanged();
}

static void test_invalid_arguments(void)
{
    irr_file_media_init(NULL, NULL, NULL);
    irr_sd_file_media_init(NULL, NULL, NULL);
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(NULL));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(NULL));
    TEST_ASSERT_EQUAL_INT(-1, irr_sd_file_media_load(NULL));
    TEST_ASSERT_EQUAL_INT(-1, irr_sd_file_media_save(NULL));
    irr_media_t invalid = media;
    const irr_media_ops_t ops = {0};
    irr_file_media_t cases[] = {{NULL, path}, {&media, NULL}, {&media, ""},
                               {&invalid, path}};
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (i == 3u) {
            invalid.backing = NULL;
        }
        TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&cases[i]));
        TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&cases[i]));
        irr_sd_file_media_t sd = {cases[i].media, cases[i].path};
        TEST_ASSERT_EQUAL_INT(-1, irr_sd_file_media_load(&sd));
        TEST_ASSERT_EQUAL_INT(-1, irr_sd_file_media_save(&sd));
    }
    invalid = media;
    invalid.size = 0u;
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&cases[3]));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&cases[3]));
    invalid = media;
    invalid.ops = &ops;
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&cases[3]));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&cases[3]));
    char long_path[1100];
    memset(long_path, 'x', sizeof(long_path) - 1u);
    long_path[sizeof(long_path) - 1u] = '\0';
    fm.path = long_path;
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&fm));
    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_save(&fm));
}

static void test_load_faults_never_publish(void)
{
    write_image(SIZE);
    const fault_t faults[] = {LOAD_OPEN, LOAD_READ, LOAD_EXTRA, STREAM_CLOSE};
    for (int sd = 0; sd < 2; ++sd) {
        for (size_t i = 0u; i < sizeof(faults) / sizeof(faults[0]); ++i) {
            fault = faults[i];
            fault_hits = 0u;
            irr_sd_file_media_t wrapper = {&media, path};
            int result = sd ? irr_sd_file_media_load(&wrapper) : irr_file_media_load(&fm);
            TEST_ASSERT_EQUAL_INT(-1, result);
            TEST_ASSERT_EQUAL_UINT(1u, fault_hits);
            fault = NONE;
            assert_unchanged();
        }
    }
}

static void save_fault(fault_t point, int after_rename)
{
    for (int sd = 0; sd < 2; ++sd) {
        memset(backing, 0x37, SIZE);
        TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&fm));
        memset(backing, 0x92, SIZE);
        fault = point;
        fault_hits = 0u;
        irr_sd_file_media_t wrapper = {&media, path};
        int result = sd ? irr_sd_file_media_save(&wrapper) : irr_file_media_save(&fm);
        TEST_ASSERT_EQUAL_INT(-1, result);
        TEST_ASSERT_EQUAL_UINT(1u, fault_hits);
        fault = NONE;
        assert_reopened(after_rename ? 0x92 : 0x37);
        DIR *dir = opendir(directory);
        TEST_ASSERT_NOT_NULL(dir);
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            TEST_ASSERT_NULL(strstr(entry->d_name, ".tmp."));
        }
        TEST_ASSERT_EQUAL_INT(0, closedir(dir));
    }
}

#define SAVE_FAULT_TEST(name, point, after) \
    static void name(void) { save_fault(point, after); }
SAVE_FAULT_TEST(test_temp_create_failure, TEMP_CREATE, 0)
SAVE_FAULT_TEST(test_stream_open_failure, STREAM_OPEN, 0)
SAVE_FAULT_TEST(test_partial_write_failure, IMAGE_WRITE, 0)
SAVE_FAULT_TEST(test_flush_failure, IMAGE_FLUSH, 0)
SAVE_FAULT_TEST(test_file_sync_failure, FILE_SYNC, 0)
SAVE_FAULT_TEST(test_file_close_failure, STREAM_CLOSE, 0)
SAVE_FAULT_TEST(test_rename_failure, PUBLISH, 0)
SAVE_FAULT_TEST(test_directory_open_uncertainty, DIR_OPEN, 1)
SAVE_FAULT_TEST(test_directory_sync_uncertainty, DIR_SYNC, 1)
SAVE_FAULT_TEST(test_directory_close_uncertainty, DIR_CLOSE, 1)

static void test_distinct_paths_and_sd_roundtrip(void)
{
    uint8_t expected[SIZE];
    memset(backing, 0x11, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&fm));
    irr_sd_file_media_t sd = {&media, other_path};
    memset(backing, 0x22, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_sd_file_media_save(&sd));
    assert_reopened(0x11);
    memset(backing, 0, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_sd_file_media_load(&sd));
    memset(expected, 0x22, SIZE);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, backing, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_load(&fm));
    memset(expected, 0x11, SIZE);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, backing, SIZE);
}

static void test_interleaved_saves_use_unique_temps(void)
{
    uint8_t other[SIZE];
    irr_media_t other_media;
    memset(other, 0x22, SIZE);
    irr_media_init(&other_media, IRR_MEDIA_MCU_FLASH, other, SIZE, 8u);
    irr_file_media_t concurrent = {&other_media, path};
    nested_save = &concurrent;
    memset(backing, 0x11, SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&fm));
    TEST_ASSERT_EQUAL_INT(0, nested_result);
    TEST_ASSERT_EQUAL_UINT(2u, temp_count);
    TEST_ASSERT_NOT_EQUAL(0, strcmp(first_temp, second_temp));
    assert_reopened(0x11);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_missing_and_bad_lengths);
    RUN_TEST(test_not_directory_and_directory_image);
    RUN_TEST(test_invalid_arguments);
    RUN_TEST(test_load_faults_never_publish);
    RUN_TEST(test_temp_create_failure);
    RUN_TEST(test_stream_open_failure);
    RUN_TEST(test_partial_write_failure);
    RUN_TEST(test_flush_failure);
    RUN_TEST(test_file_sync_failure);
    RUN_TEST(test_file_close_failure);
    RUN_TEST(test_rename_failure);
    RUN_TEST(test_directory_open_uncertainty);
    RUN_TEST(test_directory_sync_uncertainty);
    RUN_TEST(test_directory_close_uncertainty);
    RUN_TEST(test_distinct_paths_and_sd_roundtrip);
    RUN_TEST(test_interleaved_saves_use_unique_temps);
    return UNITY_END();
}
