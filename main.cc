#include <drogon/drogon.h>
#include "db/Database.h"

int main() {
    drogon::app().loadConfigFile("config.json");
    // Drogon creates its DB clients inside run(); the beginning advice runs
    // right after that, before the HTTP listeners start accepting requests.
    drogon::app().registerBeginningAdvice([] { db::initSchema(); });
    drogon::app().run();
    return 0;
}
