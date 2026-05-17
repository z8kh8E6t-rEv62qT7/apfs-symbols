#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <yyjson.h>

typedef struct ExportStats {
    unsigned long long emitted_count;
    unsigned long long directory_count;
    unsigned long long file_count;
    unsigned long long symlink_count;
    unsigned long long skipped_missing_path_count;
    unsigned long long skipped_missing_kind_count;
    unsigned long long skipped_unknown_kind_count;
    unsigned long long flat_path_source_count;
    bool saw_non_ok_status;
    bool saw_partial;
} ExportStats;

static void print_usage(FILE *stream) {
    fprintf(stream, "usage: apfs-parse-flatlist --input <parse-ondisk.json> [--output <paths.txt>]\n");
}

static bool string_equals(yyjson_val *value, const char *text) {
    return yyjson_equals_str(value, text);
}

static yyjson_val *object_get_path(yyjson_val *root, const char *const *keys, size_t key_count) {
    yyjson_val *current = root;
    for (size_t index = 0; index < key_count; ++index) {
        current = yyjson_obj_get(current, keys[index]);
        if (!current) {
            return NULL;
        }
    }
    return current;
}

static yyjson_val *directory_structure_flat_paths(yyjson_val *root) {
    const char *keys[] = {"directory_structure", "flat_paths"};
    return object_get_path(root, keys, sizeof(keys) / sizeof(keys[0]));
}

static yyjson_val *flat_paths_items(yyjson_val *flat_paths) {
    yyjson_val *items = yyjson_obj_get(flat_paths, "items");
    return yyjson_is_arr(items) ? items : NULL;
}

static void record_flat_paths_status(yyjson_val *flat_paths, ExportStats *stats) {
    yyjson_val *status = yyjson_obj_get(flat_paths, "status");
    yyjson_val *partial = yyjson_obj_get(flat_paths, "partial");
    if (status && !string_equals(status, "ok")) {
        stats->saw_non_ok_status = true;
    }
    if (yyjson_is_true(partial)) {
        stats->saw_partial = true;
    }
    stats->flat_path_source_count++;
}

static int emit_one_item(yyjson_val *item, FILE *output, ExportStats *stats) {
    yyjson_val *path = yyjson_obj_get(item, "path");
    yyjson_val *kind = yyjson_obj_get(item, "kind");
    if (!yyjson_is_str(path)) {
        stats->skipped_missing_path_count++;
        return 0;
    }
    if (!yyjson_is_str(kind)) {
        stats->skipped_missing_kind_count++;
        return 0;
    }

    const char *kind_text = yyjson_get_str(kind);
    size_t kind_len = yyjson_get_len(kind);
    if (kind_len == strlen("directory") && memcmp(kind_text, "directory", kind_len) == 0) {
        stats->directory_count++;
    } else if (kind_len == strlen("file") && memcmp(kind_text, "file", kind_len) == 0) {
        stats->file_count++;
    } else if (kind_len == strlen("symlink") && memcmp(kind_text, "symlink", kind_len) == 0) {
        stats->symlink_count++;
    } else {
        stats->skipped_unknown_kind_count++;
        return 0;
    }

    if (fwrite(kind_text, 1, kind_len, output) != kind_len ||
        fputc('\t', output) == EOF) {
        return -1;
    }

    const char *path_text = yyjson_get_str(path);
    size_t path_len = yyjson_get_len(path);
    if (fwrite(path_text, 1, path_len, output) != path_len ||
        fputc('\n', output) == EOF) {
        return -1;
    }

    stats->emitted_count++;
    return 0;
}

static int emit_items(yyjson_val *items, FILE *output, ExportStats *stats) {
    size_t index = 0;
    size_t max = 0;
    yyjson_val *item = NULL;
    yyjson_arr_foreach(items, index, max, item) {
        if (!yyjson_is_obj(item)) {
            stats->skipped_missing_path_count++;
            continue;
        }
        if (emit_one_item(item, output, stats) != 0) {
            return -1;
        }
    }
    return 0;
}

static int emit_from_directory_structure(yyjson_val *root, FILE *output, ExportStats *stats, bool *used_source) {
    yyjson_val *flat_paths = directory_structure_flat_paths(root);
    yyjson_val *items = flat_paths_items(flat_paths);
    if (!items) {
        *used_source = false;
        return 0;
    }
    *used_source = true;
    record_flat_paths_status(flat_paths, stats);
    return emit_items(items, output, stats);
}

