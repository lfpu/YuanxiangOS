// kernel/fs.cpp
#include "fs.h"
#include "loader/boot_modules.h"

namespace FS {

static const uint8_t readme_txt[] =
    "YuanxiangOS Embedded File System\n"
    "=============================\n"
    "\n"
    "This tiny operating system now includes a read-only\n"
    "embedded filesystem. Use the Files app to browse\n"
    "directories and open text files.\n";

static const uint8_t about_txt[] =
    "YuanxiangOS File System\n"
    "-------------------\n"
    "\n"
    "This filesystem is a simple read-only virtual\n"
    "filesystem embedded in the kernel. It supports:\n"
    "  - root directory listing\n"
    "  - nested folders\n"
    "  - file open and read semantics\n";

static const uint8_t license_txt[] =
    "License.txt\n"
    "------------\n"
    "\n"
    "YuanxiangOS is an educational operating system\n"
    "project. The filesystem implementation\n"
    "included here is intended for learning purposes.\n";

static const uint8_t notes_txt[] =
    "Notes.txt\n"
    "---------\n"
    "\n"
    "- This file system is read-only and designed\n"
    "  for a minimal kernel environment.\n"
    "- Files are stored as constant data in the kernel.\n"
    "- Directory navigation is supported through the\n"
    "  /Documents folder.";

static const Entry documents_children[] = {
    {"LICENSE.TXT", license_txt, sizeof(license_txt) - 1, false, nullptr, 0},
    {"NOTES.TXT", notes_txt, sizeof(notes_txt) - 1, false, nullptr, 0},
};

static Entry application_children[YuanxiangOS::Loader::MaxBootApplications];

static Entry root_children[] = {
    {"README.TXT", readme_txt, sizeof(readme_txt) - 1, false, nullptr, 0},
    {"ABOUT.TXT", about_txt, sizeof(about_txt) - 1, false, nullptr, 0},
    {"Documents", nullptr, 0, true, documents_children, 2},
    {"Applications", nullptr, 0, true, application_children, 0},
};

static const Entry root_dir = {"/", nullptr, 0, true, root_children, 4};

static inline char to_upper(char c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    return c;
}

static bool compare_name(const char* a, const char* b) {
    while (*a && *b) {
        if (to_upper(*a) != to_upper(*b)) return false;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

void init() {
    // Publish bootloader-provided applications as read-only binary files.
    // The PMM owns the reservation of their original payload pages.
    using YuanxiangOS::Loader::BootModules;
    if (!BootModules::init()) return;
    root_children[3].child_count = 0;
    for (uint32_t i = 0; i < BootModules::count(); ++i) {
        const auto* app = BootModules::at(i);
        if (!app || !app->data || !app->size) continue;
        const uint32_t slot = root_children[3].child_count;
        if (slot >= YuanxiangOS::Loader::MaxBootApplications) break;
        application_children[slot] = {app->name, app->data, app->size, false, nullptr, 0};
        ++root_children[3].child_count;
    }
}

const Entry* root() {
    return &root_dir;
}

const Entry* find(const char* path) {
    if (!path) return nullptr;
    if (path[0] != '/') return nullptr;

    const Entry* current = &root_dir;
    const char* p = path + 1;

    if (*p == '\0') return current;

    while (*p) {
        char segment[32];
        int idx = 0;
        while (*p && *p != '/' && idx < (int)sizeof(segment) - 1) {
            segment[idx++] = *p++;
        }
        if (*p && *p != '/') return nullptr;
        segment[idx] = '\0';

        if (idx == 0) return nullptr;
        if (!current->is_directory) return nullptr;

        const Entry* next = nullptr;
        for (uint32_t i = 0; i < current->child_count; i++) {
            if (compare_name(current->children[i].name, segment)) {
                next = &current->children[i];
                break;
            }
        }
        if (!next) return nullptr;

        current = next;
        if (*p == '/') p++;
    }

    return current;
}

int list(const Entry* dir, const Entry** out_entries, int max_entries) {
    if (!dir || !dir->is_directory || !out_entries || max_entries <= 0) return 0;
    int count = 0;
    for (uint32_t i = 0; i < dir->child_count && count < max_entries; i++) {
        out_entries[count++] = &dir->children[i];
    }
    return count;
}

bool open(const char* path, Handle* handle) {
    if (!path || !handle) return false;
    const Entry* entry = find(path);
    if (!entry || entry->is_directory) return false;
    handle->entry = entry;
    handle->position = 0;
    return true;
}

uint32_t read(Handle* handle, void* buffer, uint32_t size) {
    if (!handle || !handle->entry || handle->entry->is_directory || !buffer) return 0;
    if (handle->position >= handle->entry->size || !handle->entry->data || !size) return 0;
    uint32_t available = handle->entry->size - handle->position;
    if (size > available) size = available;
    const uint8_t* source = handle->entry->data + handle->position;
    uint8_t* dest = (uint8_t*)buffer;
    for (uint32_t i = 0; i < size; i++) {
        dest[i] = source[i];
    }
    handle->position += size;
    return size;
}

const char* get_name(const Entry* entry) {
    if (!entry) return "";
    return entry->name;
}

bool is_directory(const Entry* entry) {
    return entry ? entry->is_directory : false;
}

}
