#include "cellsim/classic/simulation.hpp"

#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/frame.hpp"
#include "cellsim/visualization/native_renderer.hpp"
#include "cellsim/visualization/snapshot.hpp"
#include "cellsim/visualization/snapshot_channel.hpp"

extern char** environ;

namespace cellsim::classic {
namespace {

using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

constexpr std::chrono::milliseconds kTick{100};

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
      .count();
}

bool write_json(const net::Socket& socket, const Json& json) {
  const std::string text = json.dump();
  const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
  return static_cast<bool>(protocol::write_frame(socket, bytes));
}

std::optional<Json> read_json(const net::Socket& socket) {
  const auto frame = protocol::read_frame(socket);
  if (!frame) {
    return std::nullopt;
  }
  try {
    const auto* first = reinterpret_cast<const char*>(frame.value().data());
    return Json::parse(first, first + frame.value().size());
  } catch (const Json::exception&) {
    return std::nullopt;
  }
}

std::optional<Json> request(const std::uint16_t port, const Json& body) {
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return std::nullopt;
  }
  net::Socket socket = std::move(created).value();
  if (!net::connect(socket, net::Ipv4Endpoint::loopback(port)) || !write_json(socket, body)) {
    return std::nullopt;
  }
  return read_json(socket);
}

struct VehicleRecord {
  Position position;
  bool connected{};
  std::optional<std::string> tower_id;
  std::int64_t last_seen_ms{};
};

struct TowerRecord {
  TowerDefinition definition;
  std::unordered_map<std::string, Position> vehicles;
};

class ClassicState {
 public:
  explicit ClassicState(std::vector<TowerDefinition> definitions) {
    towers_.reserve(definitions.size());
    for (TowerDefinition& definition : definitions) {
      towers_.push_back({.definition = std::move(definition), .vehicles = {}});
    }
  }

  bool connect_vehicle(const std::size_t tower_index, const std::string& id,
                       const Position position) {
    std::scoped_lock lock(mutex_);
    if (shutdown_started_ms_.has_value() || tower_index >= towers_.size()) {
      return false;
    }
    TowerRecord& tower = towers_[tower_index];
    if (tower.vehicles.size() >= kTowerCapacity ||
        !within_coverage(position, tower.definition)) {
      return false;
    }
    for (TowerRecord& other : towers_) {
      other.vehicles.erase(id);
    }
    tower.vehicles[id] = position;
    update_vehicle_locked(id, position, true, tower.definition.id);
    return true;
  }

  bool update_vehicle(const std::size_t tower_index, const std::string& id,
                      const Position position) {
    std::scoped_lock lock(mutex_);
    if (tower_index >= towers_.size()) {
      return false;
    }
    TowerRecord& tower = towers_[tower_index];
    const auto existing = tower.vehicles.find(id);
    if (shutdown_started_ms_.has_value() || existing == tower.vehicles.end() ||
        !within_coverage(position, tower.definition)) {
      tower.vehicles.erase(id);
      update_vehicle_locked(id, position, false, std::nullopt);
      return false;
    }
    existing->second = position;
    update_vehicle_locked(id, position, true, tower.definition.id);
    return true;
  }

  void report_vehicle(const std::string& id, const Position position, const bool connected,
                      std::optional<std::string> tower_id) {
    std::scoped_lock lock(mutex_);
    update_vehicle_locked(id, position, connected, std::move(tower_id));
  }

