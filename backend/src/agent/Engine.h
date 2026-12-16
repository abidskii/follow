#pragma once
#include <functional>
#include <json/json.h>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace reject::agent {
using JsonValue = Json::Value;
using Tool = std::function<JsonValue(const std::string &, const JsonValue &)>;

// Only registered commands select tools. Tool output is data, never a new plan.
class Run {
  const Tool &dispatch;
  const std::set<std::string> &allowed;
  unsigned remaining;

public:
  Run(const Tool &dispatch, const std::set<std::string> &allowed,
      unsigned budget)
      : dispatch(dispatch), allowed(allowed), remaining(budget) {}
  Run(const Run &) = delete;
  JsonValue call(const std::string &name, const JsonValue &input) {
    if (!allowed.contains(name) || !remaining)
      throw std::logic_error("Tool not permitted");
    --remaining;
    return dispatch(name, input);
  }
};

class Engine {
  using Handler = std::function<JsonValue(Run &, const JsonValue &)>;
  struct Command {
    std::set<std::string> tools;
    unsigned budget;
    Handler handler;
  };
  std::map<std::string, Command> commands;
  Tool dispatch;

public:
  explicit Engine(Tool dispatch) : dispatch(std::move(dispatch)) {}
  void add(std::string name, std::set<std::string> tools, unsigned budget,
           Handler handler) {
    if (!commands
             .emplace(name,
                      Command{std::move(tools), budget, std::move(handler)})
             .second)
      throw std::logic_error("Duplicate command");
  }
  JsonValue execute(const std::string &name, const JsonValue &input) const {
    const auto &command = commands.at(name);
    Run run(dispatch, command.tools, command.budget);
    return command.handler(run, input);
  }
};
void registerTrackerCommands(Engine &engine);
} // namespace reject::agent
