#include "agent/Engine.h"
#include <gtest/gtest.h>

namespace reject::agent {
TEST(Engine, EnforcesCommandToolsAndRunBudget) {
  int calls = 0;
  Engine engine([&](const std::string &tool, const JsonValue &input) {
    ++calls;
    EXPECT_EQ(tool, "echo");
    return input;
  });
  engine.add("preview", {"echo"}, 1, [](agent::Run &run, const JsonValue &input) {
    EXPECT_THROW(run.call("submit", input), std::logic_error);
    auto data = run.call("echo", input);
    EXPECT_THROW(run.call("echo", input), std::logic_error);
    return data;
  });
  EXPECT_THROW(engine.execute("unknown", {}), std::out_of_range);
  EXPECT_EQ(engine.execute("preview", "submit"), "submit");
  EXPECT_EQ(engine.execute("preview", "new run"), "new run");
  EXPECT_EQ(calls, 2);
}
} // namespace reject::agent
