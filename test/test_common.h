#pragma once

#include <string>
#include <vector>
#include "TelnetServer.h"
#include "ConfigManager.h"

inline std::vector<std::string> g_telnetMessages;

inline TelnetServer::TelnetServer()
{
}

inline TelnetServer::~TelnetServer()
{
}

inline void TelnetServer::setup()
{
}

inline void TelnetServer::telnetPrint(const char *msg)
{
    if (msg != nullptr)
    {
        g_telnetMessages.emplace_back(msg);
    }
}

inline void TelnetServer::telnetPrint(const std::string &msg)
{
    g_telnetMessages.push_back(msg);
}

inline bool TelnetServer::hasClient() const
{
    return false;
}