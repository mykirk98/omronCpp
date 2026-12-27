#include "CapturedLog.h"

#include <iostream>

CCapturedLog::CCapturedLog()
    : m_pScreen(std::cout.rdbuf(m_text.rdbuf()))
{
}

CCapturedLog::~CCapturedLog()
{
    std::cout.rdbuf(m_pScreen);
}

std::string CCapturedLog::GetText() const
{
    return m_text.str();
}
