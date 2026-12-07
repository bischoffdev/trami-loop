#pragma once

#include <cctype>
#include <string>
#include <string_view>
#include <tuple>

namespace trami
{

struct SemVer
{
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool isPrerelease = false;
    bool valid = false;
};

/// Parses a semantic version tag such as "0.8.0", "v0.9.1", "v1.0.0-rc1", or "v1.2".
inline SemVer parseSemVer(std::string_view raw) noexcept
{
    SemVer out;
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front())))
        raw.remove_prefix(1);
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back())))
        raw.remove_suffix(1);
    if (raw.empty())
        return out;

    if (raw.front() == 'v' || raw.front() == 'V')
        raw.remove_prefix(1);
    if (raw.empty())
        return out;

    // Strip +build metadata first
    if (const auto plusPos = raw.find('+'); plusPos != std::string_view::npos)
        raw = raw.substr(0, plusPos);

    // Strip -prerelease suffix and note it
    if (const auto dashPos = raw.find('-'); dashPos != std::string_view::npos)
    {
        out.isPrerelease = (dashPos + 1 < raw.size());
        raw = raw.substr(0, dashPos);
    }

    auto parsePart = [](std::string_view part, int& value) noexcept -> bool
    {
        if (part.empty())
            return false;
        int acc = 0;
        for (char c : part)
        {
            if (c < '0' || c > '9')
                return false;
            if (acc > 1000000)
                return false;
            acc = acc * 10 + (c - '0');
        }
        value = acc;
        return true;
    };

    const auto dot1 = raw.find('.');
    if (dot1 == std::string_view::npos)
        return out;
    if (!parsePart(raw.substr(0, dot1), out.major))
        return out;

    const auto rest = raw.substr(dot1 + 1);
    const auto dot2 = rest.find('.');
    if (dot2 == std::string_view::npos)
    {
        if (!parsePart(rest, out.minor))
            return out;
        out.patch = 0;
        out.valid = true;
        return out;
    }

    if (!parsePart(rest.substr(0, dot2), out.minor))
        return out;
    if (!parsePart(rest.substr(dot2 + 1), out.patch))
        return out;

    out.valid = true;
    return out;
}

/// Returns true iff candidateTag represents a strictly newer version than currentVersion.
inline bool isNewerVersion(std::string_view currentVersion, std::string_view candidateTag) noexcept
{
    const SemVer cur = parseSemVer(currentVersion);
    const SemVer cand = parseSemVer(candidateTag);
    if (!cur.valid || !cand.valid)
        return false;

    const auto curTuple = std::tie(cur.major, cur.minor, cur.patch);
    const auto candTuple = std::tie(cand.major, cand.minor, cand.patch);
    if (candTuple != curTuple)
        return candTuple > curTuple;

    // Same major.minor.patch: stable release is newer than a prerelease
    return cur.isPrerelease && !cand.isPrerelease;
}

/// Normalizes a version string to "vMAJOR.MINOR.PATCH" for display/comparison.
inline std::string normalizeVersionTag(std::string_view raw)
{
    const SemVer v = parseSemVer(raw);
    if (!v.valid)
        return std::string(raw);
    return "v" + std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

} // namespace trami