static int emit_from_volumes(yyjson_val *root, FILE *output, ExportStats *stats, bool *used_source) {
    yyjson_val *volumes = yyjson_obj_get(root, "volumes");
    if (!yyjson_is_arr(volumes)) {
        *used_source = false;
        return 0;
    }

    bool any = false;
    size_t volume_index = 0;
    size_t volume_max = 0;
    yyjson_val *volume = NULL;
    yyjson_arr_foreach(volumes, volume_index, volume_max, volume) {
        if (!yyjson_is_obj(volume)) {
            continue;
        }
        const char *keys[] = {"root_tree", "flat_paths"};
        yyjson_val *flat_paths = object_get_path(volume, keys, sizeof(keys) / sizeof(keys[0]));
        yyjson_val *items = flat_paths_items(flat_paths);
        if (!items) {
            continue;
        }
        any = true;
        record_flat_paths_status(flat_paths, stats);
        if (emit_items(items, output, stats) != 0) {
            return -1;
        }
    }

    *used_source = any;
    return 0;
}

static int parse_args(int argc, char **argv, const char **input_path, const char **output_path) {
    *input_path = NULL;
    *output_path = NULL;

    for (int index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--input") == 0) {
            if (*input_path || index + 1 >= argc || argv[index + 1][0] == '\0') {
                return -1;
            }
            *input_path = argv[++index];
        } else if (strcmp(argv[index], "--output") == 0) {
            if (*output_path || index + 1 >= argc || argv[index + 1][0] == '\0') {
                return -1;
            }
            *output_path = argv[++index];
        } else if (strcmp(argv[index], "--help") == 0 || strcmp(argv[index], "-h") == 0) {
            print_usage(stdout);
            exit(0);
        } else {
            return -1;
        }
    }

    return *input_path ? 0 : -1;
}

int main(int argc, char **argv) {
    const char *input_path = NULL;
    const char *output_path = NULL;
    if (parse_args(argc, argv, &input_path, &output_path) != 0) {
        print_usage(stderr);
        return 64;
    }

    yyjson_read_err read_error;
    memset(&read_error, 0, sizeof(read_error));
    yyjson_doc *doc = yyjson_read_file(input_path, 0, NULL, &read_error);
    if (!doc) {
        fprintf(stderr,
                "error: failed to read JSON: %s at position %zu\n",
                read_error.msg ? read_error.msg : "unknown error",
                read_error.pos);
        return 66;
    }

    FILE *output = stdout;
    if (output_path) {
        output = fopen(output_path, "wb");
        if (!output) {
            fprintf(stderr, "error: failed to open output '%s': %s\n", output_path, strerror(errno));
            yyjson_doc_free(doc);
            return 73;
        }
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    ExportStats stats;
    memset(&stats, 0, sizeof(stats));

    bool used_source = false;
    int emit_result = emit_from_directory_structure(root, output, &stats, &used_source);
    if (emit_result == 0 && !used_source) {
        emit_result = emit_from_volumes(root, output, &stats, &used_source);
    }

    int exit_code = 0;
    if (emit_result != 0 || ferror(output)) {
        fprintf(stderr, "error: failed to write output: %s\n", strerror(errno));
        exit_code = 74;
    } else if (!used_source) {
        fprintf(stderr, "error: no flat_paths.items array found in artifact\n");
        exit_code = 65;
    }

    if (output_path && fclose(output) != 0 && exit_code == 0) {
        fprintf(stderr, "error: failed to close output '%s': %s\n", output_path, strerror(errno));
        exit_code = 74;
    }

    if (exit_code == 0) {
        if (stats.saw_non_ok_status) {
            fprintf(stderr, "warning: at least one flat_paths.status is not ok\n");
        }
        if (stats.saw_partial) {
            fprintf(stderr, "warning: at least one flat_paths result is partial\n");
        }
        if (stats.skipped_missing_path_count || stats.skipped_missing_kind_count || stats.skipped_unknown_kind_count) {
            fprintf(stderr,
                    "warning: skipped missing_path=%llu missing_kind=%llu unknown_kind=%llu\n",
                    stats.skipped_missing_path_count,
                    stats.skipped_missing_kind_count,
                    stats.skipped_unknown_kind_count);
        }
        fprintf(stderr,
                "summary: emitted=%llu directories=%llu files=%llu symlinks=%llu sources=%llu\n",
                stats.emitted_count,
                stats.directory_count,
                stats.file_count,
                stats.symlink_count,
                stats.flat_path_source_count);
    }

    yyjson_doc_free(doc);
    return exit_code;
}
