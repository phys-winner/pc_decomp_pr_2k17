/* A list on disk that grows by whole records (rdvk-pipeline-warm.bin). A write that fails halfway, on a full storage, would
 * leave a torn record, and the reader stops there: all that came after it would be lost at the next start. So the file is
 * cut back to its last whole record, at once or before the next one. No stdio: it would write the rest later. */
#pragma once
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace rdvk {
struct AppendFile {
    int fd = -1;
    int64_t good = 0;    /* the end of the last whole record */
    bool torn = false;

    /* At the end of the file, which holds whole records only. */
    void open(const std::string& path) {
        fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd >= 0) good = lseek(fd, 0, SEEK_END);
        if (good < 0) { close(fd); fd = -1; }
    }
    bool append(const void* data, size_t bytes) {
        if (fd < 0 || (torn && !cut())) return false;
        const auto* at = static_cast<const uint8_t*>(data);
        for (size_t left = bytes; left;) {
            const auto n = write(fd, at, left);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { torn = true; cut(); return false; }
            at += n;
            left -= size_t(n);
        }
        good += int64_t(bytes);
        return true;
    }
private:
    bool cut() { torn = ftruncate(fd, off_t(good)) != 0; return !torn; }
};
}  // namespace rdvk
