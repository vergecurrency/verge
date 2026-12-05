// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <clientversion.h>

#include <boost/test/unit_test.hpp>

BOOST_AUTO_TEST_SUITE(clientversion_tests)

BOOST_AUTO_TEST_CASE(trailing_zero_components_are_omitted)
{
    struct VersionCase {
        int version;
        const char* display;
    };
    for (const auto& item : {
             VersionCase{0, "0.0"}, {99900, "0.9.99"},
             {26100200, "26.10.2"}, {27000000, "27.0"},
             {27010000, "27.1"}, {27010100, "27.1.1"},
             {27010001, "27.1.0.1"}, {27010101, "27.1.1.1"},
             {27000001, "27.0.0.1"}}) {
        BOOST_CHECK_EQUAL(FormatSubVersion("verge", item.version, {}),
                          "/verge:" + std::string(item.display) + "/");
    }
}

BOOST_AUTO_TEST_CASE(formatted_comments_are_preserved)
{
    BOOST_CHECK_EQUAL(FormatSubVersion("verge", 27010000, {"first", "second"}),
                      "/verge:27.1(first; second)/");
}

BOOST_AUTO_TEST_CASE(configured_version_strings_agree)
{
    BOOST_CHECK_EQUAL(FormatSubVersion(CLIENT_NAME, CLIENT_VERSION, {}),
                      "/" + CLIENT_NAME + ":" + CLIENT_VERSION_STRING + "/");
    const std::string prefix = "v" CLIENT_VERSION_STRING;
    BOOST_CHECK_EQUAL(FormatFullVersion().compare(0, prefix.size(), prefix), 0);
}

BOOST_AUTO_TEST_SUITE_END()