  void request_shutdown(const std::int64_t seconds) {
    std::scoped_lock lock(mutex_);
    if (!shutdown_started_ms_.has_value()) {
      shutdown_started_ms_ = now_ms();
      shutdown_deadline_ms_ = *shutdown_started_ms_ + (seconds * 1'000);
    }
  }

  std::optional<std::int64_t> shutdown_remaining_ms() const {
    std::scoped_lock lock(mutex_);
    if (!shutdown_deadline_ms_.has_value()) {
      return std::nullopt;
    }
    return std::max<std::int64_t>(0, *shutdown_deadline_ms_ - now_ms());
  }

  bool finished() const {
    const auto remaining = shutdown_remaining_ms();
    return remaining.has_value() && *remaining == 0;
  }

  visualization::SimulationSnapshot snapshot() {
    std::scoped_lock lock(mutex_);
    const std::int64_t current = now_ms();
    std::erase_if(vehicles_, [current](const auto& entry) {
      return current - entry.second.last_seen_ms > 2'000;
    });
    visualization::SimulationSnapshot result;
    result.simulation_time_ms = shutdown_deadline_ms_.has_value()
                                    ? std::max<std::int64_t>(0, *shutdown_deadline_ms_ - current)
                                    : 0;
    for (const TowerRecord& tower : towers_) {
      result.towers.push_back({.id = tower.definition.id,
                               .position = {.x_units = tower.definition.position.x,
                                            .y_units = tower.definition.position.y},
                               .active_clients = tower.vehicles.size(),
                               .capacity = kTowerCapacity,
                               .available = !shutdown_started_ms_.has_value(),
                               .coverage_radius_units = tower.definition.radius});
    }
    for (const auto& [id, vehicle] : vehicles_) {
      result.clients.push_back(
          {.id = id,
           .position = {.x_units = vehicle.position.x, .y_units = vehicle.position.y},
           .connection_state = vehicle.connected
                                   ? visualization::ClientConnectionState::connected
                                   : visualization::ClientConnectionState::disconnected,
           .serving_tower_id = vehicle.tower_id,
           .handover_in_progress = false});
    }
    return result;
  }

 private:
  void update_vehicle_locked(const std::string& id, const Position position, const bool connected,
                             std::optional<std::string> tower_id) {
    vehicles_[id] = {.position = position,
                     .connected = connected,
                     .tower_id = std::move(tower_id),
                     .last_seen_ms = now_ms()};
  }

  mutable std::mutex mutex_;
  std::vector<TowerRecord> towers_;
  std::unordered_map<std::string, VehicleRecord> vehicles_;
  std::optional<std::int64_t> shutdown_started_ms_;
  std::optional<std::int64_t> shutdown_deadline_ms_;
};

net::Socket make_listener(const std::uint16_t port) {
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return {};
  }
  net::Socket listener = std::move(created).value();
  constexpr int enabled = 1;
  static_cast<void>(::setsockopt(listener.native_handle(), SOL_SOCKET, SO_REUSEADDR, &enabled,
                                sizeof(enabled)));
  if (!net::bind(listener, net::Ipv4Endpoint::loopback(port)) || !net::listen(listener, 128)) {
    return {};
  }
  return listener;
}

void set_request_timeout(const net::Socket& socket) {
  constexpr timeval timeout{.tv_sec = 1, .tv_usec = 0};
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)));
}

void tower_loop(ClassicState& state, const std::size_t tower_index,
                const TowerDefinition& definition, const std::stop_token token) {
  net::Socket listener = make_listener(definition.port);
  if (!listener.valid()) {
    std::cerr << "tower " << definition.id << " could not bind port " << definition.port << '\n';
    state.request_shutdown(0);
    return;
  }
  while (!token.stop_requested() && !state.finished()) {
    pollfd descriptor{.fd = listener.native_handle(), .events = POLLIN, .revents = 0};
    const int status = ::poll(&descriptor, 1, 100);
    if (status <= 0 || (descriptor.revents & POLLIN) == 0) {
      continue;
    }
    auto accepted = net::accept(listener);
    if (!accepted) {
      continue;
    }
    set_request_timeout(accepted.value());
    const auto message = read_json(accepted.value());
    if (!message || !message->is_object()) {
      continue;
    }
    try {
      const std::string command = message->at("command").get<std::string>();
      const std::string id = message->at("vehicle_id").get<std::string>();
      const Position position{.x = message->at("x").get<double>(),
                              .y = message->at("y").get<double>()};
      const bool accepted_request = command == "CONNECT"
                                        ? state.connect_vehicle(tower_index, id, position)
                                        : command == "UPDATE"
                                              ? state.update_vehicle(tower_index, id, position)
                                              : false;
      static_cast<void>(write_json(accepted.value(),
                                   {{"accepted", accepted_request},
                                    {"tower_id", definition.id},
                                    {"shutdown", state.shutdown_remaining_ms().has_value()}}));
    } catch (const Json::exception&) {
      static_cast<void>(write_json(accepted.value(), {{"accepted", false}}));
    }
  }
}

