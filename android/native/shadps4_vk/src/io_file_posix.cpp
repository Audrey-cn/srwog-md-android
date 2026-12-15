// POSIX replacement for shadps4/common/io_file.cpp.
//
// Why self-written (AGENTS.md §1.5.1): the copy in SRWOGMDRecomp is Windows-only
// (_wfsopen / _wfopen_s / CreateFileMapping2 / NtSetInformationFile / _commit /
// _chsize_s, io_file.cpp:146-271) and this repo has no pristine POSIX shadPS4 tree
// to borrow from; jail-recomp is PS Vita and not applicable. Behaviour mirrors the
// Windows version line for line where POSIX has an equivalent:
//   Open/_wfopen_s -> fopen + errno      Close/CloseHandle -> fclose
//   Unlink(NtSetInformationFile delete)  -> unlink() (POSIX delete-on-last-close)
//   Commit/_commit -> fflush+fsync       SetSize/_chsize_s -> ftruncate
//   Seek/Tell fseeko/ftello (unchanged)  GetFileMapping -> not used by any caller
//   (grep GetFileMapping across shadps4/ returns only io_file.*); returns 0 with a
//   warning instead of the Windows HANDLE.
// FileShareFlag is a Windows sharing concept; POSIX fopen has no equivalent and the
// flag is accepted-and-ignored (same as upstream when flag == ShareReadOnly on a
// single-threaded path).

#include <cerrno>
#include <cstring>
#include <vector>

#include <unistd.h>

#include "common/io_file.h"
#include "common/logging/log.h"
#include "common/path_util.h"

namespace Common::FS {

namespace fs = std::filesystem;

namespace {

[[nodiscard]] constexpr const char* AccessModeToStr(FileAccessMode mode, FileType type) {
    switch (type) {
    case FileType::BinaryFile:
        switch (mode) {
        case FileAccessMode::Read:
            return "rb";
        case FileAccessMode::Append:
            return "ab";
        case FileAccessMode::Write:
        case FileAccessMode::ReadWrite:
            return "r+b";
        case FileAccessMode::ReadAppend:
            return "a+b";
        case FileAccessMode::Create:
            return "wb";
        }
        break;
    case FileType::TextFile:
        switch (mode) {
        case FileAccessMode::Read:
            return "r";
        case FileAccessMode::Append:
            return "a";
        case FileAccessMode::Write:
        case FileAccessMode::ReadWrite:
            return "r+";
        case FileAccessMode::ReadAppend:
            return "a+";
        case FileAccessMode::Create:
            return "w";
        }
        break;
    }
    return "";
}

[[nodiscard]] constexpr int ToSeekOrigin(SeekOrigin origin) {
    switch (origin) {
    case SeekOrigin::SetOrigin:
        return SEEK_SET;
    case SeekOrigin::CurrentPosition:
        return SEEK_CUR;
    case SeekOrigin::End:
        return SEEK_END;
    default:
        UNREACHABLE_MSG("Impossible SeekOrigin {}", static_cast<u32>(origin));
    }
}

} // Anonymous namespace

IOFile::IOFile() = default;

IOFile::IOFile(const std::string& path, FileAccessMode mode, FileType type, FileShareFlag flag) {
    Open(path, mode, type, flag);
}

IOFile::IOFile(std::string_view path, FileAccessMode mode, FileType type, FileShareFlag flag) {
    Open(path, mode, type, flag);
}

IOFile::IOFile(const fs::path& path, FileAccessMode mode, FileType type, FileShareFlag flag) {
    Open(path, mode, type, flag);
}

IOFile::~IOFile() {
    Close();
}

IOFile::IOFile(IOFile&& other) noexcept {
    std::swap(file_path, other.file_path);
    std::swap(file_access_mode, other.file_access_mode);
    std::swap(file_type, other.file_type);
    std::swap(file, other.file);
}

IOFile& IOFile::operator=(IOFile&& other) noexcept {
    std::swap(file_path, other.file_path);
    std::swap(file_access_mode, other.file_access_mode);
    std::swap(file_type, other.file_type);
    std::swap(file, other.file);
    return *this;
}

int IOFile::Open(const fs::path& path, FileAccessMode mode, FileType type, FileShareFlag flag) {
    Close();

    file_path = path;
    file_access_mode = mode;
    file_type = type;

    (void)flag; // POSIX has no Windows-style share modes (see file header)

    errno = 0;
    file = std::fopen(path.c_str(), AccessModeToStr(mode, type));
    const int result = errno;

    if (!IsOpen()) {
        const auto ec = std::error_code{result, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to open the file at path={}, error_message={}",
                  PathToUTF8String(file_path), ec.message());
    }

    return result;
}

void IOFile::Close() {
    if (!IsOpen()) {
        return;
    }

    errno = 0;

    const auto close_result = std::fclose(file) == 0;

    if (!close_result) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to close the file at path={}, ec_message={}",
                  PathToUTF8String(file_path), ec.message());
    }

    file = nullptr;
    file_mapping = 0;
}

