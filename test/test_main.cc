#define DROGON_TEST_MAIN
#include <drogon/drogon_test.h>
#include <drogon/drogon.h>

#include <filesystem>
#include <fstream>

#include "utils/ServerFetcher.h"
#include "utils/VersionCatalog.h"

namespace fs = std::filesystem;

namespace {
Json::Value parseJson(const std::string& text) {
    Json::CharReaderBuilder builder;
    Json::Value root;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    reader->parse(text.data(), text.data() + text.size(), &root, &errs);
    return root;
}
} // namespace

DROGON_TEST(VersionCatalogTest)
{
    VersionCatalog catalog;
    catalog.setVersions("paper", {"1.21.4", "1.21.1"});
    catalog.setVersions("vanilla", {"1.21.4", "25w02a"});

    CHECK(catalog.hasSoftware("paper"));
    CHECK(!catalog.hasSoftware("unknown"));
    CHECK(catalog.supports("paper", "1.21.4"));
    CHECK(!catalog.supports("paper", "1.12.2"));
    CHECK(catalog.getVersions("paper").size() == 2);

    auto json = catalog.toJson();
    CHECK(json["paper"].isArray());
    CHECK(json["paper"].size() == 2);
    CHECK(json["vanilla"][1].asString() == "25w02a");

    catalog.clear();
    CHECK(!catalog.hasSoftware("paper"));
}

DROGON_TEST(ServerFetcherSupportedSoftwareTest)
{
    const auto& list = utils::ServerFetcher::supportedSoftware();
    CHECK(list.size() == 10);
    auto has = [&](const std::string& s) {
        return std::find(list.begin(), list.end(), s) != list.end();
    };
    CHECK(has("vanilla"));
    CHECK(has("paper"));
    CHECK(has("folia"));
    CHECK(has("velocity"));
    CHECK(has("waterfall"));
    CHECK(has("purpur"));
    CHECK(has("fabric"));
    CHECK(has("quilt"));
    CHECK(has("forge"));
    CHECK(has("neoforge"));
}

DROGON_TEST(ServerFetcherParsersTest)
{
    auto vanillaJson = parseJson(R"({
        "versions": [
            {"id": "25w02a", "type": "snapshot"},
            {"id": "1.21.4", "type": "release"},
            {"id": "1.21.1", "type": "release"}
        ]
    })");
    auto allVanilla = utils::ServerFetcher::parseVanillaVersions(vanillaJson, true);
    CHECK(allVanilla.size() == 3);
    CHECK(allVanilla[0] == "25w02a");

    auto releaseVanilla = utils::ServerFetcher::parseVanillaVersions(vanillaJson, false);
    CHECK(releaseVanilla.size() == 2);
    CHECK(releaseVanilla[0] == "1.21.4");

    auto paperV3Json = parseJson(R"({
        "versions": {
            "1.20": ["1.20.4", "1.20.2"],
            "1.21": ["1.21.4", "1.21.1"]
        }
    })");
    auto paperVersions = utils::ServerFetcher::parsePaperVersions(paperV3Json);
    CHECK(paperVersions.size() == 4);
    CHECK(paperVersions[0] == "1.21.4");
    CHECK(paperVersions[3] == "1.20.2");

    auto fabricJson = parseJson(R"([
        {"version": "25w02a", "stable": false},
        {"version": "1.21.4", "stable": true}
    ])");
    CHECK(utils::ServerFetcher::parseFabricGameVersions(fabricJson, true).size() == 2);
    CHECK(utils::ServerFetcher::parseFabricGameVersions(fabricJson, false).size() == 1);

    auto forgeJson = parseJson(R"({
        "promos": {
            "1.20.4-recommended": "49.1.0",
            "1.20.4-latest": "49.1.5",
            "1.21.4-latest": "54.0.10"
        }
    })");
    auto forgeVersions = utils::ServerFetcher::parseForgeVersions(forgeJson);
    CHECK(forgeVersions.size() == 2);
    CHECK(forgeVersions[0] == "1.21.4");
    CHECK(forgeVersions[1] == "1.20.4");

    auto neoJson = parseJson(R"({"versions": ["21.1.0", "21.4.0"]})");
    auto neoVersions = utils::ServerFetcher::parseNeoForgeVersions(neoJson);
    CHECK(neoVersions.size() == 2);
    CHECK(neoVersions[0] == "21.4.0");
}

DROGON_TEST(ServerFetcherHashVerificationTest)
{
    fs::path tmp = fs::temp_directory_path() / "drogon_fetcher_hash_test.bin";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << "abc";
    }

    // Known hashes for "abc"
    const std::string expectedSha1 = "a9993e364706816aba3e25717850c26c9cd0d89d";
    const std::string expectedSha256 = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const std::string expectedMd5 = "900150983cd24fb0d6963f7d28e17f72";

    std::string actual;
    CHECK(utils::ServerFetcher::verifyFileHash(tmp, expectedSha1, "sha1", actual));
    CHECK(utils::ServerFetcher::verifyFileHash(tmp, expectedSha256, "sha256", actual));
    CHECK(utils::ServerFetcher::verifyFileHash(tmp, expectedMd5, "md5", actual));
    CHECK(!utils::ServerFetcher::verifyFileHash(tmp, "0000", "sha256", actual));

    std::error_code ec;
    fs::remove(tmp, ec);
}

int main(int argc, char** argv)
{
    using namespace drogon;

    std::promise<void> p1;
    std::future<void> f1 = p1.get_future();

    // Start the main loop on another thread
    std::thread thr([&]() {
        // Queues the promise to be fulfilled after starting the loop
        app().getLoop()->queueInLoop([&p1]() { p1.set_value(); });
        app().run();
    });

    // The future is only satisfied after the event loop started
    f1.get();
    int status = test::run(argc, argv);

    // Ask the event loop to shutdown and wait
    app().getLoop()->queueInLoop([]() { app().quit(); });
    thr.join();
    return status;
}
