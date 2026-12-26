// Filesystem on Zephyr's fs API (e.g., littlefs mounted from the devicetree fstab). The root path
// is absolute, e.g., "/lfs"
#include "filesystem.hh"

#include <algorithm>
#include <cerrno>
#include <zephyr/fs/fs.h>

namespace
{

std::string
FullPath(const std::string& root, std::string_view path)
{
    auto out = root;
    if (!path.empty())
    {
        out += '/';
        out += path;
    }

    return out;
}

std::optional<fs_dir_entry_type>
EntryType(const std::string& path)
{
    fs_dirent entry;
    if (fs_stat(path.c_str(), &entry) != 0)
    {
        return std::nullopt;
    }

    return entry.type;
}

// Create the parent directories of path, like std::filesystem::create_directories()
bool
CreateParents(const std::string& path)
{
    for (auto pos = path.find('/', 1); pos != std::string::npos; pos = path.find('/', pos + 1))
    {
        auto parent = path.substr(0, pos);
        auto type = EntryType(parent);

        if (type == FS_DIR_ENTRY_DIR)
        {
            continue;
        }
        if (type || fs_mkdir(parent.c_str()) != 0)
        {
            // A file in the way, or mkdir failed
            return false;
        }
    }

    return true;
}

} // namespace


class File::Impl
{
public:
    explicit Impl(bool writable)
        : m_writable(writable)
    {
        fs_file_t_init(&m_file);
    }

    ~Impl()
    {
        if (m_open)
        {
            fs_close(&m_file);
        }
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    bool Open(const std::string& path, fs_mode_t flags)
    {
        m_open = fs_open(&m_file, path.c_str(), flags) == 0;

        return m_open;
    }

    size_t Read(std::span<std::byte> out)
    {
        if (m_writable)
        {
            return 0;
        }

        auto n = fs_read(&m_file, out.data(), out.size());

        return n > 0 ? static_cast<size_t>(n) : 0;
    }

    bool Write(std::span<const std::byte> data)
    {
        if (!m_writable)
        {
            return false;
        }

        return fs_write(&m_file, data.data(), data.size()) == static_cast<ssize_t>(data.size());
    }

    bool Sync()
    {
        if (!m_writable)
        {
            // Nothing to store
            return true;
        }

        return fs_sync(&m_file) == 0;
    }

    std::optional<size_t> Size()
    {
        // Seek to the end and back, since fs_stat() might not include unsynced data
        auto pos = fs_tell(&m_file);
        if (pos < 0 || fs_seek(&m_file, 0, FS_SEEK_END) != 0)
        {
            return std::nullopt;
        }

        auto size = fs_tell(&m_file);
        if (fs_seek(&m_file, pos, FS_SEEK_SET) != 0 || size < 0)
        {
            return std::nullopt;
        }

        return static_cast<size_t>(size);
    }

private:
    fs_file_t m_file;
    const bool m_writable;
    bool m_open {false};
};


File::File(std::unique_ptr<Impl> impl)
    : m_impl(std::move(impl))
{
}

File::~File() = default;
File::File(File&& other) noexcept = default;
File& File::operator=(File&& other) noexcept = default;

size_t
File::Read(std::span<std::byte> out)
{
    return m_impl->Read(out);
}

bool
File::Write(std::span<const std::byte> data)
{
    return m_impl->Write(data);
}

bool
File::Sync()
{
    return m_impl->Sync();
}

std::optional<size_t>
File::Size()
{
    return m_impl->Size();
}


Filesystem::Filesystem(std::string_view root_path)
    : m_root_path(root_path)
{
}

std::optional<File>
Filesystem::OpenReadOnly(std::string_view path) const
{
    auto full_path = FullPath(m_root_path, path);
    if (EntryType(full_path) != FS_DIR_ENTRY_FILE)
    {
        return std::nullopt;
    }

    auto impl = std::make_unique<File::Impl>(false);
    if (!impl->Open(full_path, FS_O_READ))
    {
        return std::nullopt;
    }

    return File(std::move(impl));
}

std::optional<File>
Filesystem::OpenWritable(std::string_view path, WriteMode mode) const
{
    auto full_path = FullPath(m_root_path, path);
    if (!CreateParents(full_path) || EntryType(full_path) == FS_DIR_ENTRY_DIR)
    {
        return std::nullopt;
    }

    auto flags = static_cast<fs_mode_t>(FS_O_WRITE | FS_O_CREATE |
                                        (mode == WriteMode::kAppend ? FS_O_APPEND : FS_O_TRUNC));

    auto impl = std::make_unique<File::Impl>(true);
    if (!impl->Open(full_path, flags))
    {
        return std::nullopt;
    }

    return File(std::move(impl));
}

bool
Filesystem::FileExists(std::string_view path) const
{
    return EntryType(FullPath(m_root_path, path)).has_value();
}

std::vector<Filesystem::DirectoryEntry>
Filesystem::ListDirectory(std::string_view path) const
{
    auto full_path = FullPath(m_root_path, path);
    std::vector<DirectoryEntry> out;

    fs_dir_t dir;
    fs_dir_t_init(&dir);
    if (EntryType(full_path) != FS_DIR_ENTRY_DIR || fs_opendir(&dir, full_path.c_str()) != 0)
    {
        return out;
    }

    // fs_readdir() skips "." and "..", and ends with an empty name
    fs_dirent entry;
    while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0')
    {
        out.push_back({entry.name, entry.type == FS_DIR_ENTRY_DIR});
    }
    fs_closedir(&dir);

    // The iteration order is unspecified
    std::ranges::sort(out, {}, &DirectoryEntry::name);

    return out;
}

bool
Filesystem::Remove(std::string_view path) const
{
    auto full_path = FullPath(m_root_path, path);

    // fs_unlink() also removes empty directories
    if (EntryType(full_path) != FS_DIR_ENTRY_FILE)
    {
        return false;
    }

    return fs_unlink(full_path.c_str()) == 0;
}

bool
Filesystem::Move(std::string_view from, std::string_view to) const
{
    auto full_from = FullPath(m_root_path, from);
    auto full_to = FullPath(m_root_path, to);

    // fs_rename() replaces an existing destination
    if (!EntryType(full_from) || EntryType(full_to) || !CreateParents(full_to))
    {
        return false;
    }

    return fs_rename(full_from.c_str(), full_to.c_str()) == 0;
}

std::optional<uint64_t>
Filesystem::FreeSpace() const
{
    struct fs_statvfs stat;
    if (fs_statvfs(m_root_path.c_str(), &stat) != 0)
    {
        return std::nullopt;
    }

    return static_cast<uint64_t>(stat.f_bfree) * stat.f_frsize;
}
