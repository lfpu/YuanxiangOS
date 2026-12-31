#define main original_vfs_test_main
#include "vfs_test.cpp"
#undef main

static void test_views() {
    FakeFs root{10}, child{40}, nested{70};
    V::MountId root_id = 0, child_id = 0, nested_id = 0;
    assert(V::mount("/", ops, &root, root_id) == Result::Ok);
    assert(V::mount("/mnt", ops, &child, child_id) == Result::Ok);
    assert(V::mount("/mnt/nested", ops, &nested, nested_id) == Result::Ok);
    V::DescriptorTable unrestricted{}, restricted{}, inner{};
    assert(V::configure_file_view(restricted, "/MNT/") == Result::Ok);
    assert(V::configure_file_view(inner, "/mnt/nested") == Result::Ok);
    assert(V::configure_file_view(restricted, "/missing") == Result::NotFound);
    assert(V::configure_file_view(restricted, "/file") == Result::NotDirectory);
    assert(V::configure_file_view(restricted, "/mnt/..") == Result::InvalidArgument);
    char resolved[V::PathCapacity]{};
    assert(V::resolve_view_path(restricted.view, "/", resolved) == Result::Ok);
    assert(V::Path::equal(resolved, "/mnt"));
    assert(V::resolve_view_path(restricted.view, "/file", resolved) == Result::Ok);
    assert(V::Path::equal(resolved, "/mnt/file"));
    assert(V::resolve_view_path(restricted.view, "/mnt2/file", resolved) == Result::Ok);
    assert(V::Path::equal(resolved, "/mnt/mnt2/file"));
    V::NodeInfo info{};
    bool present = false;
    uint8_t buffer[32]{};
    uint32_t transferred = 0;
    assert(V::stat_view(restricted.view, "/", info) == Result::Ok && info.directory);
    assert(V::stat_view(restricted.view, "/file", info) == Result::Ok && info.size == 16);
    assert(V::list_view(restricted.view, "/", 0, info, present) == Result::Ok && present);
    assert(V::read_view(unrestricted.view, "/file", 0, buffer, 4, transferred) == Result::Ok);
    assert(transferred == 4 && buffer[0] == 10);
    assert(V::read_view(restricted.view, "/file", 0, buffer, 4, transferred) == Result::Ok);
    assert(transferred == 4 && buffer[0] == 40);
    assert(V::read_view(inner.view, "/file", 0, buffer, 4, transferred) == Result::Ok);
    assert(transferred == 4 && buffer[0] == 70);
    assert(V::read_view(restricted.view, "/nested/file", 0, buffer, 4, transferred) == Result::Ok);
    assert(transferred == 4 && buffer[0] == 70);
    const char* invalid_paths[] = {nullptr, "", "file", "/../file", "/./file", "/nested/../../file", "//file", "/a\\b"};
    const auto reads = root.reads + child.reads + nested.reads;
    for (const auto* path : invalid_paths) {
        V::Descriptor descriptor = 99;
        assert(V::open_descriptor(restricted, path, descriptor) == Result::InvalidArgument && !descriptor);
        assert(V::stat_view(restricted.view, path, info) == Result::InvalidArgument);
        assert(V::list_view(restricted.view, path, 0, info, present) == Result::InvalidArgument && !present);
        assert(V::read_view(restricted.view, path, 0, buffer, 4, transferred) == Result::InvalidArgument && !transferred);
    }
    assert(root.reads + child.reads + nested.reads == reads);
    V::Descriptor first = 0, second = 0;
    assert(V::open_descriptor(restricted, "/file", first) == Result::Ok);
    assert(V::open_descriptor(inner, "/file", second) == Result::Ok);
    assert(V::configure_file_view(restricted, "/") == Result::Busy);
    assert(V::read_descriptor(inner, first, buffer, 4, transferred) == Result::InvalidHandle);
    assert(V::read_descriptor(restricted, first, buffer, 4, transferred) == Result::Ok && buffer[0] == 40);
    assert(V::read_descriptor(inner, second, buffer, 4, transferred) == Result::Ok && buffer[0] == 70);
    assert(V::close_all_descriptors(restricted) == Result::Ok);
    assert(V::close_all_descriptors(inner) == Result::Ok);
    assert(V::configure_file_view(restricted, "/") == Result::Ok);
    assert(V::read_view(restricted.view, "/file", 0, buffer, 4, transferred) == Result::Ok && buffer[0] == 10);
    assert(V::unmount(nested_id) == Result::Ok);
    assert(V::unmount(child_id) == Result::Ok);
    std::puts("[PASS] Process file views, nested routing, path rejection, descriptor ownership and trusted reconfiguration");
}

static void test_path_bounds() {
    V::FileView view{};
    char resolved[V::PathCapacity]{};
    assert(V::resolve_view_path(view, "/file/", resolved) == Result::Ok);
    assert(V::Path::equal(resolved, "/file"));
    assert(V::Path::normalize("/mnt/nested", view.root));
    char long_path[V::PathCapacity]{};
    for (uint32_t i = 0; i < V::PathCapacity - 1; ++i)
        long_path[i] = i % 8 == 0 ? '/' : 'a';
    char normalized[V::PathCapacity]{};
    assert(V::Path::normalize(long_path, normalized));
    assert(V::resolve_view_path(view, long_path, resolved) == Result::InvalidArgument);
    assert(resolved[0] == 0);
    std::memset(view.root, 'a', sizeof(view.root));
    assert(V::resolve_view_path(view, "/file", resolved) == Result::InvalidArgument);
    assert(resolved[0] == 0);
    std::puts("[PASS] File view normalization, combined path bounds and malformed root rejection");
}

int main() {
    test_path_bounds();
    test_views();
    std::puts("[PASS] Process file view acceptance");
    return 0;
}
