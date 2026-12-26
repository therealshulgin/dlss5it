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

private:
    struct CloseFile {
        void operator()(void* handle) const noexcept;
    };
    std::unique_ptr<void, CloseFile> file_;
    std::filesystem::path path_;
    std::string info_;
};

} // namespace lens