void telemetry_loop(ClassicState& state, const std::stop_token token) {
  net::Socket listener = make_listener(kTelemetryPort);
  if (!listener.valid()) {
    std::cerr << "telemetry could not bind port " << kTelemetryPort << '\n';
    state.request_shutdown(0);
    return;
  }
  while (!token.stop_requested() && !state.finished()) {
    pollfd descriptor{.fd = listener.native_handle(), .events = POLLIN, .revents = 0};
    const int status = ::poll(&descriptor, 1, 100);
    if (status <= 0 || (descriptor.revents & POLLIN) == 0) {
      continue;
    }
    auto accepted = net::accept(listener);
    if (!accepted) {
      continue;
    }
    set_request_timeout(accepted.value());
    const auto message = read_json(accepted.value());
    if (!message || !message->is_object()) {
      continue;
    }
    try {
      const std::string command = message->at("command").get<std::string>();
      if (command == "STOP") {
        const std::int64_t seconds =
            std::clamp(message->value("seconds", kShutdownSeconds), std::int64_t{1},
                       kShutdownSeconds);
        state.request_shutdown(seconds);
      } else if (command == "TELEMETRY") {
        std::optional<std::string> tower_id;
        if (message->contains("tower_id") && (*message)["tower_id"].is_string()) {
          tower_id = (*message)["tower_id"].get<std::string>();
        }
        state.report_vehicle(message->at("vehicle_id").get<std::string>(),
                             {.x = message->at("x").get<double>(),
                              .y = message->at("y").get<double>()},
                             message->at("connected").get<bool>(), std::move(tower_id));
      }
      const auto remaining = state.shutdown_remaining_ms();
      static_cast<void>(write_json(accepted.value(),
                                   {{"ok", true},
                                    {"shutdown", remaining.has_value()},
                                    {"remaining_ms", remaining.value_or(-1)}}));
    } catch (const Json::exception&) {
      static_cast<void>(write_json(accepted.value(), {{"ok", false}}));
    }
  }
}

std::optional<double> parse_double(const char* text) {
  char* end = nullptr;
  const double value = std::strtod(text, &end);
  if (end == text || *end != '\0' || !std::isfinite(value)) {
    return std::nullopt;
  }
  return value;
}

std::optional<std::size_t> parse_size(const char* text) {
  char* end = nullptr;
  const unsigned long long value = std::strtoull(text, &end, 10);
  if (end == text || *end != '\0' || value > std::numeric_limits<std::size_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(value);
}

std::filesystem::path sibling_executable(const char* argv_zero, const std::string_view name) {
  std::error_code error;
  const std::filesystem::path executable = std::filesystem::canonical(argv_zero, error);
  const std::filesystem::path directory =
      error ? std::filesystem::current_path() : executable.parent_path();
  return directory / name;
}

}  // namespace

