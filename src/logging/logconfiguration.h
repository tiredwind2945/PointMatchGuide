#pragma once

#include <powercomm/logging/LogManager.h>

/// Product-owned routing and retention policy; an empty path uses application logging.ini.
PowerComm::Logging::LogManagerConfig pointMatchLogConfiguration(const QString &settingsPath = {});
