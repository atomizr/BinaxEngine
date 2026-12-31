
#pragma once

#include <spdlog/spdlog.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <memory>
#include <filesystem>

namespace Binax {

class Log
{
public:
    static void Init();
    // Replaces the per-project sink.  The editor always keeps its bootstrap
    // debug.log sink; once a project is open its session log is also written
    // to User/editor.log (the path comes from the manifest).
    static void SetProjectLogFile(const std::filesystem::path& path);

    
    
    
    static std::shared_ptr<spdlog::logger>& GetCoreLogger()
    {
        if (!s_CoreLogger)
            Init();
        return s_CoreLogger;
    }

private:
    static std::shared_ptr<spdlog::logger> s_CoreLogger;
};

} 


#define BINAX_LOG_TRACE(...)    ::Binax::Log::GetCoreLogger()->trace(__VA_ARGS__)
#define BINAX_LOG_INFO(...)     ::Binax::Log::GetCoreLogger()->info(__VA_ARGS__)
#define BINAX_LOG_WARN(...)     ::Binax::Log::GetCoreLogger()->warn(__VA_ARGS__)
#define BINAX_LOG_ERROR(...)    ::Binax::Log::GetCoreLogger()->error(__VA_ARGS__)
#define BINAX_LOG_CRITICAL(...) ::Binax::Log::GetCoreLogger()->critical(__VA_ARGS__)