void IOFile::Unlink() {
    if (!IsOpen()) {
        return;
    }

    // POSIX: unlink while open == Windows FILE_DISPOSITION_INFORMATION — the name is
    // removed now, contents live until the last close.
    if (::unlink(file_path.c_str()) != 0) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to unlink the file at path={}, ec_message={}",
                  PathToUTF8String(file_path), ec.message());
    }
}

uintptr_t IOFile::GetFileMapping() {
    // No caller in this tree (grep GetFileMapping -> only io_file.*).
    // TODO(evidence): implement mmap-backed mapping if a caller appears (M1c+).
    LOG_WARNING(Common_Filesystem, "GetFileMapping is not implemented on POSIX (path={})",
                PathToUTF8String(file_path));
    return 0;
}

std::string IOFile::ReadString(size_t length) const {
    std::vector<char> string_buffer(length);

    const auto chars_read = ReadSpan<char>(string_buffer);
    const auto string_size = chars_read != length ? chars_read : length;

    return std::string{string_buffer.data(), string_size};
}

bool IOFile::Flush() const {
    if (!IsOpen()) {
        return false;
    }

    errno = 0;

    const auto flush_result = std::fflush(file) == 0;

    if (!flush_result) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to flush the file at path={}, ec_message={}",
                  PathToUTF8String(file_path), ec.message());
    }

    return flush_result;
}

bool IOFile::Commit() const {
    if (!IsOpen()) {
        return false;
    }

    errno = 0;

    const auto commit_result = std::fflush(file) == 0 && ::fsync(fileno(file)) == 0;

    if (!commit_result) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to commit the file at path={}, ec_message={}",
                  PathToUTF8String(file_path), ec.message());
    }

    return commit_result;
}

bool IOFile::SetSize(u64 size) const {
    if (!IsOpen()) {
        return false;
    }

    errno = 0;

    const auto set_size_result = ::ftruncate(fileno(file), static_cast<off_t>(size)) == 0;

    if (!set_size_result) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem, "Failed to resize the file at path={}, size={}, ec_message={}",
                  PathToUTF8String(file_path), size, ec.message());
    }

    return set_size_result;
}

u64 IOFile::GetSize() const {
    if (!IsOpen()) {
        return 0;
    }

    // Flush any unwritten buffered data into the file prior to retrieving the file size.
    std::fflush(file);

    std::error_code ec;

    const auto file_size = fs::file_size(file_path, ec);

    if (ec) {
        LOG_ERROR(Common_Filesystem, "Failed to retrieve the file size of path={}, ec_message={}",
                  PathToUTF8String(file_path), ec.message());
        return 0;
    }

    return file_size;
}

bool IOFile::Seek(s64 offset, SeekOrigin origin) const {
    if (!IsOpen()) {
        return false;
    }

    errno = 0;

    const auto seek_result = fseeko(file, offset, ToSeekOrigin(origin)) == 0;

    if (!seek_result) {
        const auto ec = std::error_code{errno, std::generic_category()};
        LOG_ERROR(Common_Filesystem,
                  "Failed to seek the file at path={}, offset={}, origin={}, ec_message={}",
                  PathToUTF8String(file_path), offset, static_cast<u32>(origin), ec.message());
    }

    return seek_result;
}

s64 IOFile::Tell() const {
    if (!IsOpen()) {
        return 0;
    }

    errno = 0;

    return ftello(file);
}

u64 GetDirectorySize(const std::filesystem::path& path) {
    if (!fs::exists(path)) {
        return 0;
    }

    u64 total = 0;
    for (const auto& entry : fs::recursive_directory_iterator(path)) {
        if (fs::is_regular_file(entry.path())) {
            total += fs::file_size(entry.path());
        }
    }
    return total;
}

} // namespace Common::FS
