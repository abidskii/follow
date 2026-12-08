#include "controllers/HealthController.h"

#include <gtest/gtest.h>

TEST(HealthResponse, HealthyReportsOk)
{
    const auto response = reject::healthResponse(true);
    EXPECT_EQ(response->statusCode(), drogon::k200OK);
    ASSERT_NE(response->getJsonObject(), nullptr);
    EXPECT_EQ((*response->getJsonObject())["status"].asString(), "ok");
    EXPECT_EQ(response->getHeader("cache-control"), "no-store");
}

TEST(HealthResponse, UnavailableReturnsServiceUnavailable)
{
    const auto response = reject::healthResponse(false);
    EXPECT_EQ(response->statusCode(), drogon::k503ServiceUnavailable);
    ASSERT_NE(response->getJsonObject(), nullptr);
    EXPECT_EQ((*response->getJsonObject())["status"].asString(), "unavailable");
    EXPECT_EQ(response->getHeader("cache-control"), "no-store");
}
