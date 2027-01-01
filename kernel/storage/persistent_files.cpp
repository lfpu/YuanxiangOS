#include "persistent_files.h"

namespace YuanxiangOS::Storage::PersistentFiles {
namespace {

struct Guard {
    Volume& volume;
    bool acquired;
    explicit Guard(Volume& value) : volume(value), acquired(!value.busy) {
        if (acquired) volume.busy = true;
    }
    ~Guard() { if (acquired) volume.busy = false; }
};

Status translate(P::Status status) {
    switch (status) {
        case P::Status::Ok: return Status::Ok;
        case P::Status::InvalidArgument: return Status::InvalidArgument;
        case P::Status::Unformatted: return Status::Unformatted;
        case P::Status::Corrupt: return Status::Corrupt;
        case P::Status::ReadOnly: return Status::ReadOnly;
        case P::Status::Unsupported: return Status::Unsupported;
        case P::Status::Busy: return Status::Busy;
        case P::Status::DeviceFailed: return Status::DeviceFailed;
        case P::Status::IoError: return Status::IoError;
        case P::Status::CapacityExceeded: return Status::CapacityExceeded;
        case P::Status::RecoveryRequired: return Status::RecoveryRequired;
    }
    return Status::IoError;
}

void copy_bytes(uint8_t* output, const uint8_t* input, uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) output[i] = input[i];
}

void clear(Volume& volume) {
    P::close(volume.store);
    volume.directory = {};
    volume.image_length = 0;
    volume.ready = false;
    volume.failed = false;
    for (auto& byte : volume.image) byte = 0;
    for (auto& byte : volume.candidate) byte = 0;
}

Status health(Volume& volume) {
    if (!volume.ready || volume.failed) return Status::RecoveryRequired;
    uint32_t transferred = 0;
    const auto status = P::read(volume.store, 0, nullptr, 0, transferred);
    if (status != P::Status::Ok) {
        volume.failed = true;
        return translate(status);
    }
    return Status::Ok;
}

Status load_directory(Volume& volume) {
    uint32_t length = 0;
    const auto status = P::read(volume.store, 0, volume.image, MaxImageBytes, length);
    if (status != P::Status::Ok) return translate(status);
    if (!length) return Status::Unformatted;
    Directory directory{};
    if (!decode(volume.image, length, directory)) return Status::Corrupt;
    volume.directory = directory;
    volume.image_length = length;
    volume.ready = true;
    return Status::Ok;
}

Status commit_directory(Volume& volume, uint32_t length) {
    Directory directory{};
    if (!decode(volume.candidate, length, directory)) return Status::Corrupt;
    const auto status = P::commit(volume.store, volume.candidate, length);
    if (status != P::Status::Ok) {
        if (volume.store.failed || status == P::Status::DeviceFailed ||
            status == P::Status::IoError || status == P::Status::RecoveryRequired)
            volume.failed = true;
        return translate(status);
    }
    copy_bytes(volume.image, volume.candidate, length);
    for (uint32_t i = length; i < MaxImageBytes; ++i) volume.image[i] = 0;
    volume.directory = directory;
    volume.image_length = length;
    volume.ready = true;
    return Status::Ok;
}

void file_info(const Entry& entry, FileInfo& info) {
    info = {};
    for (uint32_t i = 0; i < NameCapacity; ++i) info.name[i] = entry.name[i];
    info.length = entry.length;
}

enum class Mutation { Replace, Append, Remove };

Status mutate(Volume& volume, Mutation operation, const char* name,
              const void* data, uint32_t length) {
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    if (!valid_name(name) || (!data && length)) return Status::InvalidArgument;
    const auto status = health(volume);
    if (status != Status::Ok) return status;
    if (volume.store.read_only) return Status::ReadOnly;
    if (length > MaxFileBytes) return Status::CapacityExceeded;
    const int32_t index = find(volume.directory, name);
    const bool exists = index >= 0;
    if (!exists && operation != Mutation::Replace) return Status::NotFound;
    const uint32_t old_count = volume.directory.count;
    uint32_t count = old_count;
    if (!exists) ++count;
    else if (operation == Mutation::Remove) --count;
    if (count > MaxFiles) return Status::CapacityExceeded;
    const uint32_t old_length = exists ? volume.directory.entries[index].length : 0;
    uint32_t new_length = length;
    if (operation == Mutation::Append) {
        if (length > MaxFileBytes - old_length) return Status::CapacityExceeded;
        if (!length) return Status::Ok;
        new_length += old_length;
    } else if (operation == Mutation::Remove) new_length = 0;
    const uint32_t retained = volume.image_length - data_offset(old_count) - old_length;
    const uint32_t header = data_offset(count);
    if (retained > MaxImageBytes - header ||
        new_length > MaxImageBytes - header - retained) return Status::CapacityExceeded;
    const uint32_t total = header + retained + new_length;
    const auto* input = static_cast<const uint8_t*>(data);
    if (!encode_header(volume.candidate, total, count)) return Status::Corrupt;
    uint32_t cursor = header;
    uint32_t target = 0;
    for (uint32_t i = 0; i < old_count; ++i) {
        const auto& entry = volume.directory.entries[i];
        const bool selected = exists && i == static_cast<uint32_t>(index);
        if (selected && operation == Mutation::Remove) continue;
        uint32_t bytes = entry.length;
        if (!selected) {
            copy_bytes(volume.candidate + cursor, volume.image + entry.offset, bytes);
        } else {
            bytes = new_length;
            if (operation == Mutation::Append) {
                copy_bytes(volume.candidate + cursor, volume.image + entry.offset, old_length);
                copy_bytes(volume.candidate + cursor + old_length, input, length);
            } else copy_bytes(volume.candidate + cursor, input, length);
        }
        if (!encode_entry(volume.candidate, total, count, target++, entry.name, cursor, bytes))
            return Status::Corrupt;
        cursor += bytes;
    }
    if (!exists) {
        copy_bytes(volume.candidate + cursor, input, new_length);
        if (!encode_entry(volume.candidate, total, count, target++, name, cursor, new_length))
            return Status::Corrupt;
        cursor += new_length;
    }
    if (target != count || cursor != total) return Status::Corrupt;
    return commit_directory(volume, total);
}

} // namespace

