#include <drogon/drogon.h>
#include "db/Database.h"
#include "utils/ServerFetcher.h"

int main() {
    drogon::app().loadConfigFile("config.json");
    // Drogon creates its DB clients inside run(); the beginning advice runs
    // right after that, before the HTTP listeners start accepting requests.
    drogon::app().registerBeginningAdvice([] {
        db::initSchema();

        auto fetcher = std::make_shared<utils::ServerFetcher>();
        fetcher->fetchAllVersions(utils::ServerFetcher::globalCatalog(),
                                  [fetcher](bool allOk, std::vector<std::string> errors) {
                                      if (allOk) {
                                          LOG_INFO << "VersionCatalog populated for all supported server software.";
                                      } else {
                                          for (const auto& err : errors) {
                                              LOG_WARN << "VersionCatalog fetch error: " << err;
                                          }
                                      }
                                  });
    });
    drogon::app().run();
    return 0;
}
