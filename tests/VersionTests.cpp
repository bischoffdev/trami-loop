#include "model/Version.h"

#include <catch2/catch_test_macros.hpp>

using namespace trami;

TEST_CASE("SemVer parsing handles v-prefix, two-part, prerelease, and invalid tags", "[version]")
{
    const auto v1 = parseSemVer("0.8.0");
    REQUIRE(v1.valid);
    REQUIRE(v1.major == 0);
    REQUIRE(v1.minor == 8);
    REQUIRE(v1.patch == 0);
    REQUIRE_FALSE(v1.isPrerelease);

    const auto v2 = parseSemVer("  v1.12.3  ");
    REQUIRE(v2.valid);
    REQUIRE(v2.major == 1);
    REQUIRE(v2.minor == 12);
    REQUIRE(v2.patch == 3);

    const auto v3 = parseSemVer("v2.4");
    REQUIRE(v3.valid);
    REQUIRE(v3.major == 2);
    REQUIRE(v3.minor == 4);
    REQUIRE(v3.patch == 0);

    const auto v4 = parseSemVer("v1.0.0-rc.1+build42");
    REQUIRE(v4.valid);
    REQUIRE(v4.major == 1);
    REQUIRE(v4.minor == 0);
    REQUIRE(v4.patch == 0);
    REQUIRE(v4.isPrerelease);

    REQUIRE_FALSE(parseSemVer("").valid);
    REQUIRE_FALSE(parseSemVer("latest").valid);
    REQUIRE_FALSE(parseSemVer("v1").valid);
    REQUIRE_FALSE(parseSemVer("1.2.x").valid);
}

TEST_CASE("isNewerVersion compares semantic versions accurately", "[version]")
{
    REQUIRE(isNewerVersion("0.8.0", "v0.8.1"));
    REQUIRE(isNewerVersion("0.8.0", "v0.9.0"));
    REQUIRE(isNewerVersion("0.8.0", "v1.0.0"));
    REQUIRE(isNewerVersion("0.8.0", "0.10.0"));
    REQUIRE(isNewerVersion("1.0.0-beta.1", "v1.0.0"));

    REQUIRE_FALSE(isNewerVersion("0.8.0", "v0.8.0"));
    REQUIRE_FALSE(isNewerVersion("0.8.0", "v0.7.9"));
    REQUIRE_FALSE(isNewerVersion("1.0.0", "v1.0.0-rc.1"));
    REQUIRE_FALSE(isNewerVersion("0.8.0", "invalid"));
    REQUIRE_FALSE(isNewerVersion("invalid", "v1.0.0"));

    REQUIRE(normalizeVersionTag("0.9.0") == "v0.9.0");
    REQUIRE(normalizeVersionTag("v0.9.0") == "v0.9.0");
}
