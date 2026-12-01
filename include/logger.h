#pragma once

#include <spdlog/sinks/basic_file_sink.h>

inline void SetupLog()
{
    auto logsFolder = SKSE::log::log_directory();
    if (!logsFolder) SKSE::stl::report_and_fail("SKSE log_directory not provided, logs disabled.");
    const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
    auto logFilePath = *logsFolder / std::format("{}.log", plugin->GetName());
    auto fileLoggerPtr = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logFilePath.string(), true);
    auto loggerPtr = std::make_shared<spdlog::logger>("log", std::move(fileLoggerPtr));
    spdlog::set_default_logger(std::move(loggerPtr));
#ifndef NDEBUG
    spdlog::set_level(spdlog::level::trace);
    spdlog::flush_on(spdlog::level::trace);
#else
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
#endif
    logger::info("{} v{} loaded on Skyrim {}.", plugin->GetName(), plugin->GetVersion(), REL::Module::get().version().string());
}
