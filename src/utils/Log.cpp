
#include "utils/Log.h"
#include <string.h>

int loglevel         = 0;
int g_log_update_cnt = 0;

void InitLogLevel()
{
#ifdef __ANDROID__
    char level[PROP_VALUE_MAX];
    int len = __system_property_get("vendor.ebook.log", level);
    if (len < 1)
    {
        loglevel = 0;
        return;
    }
#else
    char *level = getenv("RKEBOOK_LOG_LEVEL");
    if (level == NULL)
    {
        loglevel = 0;
        return;
    }
#endif

    if (!strncmp(level, "info", sizeof("info")))
        loglevel = EB_DBG_FETAL | EB_DBG_ERROR | EB_DBG_WARN | EB_DBG_INFO;
    else if (!strncmp(level, "debug", sizeof("debug")))
        loglevel = EB_DBG_FETAL | EB_DBG_ERROR | EB_DBG_WARN | EB_DBG_INFO |
                   EB_DBG_DEBUG;
    else if (!strncmp(level, "all", sizeof("all")))
        loglevel = EB_DBG_FETAL | EB_DBG_ERROR | EB_DBG_WARN | EB_DBG_INFO |
                   EB_DBG_DEBUG | EB_DBG_VERBOSE;
    else
        loglevel = 0;
};

void UpdateDebugLog()
{
    g_log_update_cnt++;
    if (g_log_update_cnt % 30 == 0)
    {
        InitLogLevel();
    }
};

int LogLevel() { return loglevel; };