#include "Project/ProjectLayout.h"

#include "Utils/Paths.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace Binax::ProjectLayout
{
namespace
{
namespace fs = std::filesystem;

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.size() >= prefix.size() &&
           text.substr(0, prefix.size()) == prefix;
}

bool EndsWith(std::string_view text, std::string_view suffix)
{
    return text.size() >= suffix.size() &&
           text.substr(text.size() - suffix.size()) == suffix;
}

bool IsTransientWindow(std::string_view name)
{
    return StartsWith(name, "##TOAST") ||
           StartsWith(name, "Material: ") ||
           StartsWith(name, "Debug##") ||
           EndsWith(name, "##dialog") ||
           EndsWith(name, "##prefab_save");
}

std::string TrimCarriageReturn(std::string_view line)
{
    if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
    return std::string(line);
}

bool WriteAtomic(const fs::path& path, std::string_view text, std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    if (ec)
    {
        error = "cannot create layout directory '" +
                Paths::ToUtf8(path.parent_path()) + "': " + ec.message();
        return false;
    }
    fs::path temp = path;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            error = "cannot write layout file '" + Paths::ToUtf8(path) + "'";
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file.good())
        {
            error = "failed while writing layout file '" + Paths::ToUtf8(path) + "'";
            return false;
        }
    }
    fs::remove(path, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        error = "cannot replace layout file '" + Paths::ToUtf8(path) +
                "': " + ec.message();
        return false;
    }
    ec.clear();
    fs::rename(temp, path, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        error = "cannot publish layout file '" + Paths::ToUtf8(path) + "': " + ec.message();
        return false;
    }
    return true;
}
} // namespace

std::string DefaultIni()
{
    return
        "[Window][Viewport]\n"
        "Pos=252,0\n"
        "Size=1121,695\n"
        "\n"
        "[Window][Hierarchy]\n"
        "Pos=-5,1\n"
        "Size=250,1031\n"
        "\n"
        "[Window][Inspector]\n"
        "Pos=1369,-7\n"
        "Size=552,1032\n"
        "\n"
        "[Window][Asset Browser / Console]\n"
        "Pos=250,698\n"
        "Size=1100,360\n"
        "\n"
        "[Window][Asset Browser]\n"
        "Pos=252,483\n"
        "Size=1100,474\n"
        "\n"
        "[Window][Console]\n"
        "Pos=237,720\n"
        "Size=1196,334\n"
        "\n"
        "[Window][Stats]\n"
        "Pos=1083,76\n"
        "Size=299,531\n"
        "\n"
        "[Window][Shader Editor]\n"
        "Pos=666,89\n"
        "Size=913,775\n"
        "\n"
        "[Window][Shadow Settings]\n"
        "Pos=381,342\n"
        "Size=460,560\n"
        "\n"
        "[Window][Lighting Settings]\n"
        "Pos=60,60\n"
        "Size=460,640\n"
        "\n"
        "[Window][Input Actions]\n"
        "Pos=182,101\n"
        "Size=780,760\n"
        "\n"
        "[Window][Asset Pipeline]\n"
        "Pos=395,93\n"
        "Size=953,910\n"
        "\n"
        "[Window][Cinematics]\n"
        "Pos=300,80\n"
        "Size=440,650\n";
}

std::string FilterIni(std::string_view ini)
{
    std::string out;
    out.reserve(ini.size());

    bool skipping = false;
    size_t begin = 0;
    while (begin < ini.size())
    {
        const size_t newline = ini.find('\n', begin);
        const size_t end = newline == std::string_view::npos ? ini.size() : newline;
        const std::string line = TrimCarriageReturn(ini.substr(begin, end - begin));
        const bool hasNewline = newline != std::string_view::npos;

        bool section = false;
        bool transient = false;
        if (line.size() >= 3 && line.front() == '[' && line.back() == ']')
        {
            section = true;
            const std::string_view body(line.data() + 1, line.size() - 2);
            constexpr std::string_view kWindowPrefix = "Window][";
            if (StartsWith(body, kWindowPrefix))
            {
                const std::string_view name =
                    body.substr(kWindowPrefix.size(),
                                body.size() - kWindowPrefix.size());
                transient = IsTransientWindow(name);
            }
        }

        if (section)
            skipping = transient;

        if (!skipping)
        {
            out += TrimCarriageReturn(ini.substr(begin, end - begin));
            out += hasNewline ? '\n' : '\0';
            if (!hasNewline)
                break;
        }

        if (!hasNewline)
            break;
        begin = newline + 1;
    }

    // The loop above appends a NUL only for a final line without a newline.
    // Strip it: the returned settings are exposed through std::string::c_str.
    if (!out.empty() && out.back() == '\0')
        out.pop_back();
    return out;
}

bool PrepareFile(const fs::path& path, std::string& error)
{
    std::error_code ec;
    if (!fs::exists(path, ec) || ec)
    {
        return WriteAtomic(path, DefaultIni(), error);
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot read layout file '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    // Close the input before replacing the file; Windows keeps open handles
    // locked against remove/rename.
    file.close();
    const std::string filtered = FilterIni(buffer.str());
    return WriteAtomic(path, filtered, error);
}

bool SaveFiltered(const fs::path& path, std::string_view settings, std::string& error)
{
    return WriteAtomic(path, FilterIni(settings), error);
}

} // namespace Binax::ProjectLayout
