#include "agent/Engine.h"
#include "services/ApplicationService.h"
#include <iostream>
#include <unistd.h>

namespace {
using namespace reject;
Json::Value receive() {
  std::string line;
  for (char c; std::cin.get(c) && c != '\n';) {
    if (line.size() >= 1024 * 1024)
      throw ApiError(400, "Agent message too large");
    line.push_back(c);
  }
  Json::CharReaderBuilder options;
  options["rejectDupKeys"] = true;
  options["failIfExtra"] = true;
  options["allowComments"] = false;
  options["stackLimit"] = 32;
  std::unique_ptr<Json::CharReader> parser(options.newCharReader());
  Json::Value msg;
  if (!parser->parse(line.data(), line.data() + line.size(), &msg, nullptr) ||
      !msg.isObject())
    throw ApiError(400, "Invalid worker message");
  return msg;
}
void send(const Json::Value &msg) {
  Json::StreamWriterBuilder writer;
  writer["indentation"] = "";
  std::cout << Json::writeString(writer, msg) << std::endl;
}
Json::Value exchange(const std::string &name, const Json::Value &input) {
  Json::Value request;
  request["tool"] = name;
  request["input"] = input;
  send(request);
  auto result = receive();
  if (!result.isMember("output"))
    throw ApiError(502, "Worker declined or failed");
  return result["output"];
}
} // namespace
int main() {
  // One bounded command per private stdio session, never an HTTP listener.
  alarm(120);
  Json::Value response;
  try {
    reject::agent::Engine engine(exchange);
    reject::agent::registerTrackerCommands(engine);
    auto cmd = receive();
    response["result"] = engine.execute(cmd["command"].asString(), cmd);
    send(response);
    return 0;
  } catch (const reject::ApiError &e) {
    response["error"] = e.what();
  } catch (const std::exception &) {
    response["error"] = "Agent command failed";
  }
  send(response);
  return 1;
}