Status open(Volume& volume, DeviceId device, uint64_t first_lba) {
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    if (volume.ready && !volume.failed) return Status::Busy;
    clear(volume);
    const auto status = P::open(volume.store, device, first_lba);
    if (status != P::Status::Ok) {
        clear(volume);
        return translate(status);
    }
    const auto loaded = load_directory(volume);
    if (loaded != Status::Ok) clear(volume);
    return loaded;
}

Status initialize_blank(Volume& volume, DeviceId device, uint64_t first_lba) {
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    if (volume.ready && !volume.failed) return Status::Busy;
    clear(volume);
    auto status = P::open(volume.store, device, first_lba);
    if (status == P::Status::Unformatted)
        status = P::initialize_blank(volume.store, device, first_lba);
    if (status != P::Status::Ok) {
        clear(volume);
        return translate(status);
    }
    // Only an empty transaction payload may receive a new directory.
    // A nonempty payload is never overwritten, even when its format is invalid.
    if (volume.store.length != 0) {
        const auto loaded = load_directory(volume);
        clear(volume);
        return loaded == Status::Ok ? Status::Busy : loaded;
    }
    if (volume.store.read_only) {
        clear(volume);
        return Status::ReadOnly;
    }
    if (!encode_empty(volume.candidate, MaxImageBytes)) {
        clear(volume);
        return Status::Corrupt;
    }
    const auto committed = commit_directory(volume, HeaderBytes);
    if (committed != Status::Ok) clear(volume);
    return committed;
}

void close(Volume& volume) {
    Guard guard(volume);
    if (guard.acquired) clear(volume);
}

Status stat(Volume& volume, const char* name, FileInfo& info) {
    info = {};
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    if (!valid_name(name)) return Status::InvalidArgument;
    const auto status = health(volume);
    if (status != Status::Ok) return status;
    const int32_t index = find(volume.directory, name);
    if (index < 0) return Status::NotFound;
    file_info(volume.directory.entries[index], info);
    return Status::Ok;
}

Status list(Volume& volume, uint32_t index, FileInfo& info, bool& present) {
    info = {};
    present = false;
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    const auto status = health(volume);
    if (status != Status::Ok) return status;
    if (index >= volume.directory.count) return Status::Ok;
    file_info(volume.directory.entries[index], info);
    present = true;
    return Status::Ok;
}

Status inspect_capacity(Volume& volume, Capacity& capacity) {
    capacity = {};
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    const auto status = health(volume);
    if (status != Status::Ok) return status;
    capacity.files = volume.directory.count;
    capacity.max_files = MaxFiles;
    capacity.used_bytes = volume.image_length;
    capacity.free_bytes = MaxImageBytes - volume.image_length;
    capacity.max_bytes = MaxImageBytes;
    return Status::Ok;
}

Status read(Volume& volume, const char* name, uint32_t offset,
            void* destination, uint32_t capacity, uint32_t& transferred) {
    transferred = 0;
    Guard guard(volume);
    if (!guard.acquired) return Status::Busy;
    if (!valid_name(name) || (!destination && capacity)) return Status::InvalidArgument;
    const auto status = health(volume);
    if (status != Status::Ok) return status;
    const int32_t index = find(volume.directory, name);
    if (index < 0) return Status::NotFound;
    const auto& entry = volume.directory.entries[index];
    if (offset > entry.length) return Status::InvalidArgument;
    uint32_t bytes = entry.length - offset;
    if (bytes > capacity) bytes = capacity;
    copy_bytes(static_cast<uint8_t*>(destination), volume.image + entry.offset + offset, bytes);
    transferred = bytes;
    return Status::Ok;
}

Status replace(Volume& volume, const char* name, const void* data, uint32_t length) {
    return mutate(volume, Mutation::Replace, name, data, length);
}

Status append(Volume& volume, const char* name, const void* data, uint32_t length) {
    return mutate(volume, Mutation::Append, name, data, length);
}

Status remove(Volume& volume, const char* name) {
    return mutate(volume, Mutation::Remove, name, nullptr, 0);
}

} // namespace YuanxiangOS::Storage::PersistentFiles
