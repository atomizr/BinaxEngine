#include "Log.h"
#include "Paths.h"
#include "Utils/LogSink.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

namespace Binax {

std::shared_ptr<spdlog::logger> Log::s_CoreLogger;
namespace {
std::shared_ptr<spdlog::sinks::basic_file_sink_mt> s_ProjectLogSink;
}

void Log::Init()
{
    if (s_CoreLogger)
        return;

    std::vector<spdlog::sink_ptr> sinks;

    auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    consoleSink->set_pattern("%^[%T] %n: %v%$");
    sinks.push_back(consoleSink);

#if !defined(BINAX_RUNTIME_ONLY)
    try
    {
        const std::filesystem::path logPath = Paths::GetExecutableDir() / "debug.log";
        auto fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(
            Paths::ToUtf8(logPath), true);
        fileSink->set_pattern("[%Y-%m-%d %T] [%l] %n: %v");
        sinks.push_back(fileSink);
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "BINAX log: file sink init failed: %s\n", ex.what());
    }
#endif


    sinks.push_back(Binax::LogSink::Instance());

    s_CoreLogger = std::make_shared<spdlog::logger>(
        "BINAX", sinks.begin(), sinks.end());
    s_CoreLogger->set_level(spdlog::level::trace);
    s_CoreLogger->flush_on(spdlog::level::trace);
    spdlog::register_logger(s_CoreLogger);
}

void Log::SetProjectLogFile(const std::filesystem::path& path)
{
    auto& logger = GetCoreLogger();
    auto sinks = logger->sinks();
    if (s_ProjectLogSink)
    {
        std::erase(sinks, std::shared_ptr<spdlog::sinks::sink>(s_ProjectLogSink));
        s_ProjectLogSink.reset();
    }
    if (!path.empty())
    {
        try
        {
            std::error_code ec;
            if (path.has_parent_path())
                std::filesystem::create_directories(path.parent_path(), ec);
            s_ProjectLogSink =
                std::make_shared<spdlog::sinks::basic_file_sink_mt>(
                    Paths::ToUtf8(path), true);
            s_ProjectLogSink->set_pattern("[%Y-%m-%d %T] [%l] %v");
            sinks.push_back(s_ProjectLogSink);
        }
        catch (const std::exception& ex)
        {
            std::fprintf(stderr, "BINAX log: project sink init failed: %s\n", ex.what());
        }
    }
    logger->sinks() = std::move(sinks);
    logger->flush_on(spdlog::level::trace);
}

} 
