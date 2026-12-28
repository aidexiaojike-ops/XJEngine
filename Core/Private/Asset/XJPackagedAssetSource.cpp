#include "Asset/XJPackagedAssetSource.h"
#include "Asset/XJAssetRegistry.h"
#include <string_view>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace XJ
{
    namespace
    {
        namespace fs = std::filesystem;
        constexpr char Magic[] = "XJPAK001";
        constexpr uint32_t MaxFiles = 50000;
        constexpr uint64_t MaxFile = 512ull << 20;
        constexpr uint64_t MaxTotal = 4ull << 30;

        void Require(bool ok, const std::string& message)
        {
            if (!ok) throw std::runtime_error(message);
        }

        // 显式小端序，磁盘格式不依赖结构体填充或 size_t 的宽度。
        void Write32(std::ostream& out, uint32_t value)
        {
            for (unsigned i = 0; i < 4; ++i)
                out.put(static_cast<char>((value >> (8*i)) & 255));
        }

        uint32_t Read32(std::istream& in)
        {
            uint32_t result = 0;
            for (unsigned i = 0; i < 4; ++i)
            {
                int byte = in.get();
                Require(byte >= 0, "Truncated integer");
                result |= static_cast<uint32_t>(byte) << (8*i);
            }
            return result;
        }

        void Copy(std::istream& in, std::ostream& out, uint64_t size)
        {
            std::array<char, 65536> buffer;
            while (size)
            {
                auto n = static_cast<std::streamsize>(std::min<uint64_t>(size, buffer.size()));
                Require(bool(in.read(buffer.data(), n)), "Truncated payload");
                Require(bool(out.write(buffer.data(), n)), "Payload write failed");
                size -= n;
            }
        }

        // v1 对发布文件名使用便于跨平台检查的 ASCII 子集。
        // 拒绝绝对路径、反斜线、盘符、点路径、Windows 设备名及大小写冲突。
        std::string CheckedName(std::string path)
        {
            Require(!path.empty() && path.size() <= 220 && path.back() != '/', "Invalid path length");
            const std::string allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. /";
            Require(path.find_first_not_of(allowed) == std::string::npos, "Unsupported package path: " + path);
            for (char& c : path)
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            for (size_t start = 0; start < path.size();)
            {
                auto end = path.find('/', start);
                auto part = path.substr(start, end - start);
                Require(!part.empty() && part.back() != '.' && part.back() != ' ', "Invalid path component");
                auto base = part.substr(0, part.find('.'));
                while (!base.empty() && base.back() == ' ') base.pop_back();
                const bool port = base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) &&
                                  base[3] >= '0' && base[3] <= '9';
                Require(!port && base != "con" && base != "prn" && base != "aux" && base != "nul",
                        "Reserved device name");
                if (end == std::string::npos) break;
                start = end + 1;
            }
            return path;
        }

        void CheckRegistry(const fs::path& root)
        {
            std::ifstream input(root / "Config/AssetRegistry.json");
            Require(bool(input), "Missing Config/AssetRegistry.json");
            auto json = nlohmann::json::parse(input);
            Require(json.is_object() && !json.empty(), "Invalid registry");
            for (const auto& [key, value] : json.items())
            {
                // JSON 浮点数会在 get<整数>() 时被截断，先校验原始字段。
                Require(value.is_object() && value.at("handle").is_number_unsigned() &&
                        value.at("type").is_number_unsigned(), "Invalid asset identity: " + key);
                const auto handle = value.at("handle").get<XJAssetHandle>();
                const auto type = value.at("type").get<uint64_t>();
                Require(handle && !XJAsset::IsRuntimeHandle(handle) && key == std::to_string(handle) &&
                        type > 0 && type <= int(XJAssetType::Model) && value.at("name").is_string(),
                        "Invalid asset record: " + key);
                for (auto field : {"source", "imported"})
                {
                    auto path = value.at(field).get<std::string>();
                    if (path.empty() && std::string_view(field) == "imported") continue;
                    if (path == "builtin://mesh/TJCube" || path == "builtin:/mesh/TJCube")
                    {
                        Require(type == int(XJAssetType::Mesh), "Invalid built-in type");
                        continue;
                    }
                    if (path.starts_with("Resource/")) path.erase(0, 9);
                    CheckedName(path);
                    Require(fs::is_regular_file(root / path), "Missing registered file: " + path);
                }
            }
        }
    }

    bool XJPackagedAssetSource::Pack(const fs::path& resourceDir, const fs::path& output)
    {
        try
        {
            const auto root = fs::canonical(resourceDir);
            Require(!fs::exists(output), "Output already exists");
            // 在 Windows 下用目录身份判断，避免大小写不同或相对路径绕过检查。
            for (auto dir = fs::canonical(fs::absolute(output).parent_path()); ; dir = dir.parent_path())
            {
                Require(!fs::equivalent(dir, root), "Output must be outside Resource");
                if (dir == dir.root_path()) break;
            }
            std::vector<std::string> names;
            std::set<std::string> seen;
            uint64_t total = 0;
            for (const auto& file : fs::recursive_directory_iterator(root))
            {
                Require(!file.is_symlink(), "Symlink in Resource");
                if (file.is_directory()) continue;
                Require(file.is_regular_file(), "Unexpected file type");
                auto name = file.path().lexically_relative(root).generic_string();
                Require(seen.insert(CheckedName(name)).second, "Duplicate package path");
                const auto size = file.file_size();
                Require(names.size() < MaxFiles && size <= MaxFile && size <= MaxTotal - total,
                        "Package limit exceeded");
                total += size;
                names.push_back(name);
            }
            CheckRegistry(root);
            std::sort(names.begin(), names.end());
            std::ofstream out(output, std::ios::binary);
            Require(bool(out), "Cannot create package");
            out.write(Magic, 8);
            Write32(out, static_cast<uint32_t>(names.size()));
            total = 0;
            for (const auto& name : names)
            {
                std::ifstream file(root / name, std::ios::binary);
                Require(bool(file), "Cannot read " + name);
                auto size = fs::file_size(root / name);
                Require(size <= MaxFile && size <= MaxTotal - total, "Asset too large");
                total += size;
                Write32(out, static_cast<uint32_t>(name.size()));
                Write32(out, static_cast<uint32_t>(size));
                out.write(name.data(), name.size());
                Copy(file, out, size);
            }
            out.close();
            Require(bool(out), "Package close failed");
            return true;
        }
        catch (const std::exception& e)
        {
            spdlog::error("Pack failed: {}", e.what());
            return false;
        }
    }

    bool XJPackagedAssetSource::Mount(const fs::path& archive, const fs::path& destination)
    {
        try
        {
            std::ifstream in(archive, std::ios::binary);
            char magic[8];
            Require(bool(in.read(magic, 8)) && std::string_view(magic, 8) == Magic, "Bad package header");
            const auto count = Read32(in);
            Require(count && count <= MaxFiles, "Invalid entry count");
            // 仅写入新建的独占目录，绝不覆盖现有项目。
            Require(fs::create_directory(destination), "Destination must be a new directory");
            const auto root = destination / "Resource";
            fs::create_directory(root);
            std::set<std::string> seen;
            uint64_t total = 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                auto length = Read32(in);
                auto size = Read32(in);
                Require(length && length <= 220 && size <= MaxFile && size <= MaxTotal - total,
                        "Invalid record length");
                total += size;
                std::string name(length, '\0');
                Require(bool(in.read(name.data(), length)), "Truncated name");
                Require(seen.insert(CheckedName(name)).second, "Duplicate path");
                const auto file = root / name;
                fs::create_directories(file.parent_path());
                Require(!fs::exists(file), "File already exists");
                std::ofstream out(file, std::ios::binary);
                Require(bool(out), "Cannot create " + name);
                Copy(in, out, size);
                out.close();
                Require(bool(out), "File close failed");
            }
            Require(in.peek() == std::char_traits<char>::eof() && !in.bad(), "Unexpected trailing data");
            CheckRegistry(root);
            return true;
        }
        catch (const std::exception& e)
        {
            spdlog::error("Mount failed: {}", e.what());
            return false;
        }
    }

    XJAssetSource XJPackagedAssetSource::FromPackage()
    {
        // 发布目录在本次运行中只读，省去每次查文件时间的开销。
        auto source = XJAssetSource::FromFiles();
        source.TrackFiles = false;
        return source;
    }
}
