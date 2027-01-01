#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace lens {

// Keep this guard alive for the entire model session. It never loads the DLL.
class ModelFile {
public:
    explicit ModelFile(const std::filesystem::path& path);
    ~ModelFile() = default;
    const std::filesystem::path& path() const { return path_; }
    std::string info() const { return info_; }
    // Newer files hold a second, smaller network next to the full one. Look
    // for its weights without running or hashing the file. False on any error.
    static bool offersFast(const std::filesystem::path& path);

private:
    struct CloseFile {
        void operator()(void* handle) const noexcept;
    };
    std::unique_ptr<void, CloseFile> file_;
    std::filesystem::path path_;
    std::string info_;
};

} // namespace lens