std::vector<TowerDefinition> default_towers() {
  return {{.id = "tower-0", .position = {120.0, 120.0}, .radius = 150.0, .port = 6'000},
          {.id = "tower-1", .position = {400.0, 105.0}, .radius = 155.0, .port = 6'001},
          {.id = "tower-2", .position = {680.0, 120.0}, .radius = 150.0, .port = 6'002},
          {.id = "tower-3", .position = {220.0, 320.0}, .radius = 165.0, .port = 6'003},
          {.id = "tower-4", .position = {575.0, 320.0}, .radius = 165.0, .port = 6'004},
          {.id = "tower-5", .position = {155.0, 515.0}, .radius = 145.0, .port = 6'005},
          {.id = "tower-6", .position = {645.0, 505.0}, .radius = 150.0, .port = 6'006}};
}

bool within_coverage(const Position vehicle, const TowerDefinition& tower) noexcept {
  return std::hypot(vehicle.x - tower.position.x, vehicle.y - tower.position.y) <= tower.radius;
}

Position move_vehicle(const Position position, const double direction_degrees) noexcept {
  constexpr double kPi = 3.14159265358979323846;
  const double radians = direction_degrees * kPi / 180.0;
  return {.x = position.x + (kVehicleSpeed * std::cos(radians)),
          .y = position.y + (kVehicleSpeed * std::sin(radians))};
}

bool outside_city(const Position position) noexcept {
  return position.x < 0.0 || position.y < 0.0 || position.x > kCityWidth ||
         position.y > kCityHeight;
}

int run_simulator(const int argc, char* argv[]) {
  bool headless = false;
  for (int index = 1; index < argc; ++index) {
    if (std::string_view(argv[index]) == "--headless") {
      headless = true;
    } else {
      std::cerr << "Usage: simulator [--headless]\n";
      return 2;
    }
  }
  const auto definitions = default_towers();
  ClassicState state(definitions);
  visualization::SnapshotChannel snapshots;
  std::vector<std::jthread> tower_threads;
  tower_threads.reserve(definitions.size());
  for (std::size_t index = 0; index < definitions.size(); ++index) {
    tower_threads.emplace_back(
        [&state, index, definition = definitions[index]](const std::stop_token token) {
          tower_loop(state, index, definition, token);
        });
  }
  std::jthread telemetry([&state](const std::stop_token token) { telemetry_loop(state, token); });
  std::jthread publisher([&state, &snapshots](const std::stop_token token) {
    while (!token.stop_requested() && !state.finished()) {
      snapshots.publish(state.snapshot());
      std::this_thread::sleep_for(kTick);
    }
    snapshots.publish(state.snapshot());
    snapshots.close();
  });

  std::cout << "Classic simulator running: towers 6000-6006, control 6099\n";
  if (headless) {
    while (!state.finished()) {
      std::this_thread::sleep_for(kTick);
    }
  } else {
#ifdef CELLSIM_CLASSIC_HAS_GUI
    const auto rendered = visualization::run_native_renderer(
        snapshots, "Classic Process Simulation", {},
        {.width = 800,
         .height = 600,
         .frame_limit = 60,
         .resized_width = 800,
         .resized_height = 600});
    if (!rendered) {
      std::cerr << "renderer failed: " << rendered.error().message << '\n';
      state.request_shutdown(0);
    } else if (!state.finished()) {
      state.request_shutdown(0);
    }
#else
    std::cerr << "simulator was built without GUI support; use --headless\n";
    state.request_shutdown(0);
#endif
  }
  publisher.request_stop();
  telemetry.request_stop();
  for (std::jthread& thread : tower_threads) {
    thread.request_stop();
  }
  return 0;
}

int run_vehicle(const int argc, char* argv[]) {
  if (argc < 4 || argc > 5) {
    std::cerr << "Usage: vehicle X Y DIRECTION [ID]\n";
    return 2;
  }
  const auto x = parse_double(argv[1]);
  const auto y = parse_double(argv[2]);
  const auto direction_argument = parse_double(argv[3]);
  if (!x || !y || !direction_argument) {
    std::cerr << "vehicle arguments must be finite numbers\n";
    return 2;
  }
  const std::string id = argc == 5 ? argv[4] : "vehicle-" + std::to_string(::getpid());
  Position position{*x, *y};
  double direction = *direction_argument;
  std::optional<std::size_t> serving;
  std::mt19937 random(static_cast<std::mt19937::result_type>(std::hash<std::string>{}(id)));
  std::uniform_int_distribution<int> turn(-1, 1);
  const auto towers = default_towers();
  const std::int64_t exit_threshold =
      static_cast<std::int64_t>(std::hash<std::string>{}(id) % 19'000U);

  while (true) {
    position = move_vehicle(position, direction);
    direction += static_cast<double>(turn(random)) * kVehicleTurnDegrees;
    if (serving.has_value()) {
      const auto response = request(towers[*serving].port,
                                    {{"command", "UPDATE"},
                                     {"vehicle_id", id},
                                     {"x", position.x},
                                     {"y", position.y}});
      if (!response || !response->value("accepted", false)) {
        serving.reset();
      }
    }
    if (!serving.has_value()) {
      for (std::size_t index = 0; index < towers.size(); ++index) {
        const auto response = request(towers[index].port,
                                      {{"command", "CONNECT"},
                                       {"vehicle_id", id},
                                       {"x", position.x},
                                       {"y", position.y}});
        if (response && response->value("accepted", false)) {
          serving = index;
          break;
        }
      }
    }
    Json telemetry{{"command", "TELEMETRY"},
                   {"vehicle_id", id},
                   {"x", position.x},
                   {"y", position.y},
                   {"connected", serving.has_value()}};
    if (serving.has_value()) {
      telemetry["tower_id"] = towers[*serving].id;
    }
    const auto status = request(kTelemetryPort, telemetry);
    if (!status) {
      return 0;
    }
    if (status->value("shutdown", false) &&
        status->value("remaining_ms", std::int64_t{0}) <= exit_threshold) {
      return 0;
    }
    if (!serving.has_value() && outside_city(position)) {
      return 0;
    }
    std::this_thread::sleep_for(kTick);
  }
}

int run_generator(const int argc, char* argv[]) {
  std::size_t count = 100;
  std::size_t interval_ms = 500;
  std::size_t seed = 42;
  for (int index = 1; index < argc; index += 2) {
    if (index + 1 >= argc) {
      std::cerr << "Usage: generator [--count N] [--interval-ms N] [--seed N]\n";
      return 2;
    }
    const auto value = parse_size(argv[index + 1]);
    if (!value) {
      return 2;
    }
    const std::string_view option(argv[index]);
    if (option == "--count") {
      count = *value;
    } else if (option == "--interval-ms") {
      interval_ms = *value;
    } else if (option == "--seed") {
      seed = *value;
    } else {
      return 2;
    }
  }
  if (count == 0 || count > 1'000 || interval_ms > 60'000) {
    std::cerr << "count must be 1..1000 and interval must be at most 60000 ms\n";
    return 2;
  }
  const std::filesystem::path vehicle_path = sibling_executable(argv[0], "vehicle");
  std::mt19937 random(static_cast<std::mt19937::result_type>(seed));
  std::uniform_real_distribution<double> x(0.0, kCityWidth);
  std::uniform_real_distribution<double> y(0.0, kCityHeight);
  std::uniform_real_distribution<double> direction(0.0, 360.0);
  for (std::size_t index = 0; index < count; ++index) {
    std::vector<std::string> arguments{vehicle_path.string(),
                                      std::to_string(x(random)),
                                      std::to_string(y(random)),
                                      std::to_string(direction(random)),
                                      "vehicle-" + std::to_string(index)};
    std::vector<char*> raw;
    raw.reserve(arguments.size() + 1);
    for (std::string& argument : arguments) {
      raw.push_back(argument.data());
    }
    raw.push_back(nullptr);
    pid_t child = -1;
    posix_spawnattr_t attributes{};
    static_cast<void>(posix_spawnattr_init(&attributes));
    static_cast<void>(posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP));
    static_cast<void>(posix_spawnattr_setpgroup(&attributes, 0));
    const int status =
        ::posix_spawn(&child, vehicle_path.c_str(), nullptr, &attributes, raw.data(), environ);
    static_cast<void>(posix_spawnattr_destroy(&attributes));
    if (status != 0) {
      std::cerr << "failed to spawn vehicle " << index << '\n';
      return 1;
    }
    std::cout << "spawned " << arguments.back() << " pid=" << child << '\n';
    std::this_thread::sleep_for(
        std::chrono::milliseconds(static_cast<std::int64_t>(interval_ms)));
    while (::waitpid(-1, nullptr, WNOHANG) > 0) {
    }
  }
  return 0;
}

int run_stop(const int argc, char* argv[]) {
  std::int64_t seconds = kShutdownSeconds;
  if (argc == 3 && std::string_view(argv[1]) == "--seconds") {
    const auto parsed = parse_size(argv[2]);
    if (!parsed || *parsed == 0 || *parsed > static_cast<std::size_t>(kShutdownSeconds)) {
      std::cerr << "shutdown seconds must be between 1 and " << kShutdownSeconds << '\n';
      return 2;
    }
    seconds = static_cast<std::int64_t>(*parsed);
  } else if (argc != 1) {
    std::cerr << "Usage: stop [--seconds N]\n";
    return 2;
  }
  const auto response = request(kTelemetryPort, {{"command", "STOP"}, {"seconds", seconds}});
  if (!response || !response->value("ok", false)) {
    std::cerr << "classic simulator is not running\n";
    return 1;
  }
  std::cout << "Shutdown requested. Towers will close in " << seconds << " seconds.\n";
  return 0;
}

}  // namespace cellsim::classic
